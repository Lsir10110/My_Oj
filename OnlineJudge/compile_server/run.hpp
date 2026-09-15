#pragma once
#include <iostream>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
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
        }
        static int Run(const std::string &file_name, int cpu_limit, int mem_limit)
        {
            int pid = fork();
            std::string _execute = PathUtil::Exe(file_name);
            std::string _stdin = PathUtil::StdIn(file_name);
            std::string _stdout = PathUtil::StdOut(file_name);
            std::string _stderr = PathUtil::StdErr(file_name);

            umask(0);
            int _stdin_fd = open(_stdin.c_str(), O_CREAT | O_RDONLY, 0644);
            int _stdout_fd = open(_stdout.c_str(), O_CREAT | O_WRONLY, 0644);
            int _stderr_fd = open(_stderr.c_str(), O_CREAT | O_WRONLY, 0644);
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
                dup2(_stderr_fd, 2);
                dup2(_stdout_fd, 1);
                SetProclimit(cpu_limit, mem_limit);
                execl(_execute.c_str(), _execute.c_str(),nullptr);
                exit(1);
            }
            else
            {
                close(_stdin_fd);
                close(_stdout_fd);
                close(_stderr_fd);

                int status;
                waitpid(pid, &status, 0);
                LOG(INFO) << "运行完毕,info: " << (status & 0x7F) << "\n";
                return status & 0x7F;
                /*
                    返回值大于0 收到信号，异常
                    返回值为0 正常
                    返回值小于0 内部错误
                */
            }
        }
    };
}