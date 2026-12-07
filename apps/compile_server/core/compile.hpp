#pragma once
#include <iostream>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <climits>
#include <cstring>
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
        static bool Compile(std::string &file_name)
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
                int _stderr = open(PathUtil::CompileError(file_name).c_str(), O_CREAT | O_WRONLY, 0644);
                if (_stderr < 0)
                {
                    LOG(WARNING) << "没有成功生成stderr文件" << "\n";
                    exit(1);
                }
                dup2(_stderr, 2);

                // 编译器同样跑不可信输入：恶意 #include 会把任意文件内容塞进报错信息，
                // 再原样回传给用户（等于一个"读文件"原语）。所以 g++ 也上同一套文件系统沙箱，
                // 只放开系统目录和 temp；TMPDIR 指到 temp，编译中间产物也落在里面。
                char temp_abs[PATH_MAX];
                if (realpath(temp_path.c_str(), temp_abs) == nullptr)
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
                int n = waitpid(pid, nullptr, 0);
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
        ~compiler() {}
    };
}