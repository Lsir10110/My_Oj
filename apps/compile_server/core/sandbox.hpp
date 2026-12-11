#pragma once
// Landlock 文件系统沙箱（N3）
//
// 目的：即便判题机被以同一用户启动、或目录权限配错，用户程序也只能看到"运行时真正需要"的路径：
//   - 只读：/usr /bin /sbin /lib /lib64 /etc（动态链接器、运行时库、locale/时区）
//   - 读写：本次运行的 temp 目录（stdin/stdout/stderr、相对路径写出的文件）
//   - 读写：/dev/null /dev/zero /dev/urandom /dev/random
// 其余路径一律拒绝（返回 EACCES），包括题库源码、oj_server 源码、token 文件、/proc 等。
//
// 为什么不用容器/seccomp：Landlock 是内核自带的"非特权"沙箱，进程自己就能给自己上锁
// （需要 PR_SET_NO_NEW_PRIVS），不需要 root、不需要镜像，代价只有一次 syscall。
// 注意它只约束文件系统访问，不约束网络/进程——判题机本来也不需要网络，后续可再叠加 seccomp。
//
// 兼容性：Landlock 需要 Linux 5.13+（ABI 1）。内核不支持时本模块返回 false，
// 调用方按"没有沙箱"继续跑（已有 uid 隔离兜底），并可通过 OJ_LANDLOCK=0 显式关闭。
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/socket.h>
#include <stddef.h>
#include <vector>
#include <linux/seccomp.h>
#include <linux/filter.h>
#include <linux/audit.h>
#include "../../../libs/common/Log.hpp"

namespace ns_sandbox
{
    // 这几个 syscall 号在老的 glibc 头文件里可能还没有；在 x86_64 上是固定的
    static const long kNR_create_ruleset = 444;
    static const long kNR_add_rule = 445;
    static const long kNR_restrict_self = 446;

    static const unsigned long long kCreateRulesetVersion = 1ULL << 0;
    static const int kRulePathBeneath = 1;

    // Landlock ABI 1 支持的全部文件系统权限
    static const unsigned long long FS_EXECUTE = 1ULL << 0;
    static const unsigned long long FS_WRITE_FILE = 1ULL << 1;
    static const unsigned long long FS_READ_FILE = 1ULL << 2;
    static const unsigned long long FS_READ_DIR = 1ULL << 3;
    static const unsigned long long FS_REMOVE_DIR = 1ULL << 4;
    static const unsigned long long FS_REMOVE_FILE = 1ULL << 5;
    static const unsigned long long FS_MAKE_CHAR = 1ULL << 6;
    static const unsigned long long FS_MAKE_DIR = 1ULL << 7;
    static const unsigned long long FS_MAKE_REG = 1ULL << 8;
    static const unsigned long long FS_MAKE_SOCK = 1ULL << 9;
    static const unsigned long long FS_MAKE_FIFO = 1ULL << 10;
    static const unsigned long long FS_MAKE_BLOCK = 1ULL << 11;
    static const unsigned long long FS_MAKE_SYM = 1ULL << 12;

    static const unsigned long long kAllFs =
        FS_EXECUTE | FS_WRITE_FILE | FS_READ_FILE | FS_READ_DIR | FS_REMOVE_DIR | FS_REMOVE_FILE |
        FS_MAKE_CHAR | FS_MAKE_DIR | FS_MAKE_REG | FS_MAKE_SOCK | FS_MAKE_FIFO | FS_MAKE_BLOCK | FS_MAKE_SYM;

    struct RulesetAttr
    {
        unsigned long long handled_access_fs;
    };
    struct PathBeneathAttr
    {
        unsigned long long allowed_access;
        int parent_fd;
    };

    // ABI 版本：>=1 表示内核支持；0 表示不支持。静态缓存，只在启动时探测一次。
    inline int Abi()
    {
        static int abi = -1;
        if (abi >= 0)
            return abi;
        long r = syscall(kNR_create_ruleset, nullptr, 0UL, kCreateRulesetVersion);
        abi = (r >= 1) ? static_cast<int>(r) : 0;
        return abi;
    }

    // 是否启用：默认"内核支持就启用"，OJ_LANDLOCK=0/off 可显式关闭（排查问题时用）
    inline bool Enabled()
    {
        const char *v = getenv("OJ_LANDLOCK");
        if (v != nullptr && (std::string(v) == "0" || std::string(v) == "off"))
            return false;
        return Abi() >= 1;
    }

    inline std::string Describe()
    {
        const char *v = getenv("OJ_LANDLOCK");
        if (v != nullptr && (std::string(v) == "0" || std::string(v) == "off"))
            return "off（OJ_LANDLOCK=0）";
        if (Abi() < 1)
            return "unsupported（内核未启用 Landlock）";
        return "landlock(abi=" + std::to_string(Abi()) + ")";
    }

    // ---------- 网络沙箱（seccomp） ----------
    // Landlock 只管文件系统；用户程序仍然可以 socket()/connect() 把数据发出去，
    // 或者访问判题机所在内网。这里用 seccomp 把网络相关系统调用一律拒绝（返回 EPERM），
    // 程序自己还能捕获错误继续跑，不会把"想联网"误判成崩溃。
    // 默认启用；OJ_SECCOMP=0/off 可显式关闭（排查/兼容老内核时用）。
    inline bool NetworkEnabled()
    {
        const char *v = getenv("OJ_SECCOMP");
        if (v != nullptr && (std::string(v) == "0" || std::string(v) == "off"))
            return false;
        return true;
    }

    inline std::string DescribeNetwork()
    {
        return NetworkEnabled() ? "seccomp(网络系统调用 EPERM)" : "关闭(OJ_SECCOMP=0)";
    }

    // 必须在 PR_SET_NO_NEW_PRIVS 之后、exec 之前调用。
    // 返回 false 表示过滤器没装上，调用方不应继续执行不可信代码。
    inline bool RestrictNetwork(std::string *err)
    {
#if !defined(__x86_64__)
        if (err)
            *err = "seccomp 禁网过滤器目前只支持 x86_64";
        return false;
#else
        static const int kDenied[] = {
            // 网络
            SYS_socket, SYS_socketpair, SYS_connect, SYS_bind, SYS_listen,
            SYS_accept, SYS_accept4, SYS_sendto, SYS_recvfrom, SYS_sendmsg,
            SYS_recvmsg, SYS_sendmmsg, SYS_recvmmsg, SYS_shutdown,
            SYS_getsockname, SYS_getpeername, SYS_setsockopt, SYS_getsockopt,
            // 跨进程控制：不能给父进程/其他判题进程发信号，也不能调试/读写别人的内存。
            // tgkill 保留：glibc 的 pthread_kill/raise/abort 依赖它；tkill 可被拿来找任意 tid，拒绝。
            SYS_kill, SYS_tkill, SYS_ptrace, SYS_process_vm_readv, SYS_process_vm_writev,
            SYS_setsid, SYS_setpgid, SYS_unshare, SYS_setns,
            // pidfd 同样可以绕过 kill 的限制，直接拒绝。
            SYS_pidfd_open, SYS_pidfd_send_signal,
            // 内核攻击面/调试接口：判题用户程序不需要。
            SYS_bpf, SYS_perf_event_open, SYS_userfaultfd};

        std::vector<struct sock_filter> filter;
        filter.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
                                  offsetof(struct seccomp_data, arch)));
        filter.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 1, 0));
        // 架构不对：直接让所有系统调用失败，避免被 32 位 ABI 绕过
        filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA)));
        filter.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS,
                                  offsetof(struct seccomp_data, nr)));
        for (size_t i = 0; i < sizeof(kDenied) / sizeof(kDenied[0]); ++i)
        {
            filter.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned int)kDenied[i], 0, 1));
            filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA)));
        }
        filter.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));

        struct sock_fprog prog;
        prog.len = (unsigned short)filter.size();
        prog.filter = filter.data();
        if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog, 0, 0) != 0)
        {
            if (err)
                *err = std::string("prctl(PR_SET_SECCOMP) 失败: ") + strerror(errno);
            return false;
        }
        return true;
#endif
    }

    // 在"即将 exec 用户程序"的子进程里调用：给 rw_dir 读写权限，其余路径只读白名单。
    // 返回 false 时调用方必须放弃执行（沙箱没上成功就不能跑不可信代码）。
    inline bool Restrict(const std::string &rw_dir, std::string *err, bool allow_etc = true)
    {
        const int abi = Abi();
        if (abi < 1)
        {
            *err = "内核不支持 Landlock";
            return false;
        }

        RulesetAttr attr;
        attr.handled_access_fs = kAllFs;
        int ruleset_fd = static_cast<int>(syscall(kNR_create_ruleset, &attr, sizeof(attr), 0UL));
        if (ruleset_fd < 0)
        {
            *err = std::string("landlock_create_ruleset 失败: ") + strerror(errno);
            return false;
        }

        auto add_path = [&](const std::string &path, unsigned long long access) -> bool
        {
            int pfd = open(path.c_str(), O_PATH | O_CLOEXEC);
            if (pfd < 0)
                return false;
            PathBeneathAttr pb;
            pb.allowed_access = access;
            pb.parent_fd = pfd;
            const bool ok = syscall(kNR_add_rule, ruleset_fd, kRulePathBeneath, &pb, 0UL) == 0;
            close(pfd);
            return ok;
        };

        // 只读白名单：缺哪个跳哪个（不同发行版目录布局不同）
        const unsigned long long ro = FS_READ_FILE | FS_READ_DIR | FS_EXECUTE;
        const char *ro_dirs[] = {"/usr", "/bin", "/sbin", "/lib", "/lib64"};
        for (const char *p : ro_dirs)
            add_path(p, ro);
        // 用户程序不需要整个 /etc（里面可能有 shadow、服务配置）；动态链接只需要 ld.so.cache。
        // 编译器仍保留 /etc（g++ 的 specs/locale 配置会用到）。
        if (allow_etc)
            add_path("/etc", ro);
        else
            add_path("/etc/ld.so.cache", FS_READ_FILE);

        // 设备文件：读（/dev/urandom）和写（/dev/null）都要
        const unsigned long long dev = FS_READ_FILE | FS_WRITE_FILE;
        const char *dev_files[] = {"/dev/null", "/dev/zero", "/dev/urandom", "/dev/random"};
        for (const char *p : dev_files)
            add_path(p, dev);

        // 本次运行的临时目录：全权限（用户程序要在这里读写自己的文件）
        if (!add_path(rw_dir, kAllFs))
        {
            close(ruleset_fd);
            *err = "给临时目录加白名单失败：" + rw_dir;
            return false;
        }

        if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0)
        {
            close(ruleset_fd);
            *err = std::string("prctl(NO_NEW_PRIVS) 失败: ") + strerror(errno);
            return false;
        }

        if (syscall(kNR_restrict_self, ruleset_fd, 0UL) != 0)
        {
            const int saved = errno;
            close(ruleset_fd);
            *err = std::string("landlock_restrict_self 失败: ") + strerror(saved);
            return false;
        }

        close(ruleset_fd);
        return true;
    }
}
