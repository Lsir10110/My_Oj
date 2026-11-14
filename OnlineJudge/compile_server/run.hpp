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
#include "../comm/Log.hpp"
#include "../comm/Util.hpp"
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
            // 设置CPU时长
            struct rlimit cpu_rlimit;
            cpu_rlimit.rlim_max = RLIM_INFINITY;
            cpu_rlimit.rlim_cur = cpu_limit;
            setrlimit(RLIMIT_CPU, &cpu_rlimit);

            // 设置内存大小
            struct rlimit mem_rlimit;
            mem_rlimit.rlim_max = RLIM_INFINITY;
            mem_rlimit.rlim_cur = mem_limit * 1024; // 单位KB
            setrlimit(RLIMIT_AS, &mem_rlimit);

            // 限定单个输出文件的大小：用户程序往 stdout 狂写时，撑死写这么多就被系统打断（SIGXFSZ），
            // 否则一个 while(1) cout << "x" 就能把磁盘写满，连带把整台判题机搞死。
            // 读回时还有 1MB 的上限（见 compile_run.hpp kMaxOutputBytes），这里放宽一些，
            // 是为了让"写了 1.5MB 但没超磁盘限制"的程序能正常结束，由读取侧截断并标记 truncated。
            struct rlimit fsize_rlimit;
            fsize_rlimit.rlim_max = RLIM_INFINITY;
            fsize_rlimit.rlim_cur = 4 * 1024 * 1024;
            setrlimit(RLIMIT_FSIZE, &fsize_rlimit);
        }
        // time_ms / mem_kb 是"出参"：调用方传指针就带回去，传 nullptr 就不要。
        // 时间取的是子进程真正吃掉 CPU 的时间（用户态+内核态），不是墙钟；
        // 内存取 ru_maxrss，Linux 上单位是 KB。
        static int Run(const std::string &file_name, int cpu_limit, int mem_limit,
                       int *time_ms = nullptr, int *mem_kb = nullptr)
        {
            int pid = fork();
            std::string _execute = PathUtil::Exe(file_name);
            std::string _stdin = PathUtil::StdIn(file_name);
            std::string _stdout = PathUtil::StdOut(file_name);
            std::string _stderr = PathUtil::StdErr(file_name);

            umask(0);
            int _stdin_fd = open(_stdin.c_str(), O_CREAT | O_RDONLY, 0644);
            int _stdout_fd = open(_stdout.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
            int _stderr_fd = open(_stderr.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
            if (_stdin_fd < 0 || _stdout_fd < 0 || _stderr_fd < 0)
            {
                LOG(ERROR) << "内部打开文件时出错" << "\n";
                return -1;
            }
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
                execl(_execute.c_str(), _execute.c_str(),nullptr);
                exit(1);
            }
            else
            {
                close(_stdin_fd);
                close(_stdout_fd);
                close(_stderr_fd);

                int status = 0;
                struct rusage ru;
                memset(&ru, 0, sizeof(ru));
                // wait4 = waitpid + 附带 rusage：一次系统调用拿到"退出状态"和"资源用量"，
                // 不用再单独 getrusage(RUSAGE_CHILDREN)（那样还会把别的子进程算进来）
                if (wait4(pid, &status, 0, &ru) < 0)
                {
                    LOG(ERROR) << "内部等待子进程失败" << "\n";
                    return -3;
                }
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
                if (WIFEXITED(status))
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