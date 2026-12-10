#pragma once
#include "../../../libs/vendor/httplib.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <jsoncpp/json/json.h>
#include "oj_control.hpp"
#include "user_control.hpp"
#include "admin_control.hpp"
#include "forum_control.hpp"
#include "route_common.hpp"

extern ns_user_control::UserControl user_ctrl;

namespace ns_routes
{
void RegisterUserRoutes(httplib::Server &svr)
{
    using namespace httplib;
    using ns_user_control::UserControl;
    // ---------------- 用户系统路由 ----------------
    // 注册
    svr.Post("/register", [](const Request &req, Response &res)
             {
                 int http_code = 500;
                 std::string out;
                 user_ctrl.Register(req.body, &http_code, &out);
                 res.status = http_code;
                 res.set_content(out, "application/json;charset=utf-8"); });
    // 注册验证码：邮箱注册改为"6 位数字验证码"，点发送时现发
    svr.Post("/register/send-code", [](const Request &req, Response &res)
             {
                 int http_code = 500;
                 std::string out;
                 user_ctrl.SendRegisterCode(req.body, req.remote_addr, &http_code, &out);
                 res.status = http_code;
                 res.set_header("Cache-Control", "no-store");
                 res.set_content(out, "application/json;charset=utf-8"); });

    // 登录：成功后通过 Set-Cookie 下发 token
    svr.Post("/login", [](const Request &req, Response &res)
             {
                 int http_code = 500;
                 std::string out, set_cookie;
                 user_ctrl.Login(req.body, req.remote_addr, &http_code, &out, &set_cookie);
                 res.status = http_code;
                 if (!set_cookie.empty())
                     res.set_header("Set-Cookie", set_cookie);
                 // 登录成功同时下发导航栏提示 Cookie：用户名/是否管理员。
                 // 这样页面首屏就能渲染出完整导航，nav-arena.js 不用再异步插入"管理"。
                 if (http_code == 200 && !set_cookie.empty())
                 {
                     Json::Value login_out;
                     Json::Reader login_reader;
                     if (login_reader.parse(out, login_out) && login_out["data"].isObject())
                     {
                         const Json::Value &user = login_out["data"];
                         ns_routes::SetNavHintCookies(res, user["username"].asString(),
                                                      user["role"].asInt());
                     }
                 }
                 res.set_content(out, "application/json;charset=utf-8"); });
    // ---------------- E2：找回密码 / 修改密码 ----------------
    svr.Post("/reset/send-code", [](const Request &req, Response &res)
             {
                 int http_code = 500;
                 std::string out;
                 user_ctrl.SendResetCode(req.body, req.remote_addr, &http_code, &out);
                 res.status = http_code;
                 res.set_header("Cache-Control", "no-store");
                 res.set_content(out, "application/json;charset=utf-8"); });
    svr.Post("/reset", [](const Request &req, Response &res)
             {
                 int http_code = 500;
                 std::string out;
                 user_ctrl.ResetPassword(req.body, &http_code, &out);
                 res.status = http_code;
                 res.set_header("Cache-Control", "no-store");
                 res.set_content(out, "application/json;charset=utf-8"); });
    // 登录态改密：成功后重发 Cookie（token_version 变了，旧 token 立即失效）
    svr.Post("/account/password", [](const Request &req, Response &res)
             {
                 int http_code = 500;
                 std::string out, set_cookie;
                 user_ctrl.ChangePassword(req.get_header_value("Cookie"), req.body,
                                          &http_code, &out, &set_cookie);
                 res.status = http_code;
                 if (!set_cookie.empty())
                     res.set_header("Set-Cookie", set_cookie);
                 res.set_header("Cache-Control", "no-store");
                 res.set_content(out, "application/json;charset=utf-8"); });

    // C-2：换绑邮箱（新邮箱验证码 + 当前密码）
    svr.Post("/account/email/send-code", [](const Request &req, Response &res)
             {
        int http_code = 500;
        std::string out;
        user_ctrl.SendBindCode(req.get_header_value("Cookie"), req.body, req.remote_addr, &http_code, &out);
        res.status = http_code;
        res.set_header("Cache-Control", "no-store");
        res.set_content(out, "application/json;charset=utf-8"); });

    svr.Post("/account/email", [](const Request &req, Response &res)
             {
        int http_code = 500;
        std::string out;
        user_ctrl.ChangeEmail(req.get_header_value("Cookie"), req.body, &http_code, &out);
        res.status = http_code;
        res.set_header("Cache-Control", "no-store");
        res.set_content(out, "application/json;charset=utf-8"); });

    // 注销：拉黑当前 token + 清 Cookie + 跳回首页
    svr.Get("/logout", [](const Request &req, Response &res)
            {
                std::string set_cookie;
                user_ctrl.Logout(req.get_header_value("Cookie"), &set_cookie);
                res.set_header("Set-Cookie", set_cookie);
                ns_routes::ClearNavHintCookies(res);
                res.status = 302;
                res.set_header("Location", "/"); });
    // 查询当前登录用户（导航栏渲染用）
    svr.Get("/me", [](const Request &req, Response &res)
            {
                Json::Value payload;
                if (!user_ctrl.CheckToken(req.get_header_value("Cookie"), &payload))
                {
                    res.status = 401;
                    res.set_content(R"({"code":4001,"msg":"未登录","data":null})",
                                    "application/json;charset=utf-8");
                    return;
                }
                Json::Value data;
                data["id"] = payload["sub"];
                data["username"] = payload["username"];
                // 角色现查库：JWT 里的 role 是签发时的快照，降权后要立刻生效
                ns_user_model::User me;
                if (user_ctrl.GetUserById(static_cast<uint64_t>(payload["sub"].asInt64()), &me))
                {
                    data["role"] = me.role;
                    data["email"] = me.email;
                    data["verified"] = me.verified;
                }
                else
                {
                    data["role"] = 0;
                    data["email"] = "";
                    data["verified"] = 0;
                }
                res.set_content(UserControl::MakeResp(0, "ok", data),
                                "application/json;charset=utf-8"); });

    // ==================== 邮箱验证 ====================
    svr.Get("/verify-email", [](const Request &req, Response &res)
            {
                std::string token = req.has_param("token") ? req.get_param_value("token") : "";
                int code = 200;
                std::string html;
                user_ctrl.VerifyEmail(token, &code, &html);
                res.status = code;
                res.set_content(html, "text/html;charset=utf-8");
                res.set_header("Cache-Control", "no-store"); });

    svr.Post("/resend-verify", [](const Request &req, Response &res)
             {
                 int code = 200;
                 std::string out;
                 user_ctrl.ResendVerify(req.get_header_value("Cookie"), &code, &out);
                 res.status = code;
                 res.set_content(out, "application/json;charset=utf-8"); });
}
} // namespace ns_routes
