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
#include "../view/common_view.hpp"

namespace ns_routes
{
void RegisterForumRoutes(httplib::Server &svr, ns_forum_control::ForumControl &forum_ctrl)
{
    using namespace httplib;
    using ns_routes::LoginRedirect;
    // ---------------- 论坛路由（F1 只读） ----------------
    svr.Get("/forum", [&forum_ctrl](const Request &req, Response &res)
            {
                std::string html;
                int code = 500;
                forum_ctrl.Index(&html, &code);
                res.status = code;
                if (html.empty())
                    html = ns_view::ErrorPageHtml(500, "论坛暂时不可用", "请稍后重试。", "/forum", "返回论坛");
                res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get(R"(/forum/b/([A-Za-z0-9-]+))", [&forum_ctrl](const Request &req, Response &res)
            {
                std::string html;
                int code = 500;
                const std::string sort = req.has_param("sort") ? req.get_param_value("sort") : "";
                const int page = ns_routes::PageParam(req);
                forum_ctrl.BoardPage(req.matches[1], page, sort,
                                     req.get_header_value("Cookie"), &html, &code);
                res.status = code;
                if (html.empty())
                    html = (code == 404)
                               ? ns_view::ErrorPageHtml(404, "版块不存在", "没有找到这个版块。", "/forum", "返回论坛")
                               : ns_view::ErrorPageHtml(500, "论坛暂时不可用", "请稍后重试。", "/forum", "返回论坛");
                res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get(R"(/forum/q/(\d+))", [&forum_ctrl](const Request &req, Response &res)
            {
                std::string html;
                int code = 500;
                const std::string sort = req.has_param("sort") ? req.get_param_value("sort") : "";
                const std::string kind = req.has_param("kind") ? req.get_param_value("kind") : "";
                const int page = ns_routes::PageParam(req);
                forum_ctrl.ProblemPage(req.matches[1], page, sort, kind,
                                       req.get_header_value("Cookie"), &html, &code);
                res.status = code;
                if (html.empty())
                    html = (code == 404)
                               ? ns_view::ErrorPageHtml(404, "题目不存在", "这道题不存在或已下线。", "/forum", "返回论坛")
                               : ns_view::ErrorPageHtml(500, "论坛暂时不可用", "请稍后重试。", "/forum", "返回论坛");
                res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get(R"(/forum/p/(\d+))", [&forum_ctrl](const Request &req, Response &res)
            {
                std::string html;
                int code = 500;
                const int page = ns_routes::PageParam(req);
                forum_ctrl.PostPage((uint64_t)strtoull(req.matches[1].str().c_str(), nullptr, 10),
                                    page, req.get_header_value("Cookie"), &html, &code,
                                    req.has_param("reported"));
                res.status = code;
                if (html.empty())
                    html = (code == 404)
                               ? ns_view::ErrorPageHtml(404, "主题不存在", "这篇主题不存在，或者已被隐藏。", "/forum", "返回论坛")
                               : ns_view::ErrorPageHtml(500, "论坛暂时不可用", "请稍后重试。", "/forum", "返回论坛");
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
            res.set_content(ns_view::ErrorPageHtml(500, "论坛暂时不可用", "请稍后重试。", "/forum", "返回论坛"),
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

    svr.Post("/forum/posts", [&forum_ctrl, forum_fail](const Request &req, Response &res)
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

    svr.Post(R"(/forum/p/(\d+)/edit)", [&forum_ctrl, forum_fail](const Request &req, Response &res)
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

    svr.Post(R"(/forum/p/(\d+)/delete)", [&forum_ctrl, forum_fail](const Request &req, Response &res)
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

    svr.Post(R"(/forum/p/(\d+)/replies)", [&forum_ctrl, forum_fail](const Request &req, Response &res)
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

    svr.Post(R"(/forum/r/(\d+)/delete)", [&forum_ctrl, forum_fail](const Request &req, Response &res)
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

    svr.Get("/forum/mine", [&forum_ctrl, forum_fail](const Request &req, Response &res)
            {
        std::string html;
        int code = 500;
        const std::string tab = req.has_param("tab") ? req.get_param_value("tab") : "posts";
        int page = ns_routes::PageParam(req);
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

    svr.Post(R"(/forum/p/(\d+)/accept)", [&forum_ctrl, forum_fail](const Request &req, Response &res)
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
        const int page = ns_routes::PageParam(req);
        forum_ctrl.SearchPage(q, page, &html, &code);
        res.status = code;
        if (html.empty())
            html = (code == 400)
                       ? ns_view::ErrorPageHtml(400, "搜索条件无效", "关键词太长，请缩短后再试。", "/forum", "返回论坛")
                       : ns_view::ErrorPageHtml(500, "论坛暂时不可用", "请稍后重试。", "/forum", "返回论坛");
        res.set_content(html, "text/html;charset=utf-8"); });

    // 举报（帖子/回复）
    svr.Post(R"(/forum/p/(\d+)/report)", [&forum_ctrl, forum_fail](const Request &req, Response &res)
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

    svr.Post(R"(/forum/r/(\d+)/report)", [&forum_ctrl, forum_fail](const Request &req, Response &res)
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
}
} // namespace ns_routes
