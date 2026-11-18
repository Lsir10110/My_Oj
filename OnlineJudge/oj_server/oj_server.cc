#include "../comm/httplib.h"
#include <iostream>
#include <signal.h>
#include <boost/algorithm/string.hpp>
#include <jsoncpp/json/json.h>
#include "oj_control.hpp"
#include "user_control.hpp"
#include "admin_control.hpp"
using namespace httplib;
using namespace ns_control;
using namespace ns_user_control;

Control *ctrl_ptr = nullptr;
void Recovery(int signal)
{
    ctrl_ptr->Recovery();
}

// 用户系统全局对象（内部有互斥锁，多线程安全）
UserControl user_ctrl;
int main()
{
    signal(SIGQUIT, Recovery);
    Server svr;
    Control ctrl;
    ctrl_ptr = &ctrl;
    // 管理端：共用同一个 user_ctrl（注销黑名单/限流状态都在里面），不能自己 new 一个
    ns_admin_control::AdminControl admin_ctrl(&user_ctrl);

    // 异步判题默认开启（S12）：提交入队立刻返回，后台 worker 判完回填。
    // 需要排查判题链路时可以 OJ_ASYNC_JUDGE=0 退回同步模式（行为和 S11 之前一致）。
    const char *async_env = getenv("OJ_ASYNC_JUDGE");
    const bool async_off = (async_env != nullptr && std::string(async_env) == "0");
    if (!async_off)
    {
        ctrl.EnableAsyncJudge();
        ctrl.StartWorker();
        LOG(INFO) << "异步判题已开启（默认），后台 worker 已启动\n";
    }
    else
    {
        LOG(INFO) << "异步判题已关闭（OJ_ASYNC_JUDGE=0），走同步判题\n";
    }

    // 静态资源（wwwroot 下放 index.html / login.html / register.html）
    svr.set_base_dir("./wwwroot");

    // 获取全部题目

    svr.Get("/all_questions", [&ctrl](const Request &req, Response &res)
            { std::string html;
                ctrl.AllQuestions(&html);
                res.set_content(html, "text/html;charset=utf-8"); });

    // 获取指定题目
    svr.Get(R"(/question/(\d+))", [&ctrl](const Request &req, Response &res)
            {
        std::string number = req.matches[1];
        std::string html;
        ctrl.OneQuestion(number,&html);
        res.set_content(html,"text/html;charset=utf-8"); });

    // 提交记录列表（公开，不要求登录）
    svr.Get("/submissions", [&ctrl](const Request &req, Response &res)
            {
                std::string html;
                if (!ctrl.AllSubmissions(&html))
                {
                    res.status = 500;
                    res.set_content("提交记录加载失败", "text/plain;charset=utf-8");
                    return;
                }
                res.set_content(html, "text/html;charset=utf-8"); });

    // 单次提交详情（公开，不要求登录）
    svr.Get(R"(/submission/(\d+))", [&ctrl](const Request &req, Response &res)
            {
                std::string html;
                if (!ctrl.OneSubmission(req.matches[1], &html))
                {
                    res.status = 404;
                    res.set_content("<h2>404</h2><p>这条提交记录不存在。</p>",
                                    "text/html;charset=utf-8");
                    return;
                }
                res.set_content(html, "text/html;charset=utf-8"); });

    // ---------------- 用户系统路由 ----------------
    // 注册
    svr.Post("/register", [](const Request &req, Response &res)
             {
                 int http_code = 500;
                 std::string out;
                 user_ctrl.Register(req.body, &http_code, &out);
                 res.status = http_code;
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
                 res.set_content(out, "application/json;charset=utf-8"); });
    // 注销：拉黑当前 token + 清 Cookie + 跳回首页
    svr.Get("/logout", [](const Request &req, Response &res)
            {
                std::string set_cookie;
                user_ctrl.Logout(req.get_header_value("Cookie"), &set_cookie);
                res.set_header("Set-Cookie", set_cookie);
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
                    data["role"] = me.role;
                else
                    data["role"] = 0;
                res.set_content(UserControl::MakeResp(0, "ok", data),
                                "application/json;charset=utf-8"); });

    // ---------- 管理端（P1：鉴权地基 + 占位页） ----------
    // 每个管理路由的第一行都必须鉴权。前端只负责隐藏入口，服务端才是权限边界。
    auto require_admin = [&admin_ctrl](const Request &req, Response &res,
                                       ns_user_model::User *admin) -> bool
    {
        int rc = admin_ctrl.CheckAdmin(req.get_header_value("Cookie"), admin);
        if (rc == 0)
            return true;
        // 401 未登录（去登录页）；403 已登录但无权限（给说明页，不跳转，避免误导）
        res.status = (rc == -1) ? 401 : 403;
        res.set_content(ns_admin_control::AdminControl::ErrorPage(res.status),
                        "text/html;charset=utf-8");
        return false;
    };

    svr.Get("/admin", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        std::string hint = "欢迎，" + admin.username + "。当前是管理端第一期（P1 鉴权地基）："
                           "路由守卫、角色校验和导航入口已就绪，题目管理会在后续阶段逐个接进来。";
        if (!admin_ctrl.AdminPage("管理后台", hint, &html))
        {
            res.status = 500;
            res.set_content("页面渲染失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get("/admin/problems", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        std::string hint = "题目管理尚未开放：计划先把题目元数据迁到数据库（P2），"
                           "再依次接入列表、新增、编辑与下线。";
        if (!admin_ctrl.AdminPage("题目管理", hint, &html))
        {
            res.status = 500;
            res.set_content("页面渲染失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // 判断题目(测试用例+compile_and_run)——需要登录态
    svr.Post(R"(/judge/(\d+))", [&ctrl](const Request &req, Response &res)
             {
                 Json::Value user;
                 if (!user_ctrl.CheckToken(req.get_header_value("Cookie"), &user))
                 {
                     res.status = 401;
                     res.set_content(R"({"code":4001,"msg":"请先登录后再提交代码","data":null})",
                                     "application/json;charset=utf-8");
                     return;
                 }
                 std::string number = req.matches[1];
                 // sub 是 JWT 里的用户 id（登录时写入），用于把提交记录挂到人身上
                 uint64_t user_id = static_cast<uint64_t>(user["sub"].asInt64());
                 std::string result;
                 if (ctrl.AsyncJudgeEnabled())
                     ctrl.JudgeAsync(user_id, number, req.body, &result);
                 else
                     ctrl.Judge(user_id, number, req.body, &result);
                 res.set_content(result, "application/json;charset=utf-8"); });

    // S11c：判题进度轮询（前端提交后拿它刷"判题中"）。公开，不要求登录：
    // 详情页本来就不登录也能看，这里没有多暴露任何东西。
    svr.Get(R"(/submission/(\d+)/status)", [&ctrl](const Request &req, Response &res)
            {
        std::string number = req.matches[1];
        std::string json;
        bool found = false;
        ctrl.SubmissionStatus(number, &json, &found);
        res.status = found ? 200 : 404;
        res.set_content(json, "application/json;charset=utf-8"); });

    svr.listen("0.0.0.0", 8080);
    return 0;
}