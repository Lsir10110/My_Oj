#pragma once
#include "../../../libs/vendor/httplib.h"
#include <string>

namespace ns_routes
{
// 登录回跳：把原始路径（含查询串）作为 next 参数，只编码一次
inline std::string UrlEncode(const std::string &in)
{
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(in.size() * 3);
    for (unsigned char c : in)
    {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
            out.push_back(static_cast<char>(c));
        else
        {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

inline std::string LoginRedirect(const httplib::Request &req)
{
    return "/login.html?next=" + UrlEncode(req.target);
}
} // namespace ns_routes
