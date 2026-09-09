#include <iostream>
#include <jsoncpp/json/json.h>
#include <signal.h>
#include "../comm/Util.hpp"
#include "../comm/Log.hpp"
#include "compile.hpp"
#include "run.hpp"

namespace compile_run
{
    using namespace ns_compiler;
    using namespace ns_log;
    using namespace ns_util;
    using namespace ns_runner;
    class CompileAndRun
    {
    public:
        /*
        核心功能，提取in串字段：
        cpu_limit
        mem_limit
        code
        返回out串
        返回码
        请求结果
        */
        static void RemoveTempFile(const std::string &file_name)
        {
            std::string _src = PathUtil::Src(file_name);
            if (FileUtil::IsFileExists(_src))
                unlink(_src.c_str());

            std::string _stdout = PathUtil::StdOut(file_name);
            if (FileUtil::IsFileExists(_stdout))
                unlink(_stdout.c_str());

            std::string _stderr = PathUtil::StdErr(file_name);
            if (FileUtil::IsFileExists(_stderr))
                unlink(_stderr.c_str());

            std::string _compileerr = PathUtil::CompileError(file_name);
            if (FileUtil::IsFileExists(_compileerr))
                unlink(_compileerr.c_str());

            std::string _execute = PathUtil::Exe(file_name);
            if (FileUtil::IsFileExists(_execute))
                unlink(_execute.c_str());

            std::string _stdin = PathUtil::StdIn(file_name);
            if (FileUtil::IsFileExists(_stdin))
                unlink(_stdin.c_str());
        }
        /*
        code < 0 : 内部错误或者代码为空
        code > 0 : 收到信号导致异常崩溃
        code = 0 : 正常运行
        */
        static std::string CodeToDesc(int code, const std::string &file_name)
        {
            std::string mes;
            switch (code)
            {
            case 0:
                mes = "编译运行成功";
                break;
            case -3:
                FileUtil::ReadFile(PathUtil::CompileError(file_name), &mes, true);
                break;
            case -2:
                mes = "发生未知错误";
                break;
            case -1:
                mes = "提交代码为空";
                break;
            case SIGABRT:
                mes = "超出内存限制";
                break;
            case SIGXCPU:
                mes = "超出时间限制";
                break;
            case SIGFPE:
                mes = "浮点数溢出";
                break;
            default:
                mes = "未知错误" + std::to_string(code);
                break;
            }
            return mes;
        }
        static void Start(std::string &in_json, std::string *out_json)
        {
            Json::Value in_value;
            Json::Reader reader;
            reader.parse(in_json, in_value);
            std::string code = in_value["code"].asString();
            std::string input = in_value["input"].asString();
            int cpu_limit = in_value["cpu_limit"].asInt();
            int mem_limit = in_value["mem_limit"].asInt();
            Json::Value out_value;
            std::string file_name;
            int Run_code = 0;
            int status_code = 0;
            if (code.size() == 0)
            {
                status_code = -1;
                goto END;
            }

            file_name = FileUtil::UniqFileName();
            if (!FileUtil::WriteFile(PathUtil::Src(file_name), code))
            {
                status_code = -2;
                goto END;
            }
            if (!compiler::Compile(file_name))
            {
                status_code = -3;
                goto END;
            }
            Run_code = Runner::Run(file_name, cpu_limit, mem_limit);
            if (Run_code < 0)
            {
                status_code = -2;
                goto END;
            }
            else if (Run_code > 0)
            {
                status_code = Run_code;
            }
            else
            {
                status_code = 0;
            }
        END:
            out_value["status"] = status_code;
            out_value["reason"] = CodeToDesc(status_code, file_name);
            if (status_code == 0)
            {
                std::string _stdout;
                FileUtil::ReadFile(PathUtil::StdOut(file_name), &_stdout, true);
                out_value["stdout"] = _stdout;

                std::string _stderr;
                FileUtil::ReadFile(PathUtil::StdErr(file_name), &_stderr, true);
                out_value["stderr"] = _stderr;
            }
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "   ";
            std::unique_ptr<Json::StreamWriter> writer(builder.newStreamWriter());
            std::ostringstream oss;
            writer->write(out_value, &oss);
            *out_json = oss.str();
            RemoveTempFile(file_name);
        }
    };
}