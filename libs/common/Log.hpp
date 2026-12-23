#pragma once
#include <iostream>
#include <sstream>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <string>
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

    // trace 上下文是线程局部的，只在当前线程的日志里追加，不改变无上下文日志的格式。
    inline std::string &TraceBuffer()
    {
        static thread_local std::string trace;
        return trace;
    }

    // 只允许安全字符，最多 96 字符；换行/控制字符等一律替换为下划线，防止日志注入。
    inline std::string SanitizeTrace(const std::string &raw)
    {
        static const char *allowed = "_.=;:-";
        const size_t max_len = 96;
        std::string out;
        out.reserve(raw.size() < max_len ? raw.size() : max_len);
        for (size_t i = 0; i < raw.size() && out.size() < max_len; i++)
        {
            const unsigned char c = static_cast<unsigned char>(raw[i]);
            if (std::isalnum(c) || std::strchr(allowed, static_cast<int>(c)) != nullptr)
                out.push_back(static_cast<char>(c));
            else
                out.push_back('_');
        }
        return out;
    }

    inline const std::string &CurrentTrace()
    {
        return TraceBuffer();
    }

    inline const char *TraceHeaderName()
    {
        return "X-OJ-Trace-Id";
    }

    // 在请求入口/worker 认领后设置上下文，离开作用域自动恢复该线程原来的上下文。
    class ScopedContext
    {
    public:
        explicit ScopedContext(const std::string &trace) : old_(TraceBuffer())
        {
            TraceBuffer() = SanitizeTrace(trace);
        }
        ~ScopedContext() { TraceBuffer() = old_; }
        ScopedContext(const ScopedContext &) = delete;
        ScopedContext &operator=(const ScopedContext &) = delete;

    private:
        std::string old_;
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

        const std::string &trace = CurrentTrace();
        if (!trace.empty())
        {
            message += "[trace ";
            message += trace;
            message += "]";
        }

        std::cout << message;
        return std::cout;
    }
#define LOG(level) Log(#level, __FILE__, __LINE__)
}