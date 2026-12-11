#pragma once
#include <iostream>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <cstring>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <limits.h>
#include <chrono>
#include <cerrno>
#include "../../../libs/common/Log.hpp"
#include "sandbox.hpp"
#include "../../../libs/common/Util.hpp"
namespace ns_runner
{
    using namespace ns_util;
    using namespace ns_log;
    class Runner
    {
    public:
        Runner() {}
        ~Runner() {}

    public:
        static void SetProclimit(int cpu_limit, int mem_limit)
        {
            // CPU 软限制到点发 SIGXCPU；硬限制只多 1 秒，避免软限制被忽略时无限跑。
            // 注意：RLIMIT_CPU 只统计 CPU 时间，sleep/pause 这类不耗 CPU 的程序还要靠父进程墙钟兜底。
            struct rlimit cpu_rlimit;
            const rlim_t cpu_soft = cpu_limit > 0 ? static_cast<rlim_t>(cpu_limit) : 1;
            cpu_rlimit.rlim_cur = cpu_soft;
            cpu_rlimit.rlim_max = cpu_soft + 1;
            setrlimit(RLIMIT_CPU, &cpu_rlimit);

            // 设置内存大小；硬限制与软限制一致，子进程不能自己再抬上去。
            if (mem_limit > 0)
            {
                struct rlimit mem_rlimit;
                const rlim_t mem_bytes = static_cast<rlim_t>(mem_limit) * 1024;
                mem_rlimit.rlim_cur = mem_bytes; // 单位KB
                mem_rlimit.rlim_max = mem_bytes;
                setrlimit(RLIMIT_AS, &mem_rlimit);
            }

            // 限定单个输出文件的大小：用户程序往 stdout 狂写时，撑死写这么多就被系统打断（SIGXFSZ），
            // 否则一个 while(1) cout << "x" 就能把磁盘写满，连带把整台判题机搞死。
            // 读回时还有 1MB 的上限（见 compile_run.hpp kMaxOutputBytes），这里放宽一些，
            // 是为了让"写了 1.5MB 但没超磁盘限制"的程序能正常结束，由读取侧截断并标记 truncated。
            struct rlimit fsize_rlimit;
            fsize_rlimit.rlim_cur = 4 * 1024 * 1024;
            fsize_rlimit.rlim_max = 4 * 1024 * 1024;
            setrlimit(RLIMIT_FSIZE, &fsize_rlimit);

            // 不生成 core：段错误时写几百 MB 的 core 文件会拖垮判题机，也可能泄露内存内容。
            struct rlimit core_rlimit;
            core_rlimit.rlim_cur = 0;
            core_rlimit.rlim_max = 0;
            setrlimit(RLIMIT_CORE, &core_rlimit);

            // 进程数/文件描述符：fork 炸弹和"打开几万个 fd"都在这层被挡住。
            // RLIMIT_NPROC 按 UID 统计，不能设得太小；128 足够普通多线程题解，
            // 又能在同一 UID 下多个并发运行时形成上限。
            struct rlimit nproc_rlimit;
            nproc_rlimit.rlim_cur = 128;
            nproc_rlimit.rlim_max = 128;
            setrlimit(RLIMIT_NPROC, &nproc_rlimit);

            struct rlimit nofile_rlimit;
            nofile_rlimit.rlim_cur = 128;
            nofile_rlimit.rlim_max = 128;
            setrlimit(RLIMIT_NOFILE, &nofile_rlimit);
        }
        // 子进程里一次性收紧运行环境（S10c），返回 false 表示环境没准备好，不该执行用户程序。
        // 身份问题不在这里解决：服务本身就应当以专用低权限用户启动（见 deploy/compile_server.service），
        // 而不是"先以 root 起来再 setuid"——后者要求进程先拿到 root，反而扩大了攻击面。
        static bool SandboxChild(const char *temp_abs)
        {
            // 1) 关掉从父进程继承的多余 fd。
            //    不关的话，用户程序能拿到 8081 的监听 fd 自己去 accept 连接，
            //    或者读到父进程正为别的请求打开的文件——这比"没有权限"危险得多。
            //    0/1/2 已经 dup2 到临时文件，这里从 3 开始关。
            for (int fd = 3; fd < 256; fd++)
                close(fd);

            // 2) 新建文件的默认权限收到 0600：中间产物不给同机其他用户看
            umask(0077);

            // 3) 工作目录切到 temp：用户程序用相对路径写出来的东西全落在临时目录，
            //    不会在 compile_server 目录里乱丢文件
            if (chdir(temp_abs) != 0)
                return false;

            // 4) 就算 temp 里被人塞了个 setuid 二进制，也不让用户程序借它提权
            prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);

            // 5) 文件系统沙箱（N3）：只放开运行时必需的系统目录和本次 temp，
            //    其余路径（题库源码、oj_server、token、/proc…）一律 EACCES。
            //    沙箱没上成功就直接拒绝执行——这类"看起来跑起来了其实没锁"的状态比直接失败更危险。
            if (ns_sandbox::Enabled())
            {
                std::string sb_err;
                if (!ns_sandbox::Restrict(temp_abs, &sb_err, false))
                {
                    LOG(ERROR) << "运行沙箱初始化失败：" << sb_err << "\n";
                    return false;
                }
            }

            // 6) 网络沙箱：Landlock 不约束网络，用户程序仍能 socket/connect。
            //    这里用 seccomp 把网络系统调用统一拒掉（EPERM），程序自己会看到 syscall 失败。
            if (ns_sandbox::NetworkEnabled())
            {
                std::string net_err;
                if (!ns_sandbox::RestrictNetwork(&net_err))
                {
                    LOG(ERROR) << "网络沙箱初始化失败：" << net_err << "\n";
                    return false;
                }
            }

            return true;
        }

        // time_ms / mem_kb 是"出参"：调用方传指针就带回去，传 nullptr 就不要。
        // 时间取的是子进程真正吃掉 CPU 的时间（用户态+内核态），不是墙钟；
        // 内存取 ru_maxrss，Linux 上单位是 KB。
        static int Run(const std::string &file_name, int cpu_limit, int mem_limit,
                       const std::string &run_dir, const std::string &language,
                       int *time_ms = nullptr, int *mem_kb = nullptr)
        {
            std::string _execute = PathUtil::Exe(file_name);
            std::string _stdin = PathUtil::StdIn(file_name);
            std::string _stdout = PathUtil::StdOut(file_name);
            std::string _stderr = PathUtil::StdErr(file_name);

            // 子进程会 chdir 到 temp，所以可执行文件和 temp 都用绝对路径，
            // 不然 chdir 之后 "./temp/xxx.exe" 就不存在了
            char exe_abs[PATH_MAX];
            if (realpath(_execute.c_str(), exe_abs) == nullptr)
                strncpy(exe_abs, _execute.c_str(), sizeof(exe_abs) - 1);
            char py_abs[PATH_MAX];
            const bool python = (language == "python3");
            const char *program = exe_abs;
            const char *script = nullptr;
            if (python)
            {
                const std::string py_src = PathUtil::PySrc(file_name);
                if (realpath(py_src.c_str(), py_abs) == nullptr)
                {
                    LOG(ERROR) << "内部找不到 Python 源文件: " << py_src << "\n";
                    return -1;
                }
                program = "/usr/bin/python3";
                script = py_abs;
            }
            char temp_abs[PATH_MAX];
            if (realpath(run_dir.c_str(), temp_abs) == nullptr)
                strncpy(temp_abs, ".", sizeof(temp_abs) - 1);

            // 重定向文件必须在 fork 之前打开：
            //   fork 之后父进程再以 O_TRUNC 打开 stdout/stderr，可能抢在子进程写完之后把文件清空，
            //   表现为并发判题偶发"程序有输出，但回传的 stdout 为空"（真实竞态）。
            //   先打开再 fork，子进程直接继承这三个 fd，父进程只负责 wait4。
            // O_NOFOLLOW：父进程只认自己刚创建的普通文件；即使同名位置被换成符号链接，
            // 也不会把读写落到 run 目录之外。
            int _stdin_fd = open(_stdin.c_str(), O_CREAT | O_RDONLY | O_NOFOLLOW, 0644);
            int _stdout_fd = open(_stdout.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_NOFOLLOW, 0644);
            int _stderr_fd = open(_stderr.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_NOFOLLOW, 0644);
            if (_stdin_fd < 0 || _stdout_fd < 0 || _stderr_fd < 0)
            {
                LOG(ERROR) << "内部打开文件时出错" << "\n";
                return -1;
            }
            int pid = fork();
            if (pid < 0)
            {
                LOG(ERROR) << "内部创建子进程失败" << "\n";
                close(_stdin_fd);
                close(_stdout_fd);
                close(_stderr_fd);
                return -2;
            }
            else if (pid == 0)
            {
                // 独立进程组：父进程超时后可以 kill(-pid) 把用户程序 fork 出来的子孙一起收掉。
                // 必须在 exec 前设置；失败说明环境异常，按沙箱失败处理，不执行用户代码。
                if (setpgid(0, 0) != 0)
                    _exit(125);

                // 0/1/2 全部重定向到临时文件：不接 stdin 的话，
                // 子进程会继承 compile_server 自己的终端标准输入，读一下就把服务卡住了
                dup2(_stdin_fd, 0);
                dup2(_stderr_fd, 2);
                dup2(_stdout_fd, 1);
                // 进程启动时可能继承了"忽略 SIGXFSZ"之类的设置（比如从某些 shell/守护进程里起的），
                // 那样超出文件大小限制时 write 只返回 EFBIG、程序继续空转，表现成 TLE 而不是"输出过多"。
                // 用户的程序不需要继承我们这边的任何信号处置，统一恢复默认。
                signal(SIGXFSZ, SIG_DFL);
                signal(SIGPIPE, SIG_DFL);

                SetProclimit(cpu_limit, mem_limit);
                if (!SandboxChild(temp_abs))
                    _exit(125); // 125 专门表示"沙箱没准备好，没敢执行"，与用户自己的退出码区分开
                // 清空继承的环境变量：compile_server 可能带着 OJ_JWT_SECRET、数据库口令、
                // SMTP 口令等敏感信息，绝不能让用户代码读到。只保留最小 PATH/LANG。
                char *const envp[] = {
                    (char *)"PATH=/usr/bin:/bin",
                    (char *)"LANG=C",
                    (char *)"LC_ALL=C",
                    (char *)"PYTHONDONTWRITEBYTECODE=1",
                    nullptr};
                if (python)
                    execle(program, "python3", script, (char *)nullptr, envp);
                else
                    execle(program, exe_abs, (char *)nullptr, envp);
                // exec 都失败了（多半是权限/文件被删），127 比 1 更准确：
                // 1 是"答案错误"的约定，别让 exec 失败伪装成 WA
                _exit(127);
            }
            else
            {
                close(_stdin_fd);
                close(_stdout_fd);
                close(_stderr_fd);

                // 与子进程里的 setpgid 互为兜底：谁先执行都不会让进程组漏设。
                setpgid(pid, pid);

                int status = 0;
                struct rusage ru;
                memset(&ru, 0, sizeof(ru));
                // 墙钟兜底：RLIMIT_CPU 只对"真正在跑 CPU"的程序生效，pause()/sleep 循环不耗 CPU，
                // 没有这一层父进程会永久阻塞在 wait4 上，占住一个判题槽位。
                // 正常 CPU 限制为 cpu_limit 秒，这里多给 2 秒启动/退出余量。
                const int wall_sec = (cpu_limit > 0 ? cpu_limit : 1) + 2;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(wall_sec);
                bool timed_out = false;
                while (true)
                {
                    const pid_t r = wait4(pid, &status, WNOHANG, &ru);
                    if (r == pid)
                        break;
                    if (r < 0)
                    {
                        if (errno == EINTR)
                            continue;
                        LOG(ERROR) << "内部等待子进程失败: " << strerror(errno) << "\n";
                        return -3;
                    }
                    if (std::chrono::steady_clock::now() >= deadline)
                    {
                        timed_out = true;
                        LOG(WARNING) << "运行超过墙钟上限 " << wall_sec << "s，强制杀死进程组 pgid=" << pid << "\n";
                        if (kill(-pid, SIGKILL) != 0)
                            kill(pid, SIGKILL);
                        // 收尸必须阻塞到成功；否则会留下僵尸并让槽位计数错误。
                        while (wait4(pid, &status, 0, &ru) < 0)
                        {
                            if (errno != EINTR)
                            {
                                LOG(ERROR) << "回收被墙钟杀死的子进程失败: " << strerror(errno) << "\n";
                                return -3;
                            }
                        }
                        break;
                    }
                    usleep(10000); // 10ms 轮询：对判题延迟影响可忽略，也避免忙等
                }
                // 子进程正常退出也可能留下后台子孙；进程组还在就一起清掉，避免占着槽位/写文件。
                // 正常退出时通常只剩空组，kill 返回 ESRCH 属正常。
                kill(-pid, SIGKILL);

                if (time_ms != nullptr)
                {
                    long ms = (ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000 +
                              (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1000;
                    *time_ms = static_cast<int>(ms);
                }
                if (mem_kb != nullptr)
                    *mem_kb = static_cast<int>(ru.ru_maxrss);
                // 用 shell 的约定统一成"一个数"，调用方只看这个数就知道发生了什么：
                //   0~127   程序自己的退出码（0 = 正常结束）
                //   128+n   被信号 n 杀死（如 128+24=152 超时、128+6=134 abort）
                int code;
                if (timed_out)
                {
                    // 墙钟超时按 TLE 上报，而不是"SIGKILL 被杀"；CodeToDesc 对 SIGXCPU 有 TLE 文案。
                    code = 128 + SIGXCPU;
                }
                else if (WIFEXITED(status))
                {
                    code = WEXITSTATUS(status);
                }
                else if (WIFSIGNALED(status))
                {
                    code = 128 + WTERMSIG(status);
                }
                else
                {
                    LOG(ERROR) << "内部子进程状态异常: " << status << "\n";
                    return -3;
                }
                LOG(INFO) << "运行完毕, 退出码: " << code << "\n";
                return code;
                /*
                    返回值大于等于128 收到信号，异常
                    返回值0 正常
                    返回值1 测试用例未全部通过（tail.cpp 的约定）
                    返回值小于0 内部错误
                */
            }
        }
    };
}