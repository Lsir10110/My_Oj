#include "../../libs/vendor/httplib.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <signal.h>
#include <boost/algorithm/string.hpp>
#include <jsoncpp/json/json.h>
#include "markdown.hpp"
#include "oj_control.hpp"
#include "user_control.hpp"
#include "admin_control.hpp"
#include "forum_control.hpp"
using namespace httplib;
using namespace ns_control;
using namespace ns_user_control;

Control *ctrl_ptr = nullptr;

// 登录回跳：把原始路径（含查询串）作为 next 参数，只编码一次
static std::string UrlEncode(const std::string &in)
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

static std::string LoginRedirect(const Request &req)
{
    return "/login.html?next=" + UrlEncode(req.target);
}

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
    ns_admin_control::AdminControl admin_ctrl(&user_ctrl,
                                              [&ctrl]() { return ctrl.ReloadQuestions(); },
                                              [&ctrl]() { return ctrl.MetricsJson(); });
    // 论坛：独立的 MySQL 连接，进程内随 main 生命周期存在；复用 user_ctrl 解析登录态
    ns_forum_control::ForumControl forum_ctrl(&user_ctrl);

    // 异步判题默认开启（S12）：提交入队立刻返回，后台 worker 判完回填。
    // 需要排查判题链路时可以 OJ_ASYNC_JUDGE=0 退回同步模式（行为和 S11 之前一致）。
    const char *async_env = getenv("OJ_ASYNC_JUDGE");
    const bool async_off = (async_env != nullptr && std::string(async_env) == "0");
    ctrl.StartRecoveryLoop();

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

    // C-2：审计日志留存。默认保留 90 天，OJ_LOG_RETENTION_DAYS=0 关闭。
    {
        const char *ret_env = getenv("OJ_LOG_RETENTION_DAYS");
        int retain_days = (ret_env != nullptr && ret_env[0] != '\0') ? std::atoi(ret_env) : 90;
        if (retain_days > 0)
        {
            std::thread([&admin_ctrl, retain_days]()
                        {
                int deleted = 0;
                admin_ctrl.CleanupLogs(retain_days, &deleted);
                while (true)
                {
                    std::this_thread::sleep_for(std::chrono::hours(24));
                    admin_ctrl.CleanupLogs(retain_days, &deleted);
                } })
                .detach();
            LOG(INFO) << "审计日志留存策略：保留 " << retain_days << " 天\n";
        }
    }

    // 静态资源（wwwroot 下放 index.html / login.html / register.html）
    svr.set_base_dir("./wwwroot");

    // 获取全部题目

    svr.Get("/all_questions", [&ctrl](const Request &req, Response &res)
            {
        // 筛选与分页全部走查询串，刷新/分享 URL 都能复现同一屏
        std::string keyword = req.has_param("q") ? req.get_param_value("q") : "";
        std::string star = req.has_param("star") ? req.get_param_value("star") : "";
        std::string tag = req.has_param("tag") ? req.get_param_value("tag") : "";
        int page = req.has_param("p") ? atoi(req.get_param_value("p").c_str()) : 1;
        if (page < 1) page = 1;
        std::string html;
        if (!ctrl.AllQuestions(keyword, star, tag, page, &html))
        {
            res.status = 500;
            res.set_content("题库加载失败，请稍后重试。", "text/plain; charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // 获取指定题目
    svr.Get(R"(/question/(\d+))", [&ctrl](const Request &req, Response &res)
            {
        std::string number = req.matches[1];
        std::string html;
        if (!ctrl.OneQuestion(number, &html))
        {
            res.status = 404;
            res.set_content("<h2>404</h2><p>题目不存在或已下线。</p>", "text/html;charset=utf-8");
            return;
        }
        res.set_content(html,"text/html;charset=utf-8"); });

    // 首页"练习推荐"（公开接口）：每次请求重新洗牌，前端定时换一批
    svr.Get("/api/recommend", [&ctrl](const Request &req, Response &res)
            {
                int count = 3;
                if (req.has_param("count"))
                {
                    int n = atoi(req.get_param_value("count").c_str());
                    if (n >= 1 && n <= 6)
                        count = n;
                }
                std::vector<Question> picked;
                if (!ctrl.Recommend(count, &picked))
                {
                    res.status = 503;
                    res.set_content("{\"code\":1,\"msg\":\"暂无可用题目\"}", "application/json;charset=utf-8");
                    return;
                }
                Json::Value data(Json::arrayValue);
                for (size_t i = 0; i < picked.size(); i++)
                {
                    Json::Value item;
                    item["number"] = picked[i].number;
                    item["title"] = picked[i].title;
                    item["star"] = picked[i].star;
                    data.append(item);
                }
                Json::Value root;
                root["code"] = 0;
                root["data"] = data;
                Json::StreamWriterBuilder builder;
                builder["emitUTF8"] = true;
                builder["indentation"] = "";
                res.set_header("Cache-Control", "no-store");
                res.set_content(Json::writeString(builder, root), "application/json;charset=utf-8"); });

    // 提交记录列表（公开，不要求登录）
    svr.Get("/submissions", [&ctrl](const Request &req, Response &res)
            {
                int page = 1;
                std::string p = req.get_param_value("p");
                if (!p.empty())
                    page = std::atoi(p.c_str());
                const std::string verdict = req.get_param_value("verdict");
                const std::string keyword = req.get_param_value("q");

                std::string html;
                if (!ctrl.AllSubmissions(page, verdict, keyword, &html))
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

    // ---------------- 论坛路由（F1 只读） ----------------
    svr.Get("/forum", [&forum_ctrl](const Request &req, Response &res)
            {
                std::string html;
                int code = 500;
                forum_ctrl.Index(&html, &code);
                res.status = code;
                if (html.empty())
                    html = "<h2>论坛暂时不可用</h2><p>请稍后重试。</p>";
                res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get(R"(/forum/b/([A-Za-z0-9-]+))", [&forum_ctrl](const Request &req, Response &res)
            {
                std::string html;
                int code = 500;
                const std::string sort = req.has_param("sort") ? req.get_param_value("sort") : "";
                const int page = req.has_param("p") ? atoi(req.get_param_value("p").c_str()) : 1;
                forum_ctrl.BoardPage(req.matches[1], page, sort,
                                     req.get_header_value("Cookie"), &html, &code);
                res.status = code;
                if (html.empty())
                    html = (code == 404) ? "<h2>404</h2><p>版块不存在。</p>"
                                         : "<h2>论坛暂时不可用</h2><p>请稍后重试。</p>";
                res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get(R"(/forum/q/(\d+))", [&forum_ctrl](const Request &req, Response &res)
            {
                std::string html;
                int code = 500;
                const std::string sort = req.has_param("sort") ? req.get_param_value("sort") : "";
                const std::string kind = req.has_param("kind") ? req.get_param_value("kind") : "";
                const int page = req.has_param("p") ? atoi(req.get_param_value("p").c_str()) : 1;
                forum_ctrl.ProblemPage(req.matches[1], page, sort, kind,
                                       req.get_header_value("Cookie"), &html, &code);
                res.status = code;
                if (html.empty())
                    html = (code == 404) ? "<h2>404</h2><p>这道题不存在或已下线。</p>"
                                         : "<h2>论坛暂时不可用</h2><p>请稍后重试。</p>";
                res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get(R"(/forum/p/(\d+))", [&forum_ctrl](const Request &req, Response &res)
            {
                std::string html;
                int code = 500;
                const int page = req.has_param("p") ? atoi(req.get_param_value("p").c_str()) : 1;
                forum_ctrl.PostPage((uint64_t)strtoull(req.matches[1].str().c_str(), nullptr, 10),
                                    page, req.get_header_value("Cookie"), &html, &code,
                                    req.has_param("reported"));
                res.status = code;
                if (html.empty())
                    html = (code == 404) ? "<h2>404</h2><p>主题不存在或已隐藏。</p>"
                                         : "<h2>论坛暂时不可用</h2><p>请稍后重试。</p>";
                res.set_content(html, "text/html;charset=utf-8"); });

    // ---------------- 论坛写作（F2） ----------------
    // 统一的失败出口：401 跳登录（带回跳），其它把控制层渲染的页面原样返回
    auto forum_fail = [](const Request &req, Response &res, int code, const std::string &html)
    {
        if (code == 401)
        {
            res.status = 302;
            res.set_header("Location", LoginRedirect(req));
            return;
        }
        res.status = code;
        if (!html.empty())
            res.set_content(html, "text/html;charset=utf-8");
        else
            res.set_content("<h2>论坛暂时不可用</h2><p>请稍后重试。</p>",
                            "text/html;charset=utf-8");
    };

    svr.Get("/forum/new", [&forum_ctrl](const Request &req, Response &res)
            {
        std::string html;
        int code = 500;
        const std::string board = req.has_param("board") ? req.get_param_value("board") : "";
        const std::string number = req.has_param("q") ? req.get_param_value("q") : "";
        const std::string kind = req.has_param("kind") ? req.get_param_value("kind") : "";
        forum_ctrl.NewPage(req.get_header_value("Cookie"), board, number, kind, &html, &code);
        if (code == 401)
        {
            res.status = 302;
            res.set_header("Location", LoginRedirect(req));
            return;
        }
        res.status = code;
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get(R"(/forum/p/(\d+)/edit)", [&forum_ctrl](const Request &req, Response &res)
            {
        std::string html;
        int code = 500;
        forum_ctrl.EditPage((uint64_t)strtoull(req.matches[1].str().c_str(), nullptr, 10),
                            req.get_header_value("Cookie"), &html, &code);
        if (code == 401)
        {
            res.status = 302;
            res.set_header("Location", LoginRedirect(req));
            return;
        }
        res.status = code;
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post("/forum/posts", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
             {
        std::string html, redirect;
        int code = 500;
        forum_ctrl.CreatePost(req.get_header_value("Cookie"),
                              req.get_param_value("board"), req.get_param_value("number"),
                              req.get_param_value("kind"), req.get_param_value("title"),
                              req.get_param_value("body"), &html, &redirect, &code);
        if (code == 302)
        {
            res.status = 302;
            res.set_header("Location", redirect);
            return;
        }
        forum_fail(req, res, code, html); });

    svr.Post(R"(/forum/p/(\d+)/edit)", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
             {
        std::string html, redirect;
        int code = 500;
        forum_ctrl.UpdatePost((uint64_t)strtoull(req.matches[1].str().c_str(), nullptr, 10),
                              req.get_header_value("Cookie"), req.get_param_value("title"),
                              req.get_param_value("body"), &html, &redirect, &code);
        if (code == 302)
        {
            res.status = 302;
            res.set_header("Location", redirect);
            return;
        }
        forum_fail(req, res, code, html); });

    svr.Post(R"(/forum/p/(\d+)/delete)", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
             {
        std::string html, redirect;
        int code = 500;
        forum_ctrl.DeletePost((uint64_t)strtoull(req.matches[1].str().c_str(), nullptr, 10),
                              req.get_header_value("Cookie"), &html, &redirect, &code);
        if (code == 302)
        {
            res.status = 302;
            res.set_header("Location", redirect);
            return;
        }
        forum_fail(req, res, code, html); });

    svr.Post(R"(/forum/p/(\d+)/replies)", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
             {
        std::string html, redirect;
        int code = 500;
        forum_ctrl.CreateReply((uint64_t)strtoull(req.matches[1].str().c_str(), nullptr, 10),
                               req.get_header_value("Cookie"), req.get_param_value("body"),
                               &html, &redirect, &code);
        if (code == 302)
        {
            res.status = 302;
            res.set_header("Location", redirect);
            return;
        }
        forum_fail(req, res, code, html); });

    svr.Post(R"(/forum/r/(\d+)/delete)", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
             {
        std::string html, redirect;
        int code = 500;
        forum_ctrl.DeleteReply((uint64_t)strtoull(req.matches[1].str().c_str(), nullptr, 10),
                               req.get_header_value("Cookie"), &html, &redirect, &code);
        if (code == 302)
        {
            res.status = 302;
            res.set_header("Location", redirect);
            return;
        }
        forum_fail(req, res, code, html); });

    svr.Get("/forum/mine", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
            {
        std::string html;
        int code = 500;
        const std::string tab = req.has_param("tab") ? req.get_param_value("tab") : "posts";
        int page = req.has_param("p") ? atoi(req.get_param_value("p").c_str()) : 1;
        forum_ctrl.MinePage(tab, page, req.get_header_value("Cookie"), &html, &code);
        if (code == 401)
        {
            res.status = 302;
            res.set_header("Location", LoginRedirect(req));
            return;
        }
        forum_fail(req, res, code, html); });

    svr.Post(R"(/forum/p/(\d+)/like)", [&forum_ctrl](const Request &req, Response &res)
             {
        std::string out;
        int code = 500;
        forum_ctrl.LikePost(static_cast<uint64_t>(atoll(req.matches[1].str().c_str())),
                            req.get_header_value("Cookie"), &out, &code);
        res.status = code;
        res.set_header("Cache-Control", "no-store");
        res.set_content(out, "application/json;charset=utf-8"); });

    svr.Post(R"(/forum/r/(\d+)/like)", [&forum_ctrl](const Request &req, Response &res)
             {
        std::string out;
        int code = 500;
        forum_ctrl.LikeReply(static_cast<uint64_t>(atoll(req.matches[1].str().c_str())),
                             req.get_header_value("Cookie"), &out, &code);
        res.status = code;
        res.set_header("Cache-Control", "no-store");
        res.set_content(out, "application/json;charset=utf-8"); });

    svr.Post(R"(/forum/p/(\d+)/accept)", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
             {
        std::string html, redirect;
        int code = 500;
        forum_ctrl.Accept(static_cast<uint64_t>(atoll(req.matches[1].str().c_str())),
                          req.get_param_value("reply_id"), req.get_header_value("Cookie"),
                          &html, &redirect, &code);
        if (code == 302)
        {
            res.status = 302;
            res.set_header("Location", redirect);
            return;
        }
        forum_fail(req, res, code, html); });

    // 搜索
    svr.Get("/forum/search", [&forum_ctrl](const Request &req, Response &res)
            {
        std::string html;
        int code = 500;
        const std::string q = req.has_param("q") ? req.get_param_value("q") : "";
        const int page = req.has_param("p") ? atoi(req.get_param_value("p").c_str()) : 1;
        forum_ctrl.SearchPage(q, page, &html, &code);
        res.status = code;
        if (html.empty())
            html = (code == 400) ? "<h2>400</h2><p>关键词太长，请缩短后再试。</p>"
                                 : "<h2>论坛暂时不可用</h2><p>请稍后重试。</p>";
        res.set_content(html, "text/html;charset=utf-8"); });

    // 举报（帖子/回复）
    svr.Post(R"(/forum/p/(\d+)/report)", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
             {
        std::string html, redirect;
        int code = 500;
        forum_ctrl.Report(1, static_cast<uint64_t>(atoll(req.matches[1].str().c_str())),
                          req.get_header_value("Cookie"), req.get_param_value("reason"),
                          &html, &redirect, &code);
        if (code == 302)
        {
            res.status = 302;
            res.set_header("Location", redirect);
            return;
        }
        forum_fail(req, res, code, html); });

    svr.Post(R"(/forum/r/(\d+)/report)", [&forum_ctrl, &forum_fail](const Request &req, Response &res)
             {
        std::string html, redirect;
        int code = 500;
        forum_ctrl.Report(2, static_cast<uint64_t>(atoll(req.matches[1].str().c_str())),
                          req.get_header_value("Cookie"), req.get_param_value("reason"),
                          &html, &redirect, &code);
        if (code == 302)
        {
            res.status = 302;
            res.set_header("Location", redirect);
            return;
        }
        forum_fail(req, res, code, html); });

    svr.Post("/forum/preview", [&forum_ctrl](const Request &req, Response &res)
             {
        std::string out;
        int code = 500;
        forum_ctrl.Preview(req.get_header_value("Cookie"), req.body, &out, &code);
        res.status = code;
        res.set_header("Cache-Control", "no-store");
        res.set_content(out, "application/json;charset=utf-8"); });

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

    // K4：题面 Markdown 预览（管理端编辑页用，和题目页走同一个渲染器）
    svr.Post("/admin/markdown-preview", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        Json::Value in;
        Json::Reader reader;
        if (!reader.parse(req.body, in) || !in.isObject() || !in["text"].isString())
        {
            res.status = 400;
            res.set_content("{\"status\":400,\"reason\":\"请求格式不正确\"}",
                            "application/json;charset=utf-8");
            return;
        }
        std::string text = in["text"].asString();
        if (text.size() > 60000)
            text.resize(60000);
        Json::Value out;
        out["status"] = 0;
        out["html"] = ns_markdown::Renderer::ToHtml(text);
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        res.set_content(Json::writeString(builder, out), "application/json;charset=utf-8");
        res.set_header("Cache-Control", "no-store"); });

    svr.Get("/admin", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        std::string hint = "欢迎，" + admin.username + "。";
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
        if (!admin_ctrl.ProblemList(req.get_param_value("cleaned"), &html))
        {
            res.status = 500;
            res.set_content("页面渲染失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // N2：把磁盘上存在、题库表里没有的题目目录归档到 questions/_deleted/orphan-<时间戳>/
    svr.Post("/admin/problems/clean-orphans", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string msg;
        admin_ctrl.CleanOrphans(admin, req.remote_addr, &msg);
        // 结果放在 query 里带回列表页：即使这里失败也只是提示不准，不影响归档本身
        std::string location = "/admin/problems?cleaned=" + ns_admin_control::AdminControl::EncodeQuery(msg);
        res.set_redirect(location.c_str()); });

    // 重新加载题库缓存（手工改库/清理测试数据后不想重启服务时用）
    svr.Post("/admin/reload", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        bool ok = admin_ctrl.Reload();
        res.status = ok ? 200 : 500;
        res.set_content(ok ? "{\"ok\":true}" : "{\"ok\":false}", "application/json;charset=utf-8"); });

    // P7：ACM 用例管理（列表）
    svr.Get(R"(/admin/problems/(\d+)/cases)", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        if (!admin_ctrl.CasesPage(req.matches[1], "", &html))
        {
            res.status = 500;
            res.set_content("页面渲染失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // P7：新增一组用例
    svr.Post(R"(/admin/problems/(\d+)/cases/add)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        std::string err;
        if (!admin_ctrl.AddCase(number, req.get_param_value("input"), req.get_param_value("output"), &err))
        {
            std::string html;
            admin_ctrl.CasesPage(number, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "case_add", number, "新增一组用例", req.remote_addr);
        res.set_redirect("/admin/problems/" + number + "/cases"); });

    // P7：修改某一组用例
    svr.Post(R"(/admin/problems/(\d+)/cases/(\d+)/update)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        int idx = std::atoi(req.matches[2].str().c_str());
        std::string err;
        if (!admin_ctrl.UpdateCase(number, idx, req.get_param_value("input"), req.get_param_value("output"), &err))
        {
            std::string html;
            admin_ctrl.CasesPage(number, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "case_update", number + "#" + std::to_string(idx), "修改用例", req.remote_addr);
        res.set_redirect("/admin/problems/" + number + "/cases"); });

    // P7：删除某一组用例（后面的往前补位，保持 1..N 连续）
    svr.Post(R"(/admin/problems/(\d+)/cases/(\d+)/delete)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        int idx = std::atoi(req.matches[2].str().c_str());
        std::string err;
        if (!admin_ctrl.DeleteCase(number, idx, &err))
        {
            std::string html;
            admin_ctrl.CasesPage(number, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "case_delete", number + "#" + std::to_string(idx), "删除用例", req.remote_addr);
        res.set_redirect("/admin/problems/" + number + "/cases"); });

    // 只读：判题机当前状态（不触发探测），用于确认自动恢复线程是否把它捞回来了
    svr.Get("/admin/machines", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        res.set_content(ctrl.JudgeMachineSnapshot(), "application/json;charset=utf-8"); });

    // 判题机状态与手动恢复：恢复线程每 5 秒自动探测，这里给运维一个"立刻探一轮"的入口
    svr.Post("/admin/recovery", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        int n = ctrl.RecoverJudgeMachines();
        admin_ctrl.Audit(admin, "recovery", "judge_machines", "手动触发判题机恢复，恢复 " + std::to_string(n) + " 台", req.remote_addr);
        Json::Value out;
        out["ok"] = true;
        out["recovered"] = n;
        Json::Value machines;
        Json::Reader reader;
        reader.parse(ctrl.JudgeMachineSnapshot(), machines);
        out["machines"] = machines;
        Json::StreamWriterBuilder wb;
        wb["emitUTF8"] = true;
        wb["indentation"] = "";
        res.set_content(Json::writeString(wb, out), "application/json;charset=utf-8"); });

    // P9：用户管理
    svr.Get("/admin/users", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        int status_filter = -1;
        std::string st = req.get_param_value("status");
        if (st == "0")
            status_filter = 0;
        else if (st == "1")
            status_filter = 1;
        int page = atoi(req.get_param_value("p").c_str());
        if (page < 1)
            page = 1;
        if (!admin_ctrl.UsersPage(req.get_param_value("q"), status_filter, page, "", &html))
        {
            res.status = 500;
            res.set_content("页面渲染失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post(R"(/admin/users/(\d+)/role)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        uint64_t uid = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        int role = req.get_param_value("role") == "1" ? 1 : 0;
        std::string err;
        if (!admin_ctrl.ChangeUserRole(uid, role, admin, &err))
        {
            std::string html;
            admin_ctrl.UsersPage("", -1, 1, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "user_role", std::to_string(uid), role == 1 ? "设为管理员" : "降为普通用户", req.remote_addr);
        res.set_redirect("/admin/users"); });

    svr.Post(R"(/admin/users/(\d+)/status)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        uint64_t uid = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        int status = req.get_param_value("status") == "1" ? 1 : 0;
        std::string err;
        if (!admin_ctrl.ChangeUserStatus(uid, status, admin, &err))
        {
            std::string html;
            admin_ctrl.UsersPage("", -1, 1, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "user_status", std::to_string(uid), status == 1 ? "封禁账号" : "解封账号", req.remote_addr);
        res.set_redirect("/admin/users"); });

    // 管理员强制下线：递增 token_version，旧 JWT 全部失效（账号状态不变，可立即重新登录）
    svr.Post(R"(/admin/users/(\d+)/kick)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        uint64_t uid = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        std::string err;
        if (!admin_ctrl.KickUser(uid, admin, &err))
        {
            std::string html;
            admin_ctrl.UsersPage("", -1, 1, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "user_kick", std::to_string(uid), "强制下线", req.remote_addr);
        res.set_redirect("/admin/users"); });

    // P7：审计日志页面
    // N4：运行指标。HTML 给页面看，JSON 给脚本/监控看（都是只读，不走审计）
    svr.Get("/admin/metrics", [&](const Request &req, Response &res)
    {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        if (!admin_ctrl.MetricsPage(&html))
        {
            res.status = 500;
            res.set_content("指标页渲染失败，请查看服务日志。", "text/plain; charset=utf-8");
            return;
        }
        res.set_content(html, "text/html; charset=utf-8");
    });

    svr.Get("/admin/metrics.json", [&](const Request &req, Response &res)
    {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        res.set_content(ctrl.MetricsJson(), "application/json; charset=utf-8");
        res.set_header("Cache-Control", "no-store");
    });

    svr.Get("/admin/mail", [&](const Request &req, Response &res)
    {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        if (!admin_ctrl.MailPage(admin, &html))
        {
            res.status = 500;
            res.set_content("邮件自检页渲染失败，请查看服务日志。", "text/plain; charset=utf-8");
            return;
        }
        res.set_content(html, "text/html; charset=utf-8");
        res.set_header("Cache-Control", "no-store");
    });

    svr.Post("/admin/mail/test", [&](const Request &req, Response &res)
    {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const std::string to = req.get_param_value("to");
        std::string msg, err;
        if (!admin_ctrl.SendTestMail(to, admin, req.remote_addr, &msg, &err))
        {
            std::string html;
            admin_ctrl.MailPage(admin, &html, "", err);
            res.status = 502;
            res.set_content(html, "text/html; charset=utf-8");
            return;
        }
        std::string html;
        admin_ctrl.MailPage(admin, &html, msg, "");
        res.set_content(html, "text/html; charset=utf-8");
    });

    svr.Get("/admin/logs", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        ns_admin_log_model::LogQuery q;
        q.action = req.get_param_value("action");
        q.admin_name = req.get_param_value("admin");
        q.target = req.get_param_value("target");
        q.from_date = req.get_param_value("from");
        q.to_date = req.get_param_value("to");
        q.page = atoi(req.get_param_value("p").c_str());
        if (q.page < 1)
            q.page = 1;
        std::string html;
        if (!admin_ctrl.LogList(q, &html))
        {
            res.status = 500;
            res.set_content("操作日志加载失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // P6：下线题目（归档目录 + status=1）
    svr.Post(R"(/admin/problems/(\d+)/offline)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        std::string err;
        if (!admin_ctrl.OfflineProblem(number, &err))
        {
            res.status = 400;
            res.set_content("下线失败：" + err, "text/plain;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "offline", number, "归档并下线", req.remote_addr);
        res.set_redirect("/admin/problems"); });

    // P6：恢复题目（归档目录搬回 + status=0）
    svr.Post(R"(/admin/problems/(\d+)/restore)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        std::string err;
        if (!admin_ctrl.RestoreProblem(number, &err))
        {
            res.status = 400;
            res.set_content("恢复失败：" + err, "text/plain;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "restore", number, "从归档恢复上线", req.remote_addr);
        res.set_redirect("/admin/problems"); });

    // P5：编辑题目（表单）
    svr.Get(R"(/admin/problems/(\d+)/edit)", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        std::string html;
        if (!admin_ctrl.EditProblemForm(number, std::map<std::string, std::string>(), "", &html))
        {
            res.status = 404;
            res.set_content("<h2>404</h2><p>题目不存在或已下线。</p>", "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // P5：保存编辑
    svr.Post(R"(/admin/problems/(\d+)/update)", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        std::map<std::string, std::string> form;
        const char *keys[] = {"title", "star", "mode", "cpu_limit", "mem_limit",
                              "desc", "header", "tail", "cases", "tags"};
        for (const char *k : keys)
            form[k] = req.get_param_value(k);
        std::string err;
        if (admin_ctrl.UpdateProblem(number, form, &err))
        {
            admin_ctrl.Audit(admin, "update", number, "标题：" + form["title"], req.remote_addr);
            res.set_redirect("/admin/problems");
            return;
        }
        std::string html;
        res.status = 400;
        if (!admin_ctrl.EditProblemForm(number, form, err, &html))
            res.set_content("保存失败：" + err, "text/plain;charset=utf-8");
        else
            res.set_content(html, "text/html;charset=utf-8"); });

    // P4：新增题目（表单 + 提交）
    svr.Get("/admin/problems/new", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        std::map<std::string, std::string> vals;
        if (!admin_ctrl.NewProblemForm(vals, "", &html))
        {
            res.status = 500;
            res.set_content("页面渲染失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post("/admin/problems/create", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;

        std::map<std::string, std::string> form;
        const char *keys[] = {"title", "star", "mode", "cpu_limit", "mem_limit",
                              "desc", "header", "tail", "cases", "tags"};
        for (const char *k : keys)
            form[k] = req.get_param_value(k);

        std::string err, number;
        if (!admin_ctrl.CreateProblem(form, &err, &number))
        {
            // 校验/编译失败：把原内容回填，避免管理员重敲一遍
            std::string html;
            if (!admin_ctrl.NewProblemForm(form, err, &html))
            {
                res.status = 500;
                res.set_content("页面渲染失败", "text/plain;charset=utf-8");
                return;
            }
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "create", number, "标题：" + form["title"], req.remote_addr);
        res.set_redirect("/admin/problems"); });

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
                 // 封禁必须立刻生效：JWT 两小时内都有效，只验签名等于封不住。
                 // 每次提交多查一次库（主键查询，代价远小于一次判题）。
                 ns_user_model::User u;
                 if (!user_ctrl.GetUserById(user_id, &u) || u.status != 0)
                 {
                     res.status = 403;
                     res.set_content(R"({"code":4003,"msg":"账号已被封禁，请联系管理员","data":null})",
                                     "application/json;charset=utf-8");
                     return;
                 }
                 // 未验证邮箱的账号不能提交（存量无邮箱账号与管理员豁免，见 CanSubmit）
                 if (!UserControl::CanSubmit(u))
                 {
                     res.status = 403;
                     res.set_content(R"({"code":4004,"msg":"请先完成邮箱验证后再提交代码","data":null})",
                                     "application/json;charset=utf-8");
                     return;
                 }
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

    // ---------------- 管理端论坛（F4） ----------------
    svr.Get("/admin/forum", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        int status_filter = -1;
        const std::string st = req.get_param_value("status");
        if (st == "0")
            status_filter = 0;
        else if (st == "1")
            status_filter = 1;
        int page = atoi(req.get_param_value("p").c_str());
        std::string html;
        if (!admin_ctrl.AdminForumPosts(req.get_param_value("q"), status_filter, page, "", &html))
        {
            res.status = 500;
            res.set_content("页面渲染失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get("/admin/forum/reports", [&](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        int status_filter = 0;
        const std::string st = req.get_param_value("status");
        if (st == "1")
            status_filter = 1;
        else if (st == "2")
            status_filter = 2;
        else if (st == "-1")
            status_filter = -1;
        int page = atoi(req.get_param_value("p").c_str());
        std::string html;
        if (!admin_ctrl.AdminForumReports(status_filter, page, "", &html))
        {
            res.status = 500;
            res.set_content("页面渲染失败", "text/plain;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post(R"(/admin/forum/p/(\d+)/(hide|restore|pin|unpin|feature|unfeature))",
             [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        const std::string action = req.matches[2].str();
        std::string err;
        if (!admin_ctrl.ModeratePost(id, action, admin, req.remote_addr, &err))
        {
            std::string html;
            admin_ctrl.AdminForumPosts("", -1, 1, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        res.set_redirect("/admin/forum"); });

    svr.Post(R"(/admin/forum/r/(\d+)/(hide|restore))", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        const bool hide = req.matches[2].str() == "hide";
        std::string err;
        if (!admin_ctrl.ModerateReply(id, hide, admin, req.remote_addr, &err))
        {
            std::string html;
            admin_ctrl.AdminForumReports(0, 1, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        res.set_redirect("/admin/forum/reports"); });

    svr.Post(R"(/admin/forum/reports/(\d+)/(resolve|dismiss))", [&](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        const std::string action = req.matches[2].str();
        std::string err;
        if (!admin_ctrl.HandleReport(id, action, req.get_param_value("note"), admin,
                                     req.remote_addr, &err))
        {
            std::string html;
            admin_ctrl.AdminForumReports(0, 1, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        res.set_redirect("/admin/forum/reports"); });

    svr.listen("0.0.0.0", 8080);
    return 0;
}