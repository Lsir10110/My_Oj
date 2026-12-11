#pragma once
#include <iostream>
#include <sys/stat.h>
#include <fstream>
#include <unistd.h>
#include <vector>
#include <sys/time.h>
#include <boost/algorithm/string.hpp>
#include <atomic>
#include <sys/types.h>
namespace ns_util
{
    const std::string temp_path = "./temp/";
    class TimeUtil
    {
    public:
        static std::string GetTimeStamp()
        {
            struct timeval _tm;
            gettimeofday(&_tm, nullptr);
            return std::to_string(_tm.tv_sec);
        }
        static std::string GetTimeMs()
        {
            struct timeval _tm;
            gettimeofday(&_tm, nullptr);
            return std::to_string(_tm.tv_sec * 1000 + _tm.tv_usec / 1000);
        }
    };
    class PathUtil
    {
    public:
        // 构建源文件加路径名的完整文件名称
        static std::string AddSuffix(const std::string &file_name, const std::string &suffix)
        {
            std::string path_name = temp_path;
            path_name += file_name;
            path_name += suffix;
            return path_name;
        }
        static std::string Src(const std::string &file_name)
        {
            return AddSuffix(file_name, ".cpp");
        }
        static std::string PySrc(const std::string &file_name)
        {
            return AddSuffix(file_name, ".py");
        }
        static std::string CompileError(const std::string &file_name)
        {
            return AddSuffix(file_name, "compile_error");
        }
        // 构建exe文件完整名称
        static std::string Exe(const std::string &file_name)
        {
            return AddSuffix(file_name, ".exe");
        }
        static std::string StdIn(const std::string &file_name)
        {
            return AddSuffix(file_name, ".stdin");
        }
        static std::string StdOut(const std::string &file_name)
        {
            return AddSuffix(file_name, ".stdout");
        }
        // 构建该程序对应的标准错误
        static std::string StdErr(const std::string &file_name)
        {
            return AddSuffix(file_name, ".stderr");
        }
    };
    class FileUtil
    {
    public:
        static bool IsFileExists(const std::string &path_name)
        {
            struct stat st;
            if (stat(path_name.c_str(), &st) == 0)
            {
                return true;
            }
            return false;
        }
        static std::string UniqFileName()
        {
            static std::atomic_uint id(0);
            id++;
            std::string ms = TimeUtil::GetTimeMs();
            std::string uniq_id = std::to_string(id);
            // 多台 compile_server 共享同一个 temp/ 目录：只靠"毫秒 + 进程内序号"时，
            // 两个进程可能在同一毫秒各自生成 _1，临时文件名撞车会互相覆盖。
            // 加上 pid 后不同实例天然隔离（同一实例内仍靠原子序号保证唯一）。
            return ms + "_" + std::to_string(getpid()) + "_" + uniq_id;
        }
        static bool WriteFile(const std::string &target, const std::string &content)
        {
            std::ofstream out(target);
            if (!out.is_open())
            {
                return false;
            }
            out.write(content.c_str(), content.size());
            out.close();
            return true;
        }
        static bool ReadFile(const std::string &target, std::string *content, bool keep = false)
        {
            (*content).clear();
            std::ifstream in(target);
            if (!in.is_open())
            {
                return false;
            }
            std::string line;
            while (getline(in, line))
            {
                (*content) += line;
                (*content) += (keep ? "\n" : "");
            }
            in.close();
            return true;
        }
    };
    class StringUtil
    {
    public:
        static void SplitString(const std::string &str, std::vector<std::string> *target, std::string sep)
        {
            boost::split((*target), str, boost::algorithm::is_any_of(sep), boost::algorithm::token_compress_on);
        }
    };
}