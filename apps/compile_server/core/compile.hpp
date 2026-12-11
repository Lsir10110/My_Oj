#pragma once
#include <iostream>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <climits>
#include <cstring>
#include <chrono>
#include <cerrno>
#include <signal.h>
#include <sys/resource.h>
#include "../../../libs/common/Util.hpp"
#include "../../../libs/common/Log.hpp"
#include "sandbox.hpp"
namespace ns_compiler
{
    using namespace ns_log;
    using namespace ns_util;
    class compiler
    {
    public:
        compiler() {}
        static bool Compile(std::string &file_name, const std::string &run_dir)
        {
            int pid = fork();
            if (pid < 0)
            {
                LOG(ERROR) << "内部错误，创建子进程失败" << "\n";
                return false;
            }
            else if (pid == 0)
            {
                umask(0);
                int _stderr = open(PathUtil::CompileError(file_name).c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
                if (_stderr < 0)
                {
                    LOG(WARNING) << "没有成功生成stderr文件" << "\n";
                    exit(1);
                }
                dup2(_stderr, 2);

                // 编译器也跑不可信输入：限制 CPU/内存/输出/文件数，防止一个恶意模板把 g++ 拖死。
                // CPU 软限制 10s、硬限制 11s；墙钟兜底在父进程（15s）。
                struct rlimit cpu_rlimit;
                cpu_rlimit.rlim_cur = 10;
                cpu_rlimit.rlim_max = 11;
                setrlimit(RLIMIT_CPU, &cpu_rlimit);
                struct rlimit as_rlimit;
                as_rlimit.rlim_cur = 1024ULL * 1024 * 1024;
                as_rlimit.rlim_max = 1024ULL * 1024 * 1024;
                setrlimit(RLIMIT_AS, &as_rlimit);
                struct rlimit fsize_rlimit;
                fsize_rlimit.rlim_cur = 64ULL * 1024 * 1024;
                fsize_rlimit.rlim_max = 64ULL * 1024 * 1024;
                setrlimit(RLIMIT_FSIZE, &fsize_rlimit);
                struct rlimit core_rlimit;
                core_rlimit.rlim_cur = 0;
                core_rlimit.rlim_max = 0;
                setrlimit(RLIMIT_CORE, &core_rlimit);
                struct rlimit nofile_rlimit;
                nofile_rlimit.rlim_cur = 256;
                nofile_rlimit.rlim_max = 256;
                setrlimit(RLIMIT_NOFILE, &nofile_rlimit);

                // 编译器同样跑不可信输入：恶意 #include 会把任意文件内容塞进报错信息，
                // 再原样回传给用户（等于一个"读文件"原语）。所以 g++ 也上同一套文件系统沙箱，
                // 但只放开本次请求的 run 目录，而不是整个 temp；TMPDIR 也指到 run 目录。
                char temp_abs[PATH_MAX];
                if (realpath(run_dir.c_str(), temp_abs) == nullptr)
                    strncpy(temp_abs, ".", sizeof(temp_abs) - 1);
                setenv("TMPDIR", temp_abs, 1);
                // 编译器也需要 NO_NEW_PRIVS + seccomp：恶意 #include 不该顺手联网。
                prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
                if (ns_sandbox::Enabled())
                {
                    std::string sb_err;
                    if (!ns_sandbox::Restrict(temp_abs, &sb_err))
                    {
                        LOG(ERROR) << "编译沙箱初始化失败：" << sb_err << "\n";
                        exit(125);
                    }
                }
                if (ns_sandbox::NetworkEnabled())
                {
                    std::string net_err;
                    if (!ns_sandbox::RestrictNetwork(&net_err))
                    {
                        LOG(ERROR) << "编译网络沙箱初始化失败：" << net_err << "\n";
                        exit(125);
                    }
                }

                execlp("g++", "g++", "-o", PathUtil::Exe(file_name).c_str(),
                       PathUtil::Src(file_name).c_str(), "-D", "COMPILER_ONLINE", "-std=c++11", nullptr);
                LOG(ERROR) << "g++程序替换失败，可能是参数错误" << "\n";
                exit(2);
            }
            else
            {
                // 父进程墙钟兜底：g++ 被恶意模板/超长 include 卡住时，不能永久占住编译槽位。
                int status = 0;
                bool timed_out = false;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
                while (true)
                {
                    const pid_t r = waitpid(pid, &status, WNOHANG);
                    if (r == pid)
                        break;
                    if (r < 0)
                    {
                        if (errno == EINTR)
                            continue;
                        LOG(ERROR) << "内部等待编译进程失败: " << strerror(errno) << "\n";
                        return false;
                    }
                    if (std::chrono::steady_clock::now() >= deadline)
                    {
                        timed_out = true;
                        LOG(WARNING) << "编译超过墙钟上限 15s，强制杀死 pid=" << pid << "\n";
                        kill(pid, SIGKILL);
                        while (waitpid(pid, &status, 0) < 0)
                        {
                            if (errno != EINTR)
                            {
                                LOG(ERROR) << "回收被墙钟杀死的编译进程失败: " << strerror(errno) << "\n";
                                return false;
                            }
                        }
                        break;
                    }
                    usleep(10000);
                }
                if (timed_out)
                {
                    // 给用户一个明确的编译失败原因，而不是空错误文件。
                    FileUtil::WriteFile(PathUtil::CompileError(file_name), "编译超时（上限 15 秒）\n");
                    return false;
                }
                if (FileUtil::IsFileExists(PathUtil::Exe(file_name)))
                {
                    // 编译子进程里 umask(0)，g++ 产出的可执行文件是 0777（谁都能改）。
                    // 收回到 0755：降权后用户程序要能执行它，但不需要"可写"。
                    chmod(PathUtil::Exe(file_name).c_str(), 0755);
                    LOG(INFO) << "编译成功" << "\n";
                    return true;
                }
                LOG(ERROR) << "编译失败，没有正确生成可执行程序" << "\n";
                return false;
            }
        }

        // Python 没有独立的编译产物：这里用 py_compile 做语法检查。
        // 语法错误写进 compile_error，和 g++ 的失败路径保持一致。
        static bool CompilePython(std::string &file_name, const std::string &run_dir)
        {
            int pid = fork();
            if (pid < 0)
            {
                LOG(ERROR) << "内部错误，创建 Python 语法检查进程失败\n";
                return false;
            }
            else if (pid == 0)
            {
                umask(0);
                int _stderr = open(PathUtil::CompileError(file_name).c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
                if (_stderr < 0)
                    exit(1);
                dup2(_stderr, 2);

                struct rlimit cpu_rlimit;
                cpu_rlimit.rlim_cur = 10;
                cpu_rlimit.rlim_max = 11;
                setrlimit(RLIMIT_CPU, &cpu_rlimit);
                struct rlimit as_rlimit;
                as_rlimit.rlim_cur = 1024ULL * 1024 * 1024;
                as_rlimit.rlim_max = 1024ULL * 1024 * 1024;
                setrlimit(RLIMIT_AS, &as_rlimit);
                struct rlimit fsize_rlimit;
                fsize_rlimit.rlim_cur = 64ULL * 1024 * 1024;
                fsize_rlimit.rlim_max = 64ULL * 1024 * 1024;
                setrlimit(RLIMIT_FSIZE, &fsize_rlimit);
                struct rlimit core_rlimit;
                core_rlimit.rlim_cur = 0;
                core_rlimit.rlim_max = 0;
                setrlimit(RLIMIT_CORE, &core_rlimit);
                struct rlimit nofile_rlimit;
                nofile_rlimit.rlim_cur = 256;
                nofile_rlimit.rlim_max = 256;
                setrlimit(RLIMIT_NOFILE, &nofile_rlimit);

                char temp_abs[PATH_MAX];
                if (realpath(run_dir.c_str(), temp_abs) == nullptr)
                    strncpy(temp_abs, ".", sizeof(temp_abs) - 1);
                setenv("TMPDIR", temp_abs, 1);
                setenv("PYTHONDONTWRITEBYTECODE", "1", 1);
                prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
                if (ns_sandbox::Enabled())
                {
                    std::string sb_err;
                    if (!ns_sandbox::Restrict(temp_abs, &sb_err))
                    {
                        LOG(ERROR) << "Python 语法检查沙箱初始化失败：" << sb_err << "\n";
                        exit(125);
                    }
                }
                if (ns_sandbox::NetworkEnabled())
                {
                    std::string net_err;
                    if (!ns_sandbox::RestrictNetwork(&net_err))
                    {
                        LOG(ERROR) << "Python 语法检查网络沙箱初始化失败：" << net_err << "\n";
                        exit(125);
                    }
                }
                char *const envp[] = {
                    (char *)"PATH=/usr/bin:/bin",
                    (char *)"LANG=C",
                    (char *)"LC_ALL=C",
                    (char *)"PYTHONDONTWRITEBYTECODE=1",
                    nullptr};
                execle("/usr/bin/python3", "python3", "-m", "py_compile",
                       PathUtil::PySrc(file_name).c_str(), (char *)nullptr, envp);
                LOG(ERROR) << "python3 程序替换失败\n";
                exit(2);
            }
            else
            {
                int status = 0;
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
                while (true)
                {
                    const pid_t r = waitpid(pid, &status, WNOHANG);
                    if (r == pid)
                        break;
                    if (r < 0)
                    {
                        if (errno == EINTR)
                            continue;
                        LOG(ERROR) << "内部等待 Python 语法检查失败: " << strerror(errno) << "\n";
                        return false;
                    }
                    if (std::chrono::steady_clock::now() >= deadline)
                    {
                        LOG(WARNING) << "Python 语法检查超过 15s，强制杀死 pid=" << pid << "\n";
                        kill(pid, SIGKILL);
                        while (waitpid(pid, &status, 0) < 0)
                        {
                            if (errno != EINTR)
                                return false;
                        }
                        FileUtil::WriteFile(PathUtil::CompileError(file_name), "Python 语法检查超时（上限 15 秒）\n");
                        return false;
                    }
                    usleep(10000);
                }
                if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
                {
                    LOG(INFO) << "Python 语法检查通过\n";
                    return true;
                }
                LOG(ERROR) << "Python 语法检查失败\n";
                return false;
            }
        }

        ~compiler() {}
    };
}