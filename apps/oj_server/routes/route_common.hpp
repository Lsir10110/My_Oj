#pragma once
#include "../../../libs/vendor/httplib.h"
#include <cstdlib>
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

// 分页页码：新链接统一用 page，旧链接的 p 仍然兼容（书签、脚本和既有测试不受影响）。
inline int PageParam(const httplib::Request &req)
{
    const char *key = req.has_param("page") ? "page" : (req.has_param("p") ? "p" : nullptr);
    if (key == nullptr)
        return 1;
    int page = std::atoi(req.get_param_value(key).c_str());
    return page < 1 ? 1 : page;
}

// 导航栏提示 Cookie（非 HttpOnly，只用于首屏渲染）：
// 登录成功时由服务端写入，导航栏第一帧就能画出用户名和"管理"入口，
// 不再等 /me 回来才注入，避免切换/刷新时导航闪跳。
// 它不含任何凭据：/admin/* 仍由服务端现查库鉴权；手动改这个 Cookie
// 最多让自己多看到一个入口，点进去一样 401/403。
inline void SetNavHintCookies(httplib::Response &res, const std::string &username, int role)
{
    // Max-Age 与登录 token 有效期保持一致（7200s），过期后由 /me 重新同步
    const char *attrs = "; Path=/; SameSite=Lax; Max-Age=7200";
    res.set_header("Set-Cookie", "oj_nav_user=" + UrlEncode(username) + attrs);
    res.set_header("Set-Cookie", std::string("oj_nav_admin=") + (role == 1 ? "1" : "") + attrs);
}

// 退出登录时清掉提示 Cookie，避免下一页还渲染出旧用户名
inline void ClearNavHintCookies(httplib::Response &res)
{
    res.set_header("Set-Cookie", "oj_nav_user=; Path=/; SameSite=Lax; Max-Age=0");
    res.set_header("Set-Cookie", "oj_nav_admin=; Path=/; SameSite=Lax; Max-Age=0");
}
} // namespace ns_routes
