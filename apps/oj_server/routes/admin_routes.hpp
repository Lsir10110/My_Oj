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
#include "problem_set_control.hpp"
#include "route_common.hpp"
#include "../view/common_view.hpp"

namespace ns_routes
{
void RegisterAdminRoutes(httplib::Server &svr, ns_admin_control::AdminControl &admin_ctrl,
                         ns_control::Control &ctrl, ns_problem_set_control::ProblemSetControl &ps_ctrl)
{
    using namespace httplib;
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
    svr.Post("/admin/markdown-preview", [&, require_admin](const Request &req, Response &res)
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

    svr.Get("/admin", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        std::string hint = "欢迎，" + admin.username + "。";
        if (!admin_ctrl.AdminPage("管理后台", hint, &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "页面渲染失败", "页面暂时无法显示，请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get("/admin/problems", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        if (!admin_ctrl.ProblemList(req.get_param_value("cleaned"), &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "页面渲染失败", "页面暂时无法显示，请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // N2：把磁盘上存在、题库表里没有的题目目录归档到 questions/_deleted/orphan-<时间戳>/
    svr.Post("/admin/problems/clean-orphans", [&, require_admin](const Request &req, Response &res)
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
    svr.Post("/admin/reload", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        bool ok = admin_ctrl.Reload();
        res.status = ok ? 200 : 500;
        res.set_content(ok ? "{\"ok\":true}" : "{\"ok\":false}", "application/json;charset=utf-8"); });

    // P7：ACM 用例管理（列表）
    svr.Get(R"(/admin/problems/(\d+)/cases)", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        if (!admin_ctrl.CasesPage(req.matches[1], "", &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "页面渲染失败", "页面暂时无法显示，请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // P7：新增一组用例
    svr.Post(R"(/admin/problems/(\d+)/cases/add)", [&, require_admin](const Request &req, Response &res)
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
    svr.Post(R"(/admin/problems/(\d+)/cases/(\d+)/update)", [&, require_admin](const Request &req, Response &res)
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
    svr.Post(R"(/admin/problems/(\d+)/cases/(\d+)/delete)", [&, require_admin](const Request &req, Response &res)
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

    // ---------- M3-1：重判 ----------
    // 单条提交重判：把已判完的记录放回 pending，由异步 worker 重判；原结论写审计。
    svr.Post(R"(/admin/rejudge/submission/(\d+))", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string detail, err;
        int n = admin_ctrl.Rejudge(admin, "submission", req.matches[1].str(), req.remote_addr, &detail, &err);
        Json::Value out;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        if (n > 0)
        {
            out["status"] = 0;
            out["count"] = n;
            out["detail"] = detail;
            res.status = 200;
        }
        else
        {
            res.status = (n < 0) ? 500 : 400;
            out["status"] = res.status;
            out["reason"] = err.empty() ? "重判失败" : err;
        }
        res.set_content(Json::writeString(builder, out), "application/json;charset=utf-8");
        res.set_header("Cache-Control", "no-store"); });

    // 按题批量重判：只处理已判完的提交，单次最多 500 条；队列积压时拒绝。
    svr.Post(R"(/admin/rejudge/problem/(\d+))", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string detail, err;
        int n = admin_ctrl.Rejudge(admin, "problem", req.matches[1].str(), req.remote_addr, &detail, &err);
        Json::Value out;
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        if (n > 0)
        {
            out["status"] = 0;
            out["count"] = n;
            out["detail"] = detail;
            res.status = 200;
        }
        else
        {
            res.status = (n < 0) ? 500 : 400;
            out["status"] = res.status;
            out["reason"] = err.empty() ? "没有可重判的提交" : err;
        }
        res.set_content(Json::writeString(builder, out), "application/json;charset=utf-8");
        res.set_header("Cache-Control", "no-store"); });

    // 只读：判题机当前状态（不触发探测），用于确认自动恢复线程是否把它捞回来了
    svr.Get("/admin/machines", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        res.set_content(ctrl.JudgeMachineSnapshot(), "application/json;charset=utf-8"); });

    // 判题机状态与手动恢复：恢复线程每 5 秒自动探测，这里给运维一个"立刻探一轮"的入口
    svr.Post("/admin/recovery", [&, require_admin](const Request &req, Response &res)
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
    svr.Get("/admin/users", [&, require_admin](const Request &req, Response &res)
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
        int page = ns_routes::PageParam(req);
        if (page < 1)
            page = 1;
        if (!admin_ctrl.UsersPage(req.get_param_value("q"), status_filter, page, "", &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "页面渲染失败", "页面暂时无法显示，请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post(R"(/admin/users/(\d+)/role)", [&, require_admin](const Request &req, Response &res)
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

    svr.Post(R"(/admin/users/(\d+)/status)", [&, require_admin](const Request &req, Response &res)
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
    svr.Post(R"(/admin/users/(\d+)/kick)", [&, require_admin](const Request &req, Response &res)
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
    svr.Get("/admin/metrics", [&, require_admin](const Request &req, Response &res)
    {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        if (!admin_ctrl.MetricsPage(&html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "指标页渲染失败", "请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html; charset=utf-8");
    });

    svr.Get("/admin/metrics.json", [&, require_admin](const Request &req, Response &res)
    {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        res.set_content(admin_ctrl.MetricsJson(), "application/json; charset=utf-8");
        res.set_header("Cache-Control", "no-store");
    });

    svr.Get("/admin/mail", [&, require_admin](const Request &req, Response &res)
    {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        if (!admin_ctrl.MailPage(admin, &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "邮件自检页渲染失败", "请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html; charset=utf-8");
        res.set_header("Cache-Control", "no-store");
    });

    svr.Post("/admin/mail/test", [&, require_admin](const Request &req, Response &res)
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

    svr.Get("/admin/logs", [&, require_admin](const Request &req, Response &res)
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
        q.page = ns_routes::PageParam(req);
        if (q.page < 1)
            q.page = 1;
        std::string html;
        if (!admin_ctrl.LogList(q, &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "操作日志加载失败", "请稍后重试。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // M2-2：审计日志 CSV 导出（沿用页面过滤条件；上限 10000 行）
    svr.Get("/admin/logs/export", [&, require_admin](const Request &req, Response &res)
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
        std::string csv;
        int count = 0;
        if (!admin_ctrl.LogExportCsv(q, admin, req.remote_addr, &csv, &count))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "导出失败", "操作日志导出失败，请稍后重试。",
                                                   "/admin/logs", "返回操作日志"),
                            "text/html;charset=utf-8");
            return;
        }
        res.set_header("Content-Disposition", "attachment; filename=\"audit-logs.csv\"");
        res.set_header("Cache-Control", "no-store");
        res.set_content(csv, "text/csv; charset=utf-8"); });

    // P6：下线题目（归档目录 + status=1）
    svr.Post(R"(/admin/problems/(\d+)/offline)", [&, require_admin](const Request &req, Response &res)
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
    svr.Post(R"(/admin/problems/(\d+)/restore)", [&, require_admin](const Request &req, Response &res)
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
    svr.Get(R"(/admin/problems/(\d+)/edit)", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        std::string html;
        if (!admin_ctrl.EditProblemForm(number, std::map<std::string, std::string>(), "", &html))
        {
            res.status = 404;
            res.set_content(ns_view::ErrorPageHtml(404, "题目不存在", "这道题不存在，可能已下线或被移除。",
                                                   "/admin/problems", "返回题目管理"),
                            "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    // P5：保存编辑
    svr.Post(R"(/admin/problems/(\d+)/update)", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string number = req.matches[1];
        std::map<std::string, std::string> form;
        const char *keys[] = {"title", "star", "mode", "cpu_limit", "mem_limit",
                              "desc", "header", "tail", "header_py", "tail_py", "cases", "tags"};
        for (const char *k : keys)
            if (req.has_param(k))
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
    svr.Get("/admin/problems/new", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        std::map<std::string, std::string> vals;
        if (!admin_ctrl.NewProblemForm(vals, "", &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "页面渲染失败", "页面暂时无法显示，请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post("/admin/problems/create", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;

        std::map<std::string, std::string> form;
        const char *keys[] = {"title", "star", "mode", "cpu_limit", "mem_limit",
                              "desc", "header", "tail", "header_py", "tail_py", "cases", "tags"};
        for (const char *k : keys)
            if (req.has_param(k))
                form[k] = req.get_param_value(k);

        std::string err, number;
        if (!admin_ctrl.CreateProblem(form, &err, &number))
        {
            // 校验/编译失败：把原内容回填，避免管理员重敲一遍
            std::string html;
            if (!admin_ctrl.NewProblemForm(form, err, &html))
            {
                res.status = 500;
                res.set_content(ns_view::ErrorPageHtml(500, "页面渲染失败", "页面暂时无法显示，请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
                return;
            }
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "create", number, "标题：" + form["title"], req.remote_addr);
        res.set_redirect("/admin/problems"); });
    // ---------------- 管理端论坛（F4） ----------------
    svr.Get("/admin/forum", [&, require_admin](const Request &req, Response &res)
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
        int page = ns_routes::PageParam(req);
        std::string html;
        if (!admin_ctrl.AdminForumPosts(req.get_param_value("q"), status_filter, page, "", &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "页面渲染失败", "页面暂时无法显示，请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get("/admin/forum/reports", [&, require_admin](const Request &req, Response &res)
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
        int page = ns_routes::PageParam(req);
        std::string html;
        if (!admin_ctrl.AdminForumReports(status_filter, page, "", &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "页面渲染失败", "页面暂时无法显示，请稍后重试或查看服务日志。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post(R"(/admin/forum/p/(\d+)/(hide|restore|pin|unpin|feature|unfeature))",
             [&, require_admin](const Request &req, Response &res)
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

    svr.Post(R"(/admin/forum/r/(\d+)/(hide|restore))", [&, require_admin](const Request &req, Response &res)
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

    svr.Post(R"(/admin/forum/reports/(\d+)/(resolve|dismiss))", [&, require_admin](const Request &req, Response &res)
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

    // ---------------- 题单管理（M4-2） ----------------
    // GET /admin/problem_sets：列表 + 搜索 + 分页
    svr.Get("/admin/problem_sets", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string keyword = req.has_param("q") ? req.get_param_value("q") : "";
        int page = ns_routes::PageParam(req);
        std::string html;
        if (!ps_ctrl.AdminList(keyword, page, &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "题单列表加载失败", "请稍后重试。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Get("/admin/problem_sets/new", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        std::string html;
        if (!ps_ctrl.AdminForm(0, "", &html))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "表单加载失败", "请稍后重试。", "/admin", "返回管理后台"), "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post("/admin/problem_sets/create", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const std::string title = req.get_param_value("title");
        const std::string desc = req.get_param_value("description");
        const int is_public = req.get_param_value("is_public") == "0" ? 0 : 1;
        std::string err;
        uint64_t new_id = 0;
        ns_problem_set_model::ProblemSet dummy;
        if (!ps_ctrl.Create(title, desc, is_public, admin.id, &err, &new_id))
        {
            std::string html;
            dummy.title = title;
            dummy.description = desc;
            dummy.is_public = is_public;
            ps_ctrl.AdminForm(0, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "problem_set_create", std::to_string(new_id),
                         "标题：" + title + "，可见性：" + (is_public ? "公开" : "私有"), req.remote_addr);
        res.set_redirect("/admin/problem_sets"); });

    svr.Get(R"(/admin/problem_sets/(\d+)/edit)", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        std::string html;
        if (!ps_ctrl.AdminForm(id, "", &html))
        {
            res.status = 404;
            res.set_content(ns_view::ErrorPageHtml(404, "题单不存在", "这个题单不存在，可能已被删除。",
                                                   "/admin/problem_sets", "返回题单管理"),
                            "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post(R"(/admin/problem_sets/(\d+)/update)", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        const std::string title = req.get_param_value("title");
        const std::string desc = req.get_param_value("description");
        const int is_public = req.get_param_value("is_public") == "0" ? 0 : 1;
        std::string err;
        if (!ps_ctrl.Update(id, title, desc, is_public, &err))
        {
            std::string html;
            ps_ctrl.AdminForm(id, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "problem_set_update", std::to_string(id),
                         "标题：" + title + "，可见性：" + (is_public ? "公开" : "私有"), req.remote_addr);
        res.set_redirect("/admin/problem_sets/" + std::to_string(id) + "/items"); });

    svr.Post(R"(/admin/problem_sets/(\d+)/delete)", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        if (!ps_ctrl.Delete(id))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "删除失败", "题单删除失败，请稍后重试。",
                                                   "/admin/problem_sets", "返回题单管理"),
                            "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "problem_set_delete", std::to_string(id), "删除题单及其条目", req.remote_addr);
        res.set_redirect("/admin/problem_sets"); });

    svr.Get(R"(/admin/problem_sets/(\d+)/items)", [&, require_admin](const Request &req, Response &res)
            {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        std::string html;
        if (!ps_ctrl.Items(id, "", &html))
        {
            res.status = 404;
            res.set_content(ns_view::ErrorPageHtml(404, "题单不存在", "这个题单不存在，可能已被删除。",
                                                   "/admin/problem_sets", "返回题单管理"),
                            "text/html;charset=utf-8");
            return;
        }
        res.set_content(html, "text/html;charset=utf-8"); });

    svr.Post(R"(/admin/problem_sets/(\d+)/items/add)", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        const std::string raw = req.get_param_value("number");
        const int number = raw.empty() ? 0 : atoi(raw.c_str());
        std::string err;
        int rc = ps_ctrl.AddItem(id, number, &err);
        if (rc < 0)
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "添加失败", "题目加入题单失败，请稍后重试。",
                                                   "/admin/problem_sets/" + std::to_string(id) + "/items", "返回题单条目"),
                            "text/html;charset=utf-8");
            return;
        }
        if (rc == 0)
        {
            std::string html;
            ps_ctrl.Items(id, err, &html);
            res.status = 400;
            res.set_content(html, "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "problem_set_item_add", std::to_string(id),
                         "题号：" + std::to_string(number), req.remote_addr);
        res.set_redirect("/admin/problem_sets/" + std::to_string(id) + "/items"); });

    svr.Post(R"(/admin/problem_sets/(\d+)/items/(\d+)/remove)", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        const int number = atoi(req.matches[2].str().c_str());
        if (!ps_ctrl.RemoveItem(id, number))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "移除失败", "题目移出题单失败，请稍后重试。",
                                                   "/admin/problem_sets/" + std::to_string(id) + "/items", "返回题单条目"),
                            "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "problem_set_item_remove", std::to_string(id),
                         "题号：" + std::to_string(number), req.remote_addr);
        res.set_redirect("/admin/problem_sets/" + std::to_string(id) + "/items"); });

    svr.Post(R"(/admin/problem_sets/(\d+)/items/(\d+)/move)", [&, require_admin](const Request &req, Response &res)
             {
        ns_user_model::User admin;
        if (!require_admin(req, res, &admin))
            return;
        const uint64_t id = strtoull(req.matches[1].str().c_str(), nullptr, 10);
        const int number = atoi(req.matches[2].str().c_str());
        const int dir = req.get_param_value("dir") == "-1" ? -1 : 1;
        if (!ps_ctrl.MoveItem(id, number, dir))
        {
            res.status = 500;
            res.set_content(ns_view::ErrorPageHtml(500, "移动失败", "题单条目排序失败，请稍后重试。",
                                                   "/admin/problem_sets/" + std::to_string(id) + "/items", "返回题单条目"),
                            "text/html;charset=utf-8");
            return;
        }
        admin_ctrl.Audit(admin, "problem_set_item_move", std::to_string(id),
                         "题号：" + std::to_string(number) + "，方向：" + (dir < 0 ? "上移" : "下移"),
                         req.remote_addr);
        res.set_redirect("/admin/problem_sets/" + std::to_string(id) + "/items"); });
}
} // namespace ns_routes
