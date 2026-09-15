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