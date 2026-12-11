#pragma once
#include <iostream>
#include <sstream>
#include <cstdlib>
#include <cctype>
#include "./Util.hpp"

namespace ns_log
{
    using namespace ns_util;
    enum
    {
        INFO,
        WARNING,
        ERROR,
        DEBUG,
        FATAL
    };
    inline int LogRank(const std::string &Level)
    {
        if (Level == "FATAL") return 0;
        if (Level == "ERROR") return 1;
        if (Level == "WARNING") return 2;
        if (Level == "INFO") return 3;
        if (Level == "DEBUG") return 4;
        return 3; // 未知级别按 INFO 处理
    }

    inline bool LogEnabled(const std::string &Level)
    {
        static const int threshold = []() {
            const char *env = std::getenv("OJ_LOG_LEVEL");
            if (env == nullptr)
                return 3; // 默认 INFO；DEBUG 默认不输出
            std::string v(env);
            for (size_t i = 0; i < v.size(); i++)
                v[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(v[i])));
            if (v == "DEBUG") return 4;
            if (v == "INFO") return 3;
            if (v == "WARNING" || v == "WARN") return 2;
            if (v == "ERROR") return 1;
            if (v == "FATAL") return 0;
            return 3;
        }();
        return LogRank(Level) <= threshold;
    }

    // 被过滤的日志写入空缓冲，避免把整条日志先格式化再丢掉。
    class NullBuffer : public std::streambuf
    {
    public:
        int overflow(int c) override { return c; }
    };

    inline std::ostream &Log(const std::string &Level, const std::string &file_name, int line)
    {
        static NullBuffer null_buf;
        static std::ostream null_stream(&null_buf);
        if (!LogEnabled(Level))
            return null_stream;
        // 日志基本都会被重定向到文件，而 cout 写文件是全缓冲的：
        // 不开 unitbuf 的话，进程不退出就一条都看不到（排查时极容易误判"没走到这里"）。
        static const bool _log_unitbuf = []() {
            std::cout.setf(std::ios::unitbuf);
            return true;
        }();
        (void)_log_unitbuf;
        std::string message = "[";
        message += Level;
        message += "]";

        message += "[";
        message += file_name;
        message += "]";

        message += "[";
        message += std::to_string(line);
        message += "]";

        message += "[";
        message += TimeUtil::GetTimeStamp();
        message += "]";

        std::cout << message;
        return std::cout;
    }
#define LOG(level) Log(#level, __FILE__, __LINE__)
}