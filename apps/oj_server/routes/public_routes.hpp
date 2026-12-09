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
#include "user_home_control.hpp"
#include "route_common.hpp"

namespace ns_routes
{
void RegisterPublicRoutes(httplib::Server &svr, ns_control::Control &ctrl,
                          ns_admin_control::AdminControl &admin_ctrl,
                          ns_user_home_control::UserHomeControl &user_home_ctrl)
{
    using namespace httplib;
    using namespace ns_control;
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
    svr.Get(R"(/submission/(\d+))", [&ctrl, &admin_ctrl](const Request &req, Response &res)
            {
                // M3-1：管理员在详情页多一个"重判"入口；匿名/普通用户不查库直接跳过。
                bool is_admin = false;
                if (!req.get_header_value("Cookie").empty())
                {
                    ns_user_model::User admin;
                    is_admin = (admin_ctrl.CheckAdmin(req.get_header_value("Cookie"), &admin) == 0);
                }
                std::string html;
                if (!ctrl.OneSubmission(req.matches[1], is_admin, &html))
                {
                    res.status = 404;
                    res.set_content("<h2>404</h2><p>这条提交记录不存在。</p>",
                                    "text/html;charset=utf-8");
                    return;
                }
                res.set_content(html, "text/html;charset=utf-8"); });

    // M4-1：公开用户主页。用户不存在/被封禁统一 404，不暴露封禁状态。
    svr.Get(R"(/user/([A-Za-z0-9_]{1,32}))", [&user_home_ctrl](const Request &req, Response &res)
            {
                std::string html;
                if (!user_home_ctrl.OneUserHome(req.matches[1], &html))
                {
                    res.status = 404;
                    res.set_content("<h2>404</h2><p>用户不存在。</p>",
                                    "text/html;charset=utf-8");
                    return;
                }
                res.set_header("Cache-Control", "no-store");
                res.set_content(html, "text/html;charset=utf-8"); });
}
} // namespace ns_routes
