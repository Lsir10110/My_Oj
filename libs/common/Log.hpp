#pragma once
#include <iostream>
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
    inline std::ostream &Log(const std::string &Level, const std::string &file_name, int line)
    {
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