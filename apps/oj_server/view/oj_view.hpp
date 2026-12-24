#pragma once
#include <iostream>
#include <ctemplate/template.h>
#include <vector>
#include <map>
#include <algorithm>
#include <functional>
#include <sstream>
#include "../../../libs/common/Log.hpp"
#include "oj_model.hpp"
#include "submission_model.hpp"
#include "problem_status_model.hpp"
#include "admin_model.hpp"
#include "user_model.hpp"
#include "admin_log_model.hpp"
#include "forum_model.hpp"
#include "common_view.hpp"

namespace ns_view
{
    const std::string template_path = "./assets/templates/";
    // N4：指标页的数据结构。视图层不直接依赖 Control，数据由控制层填好再传进来。
    struct MetricsMachine
    {
        std::string addr;
        bool online;
        uint64_t load;
        int fail_streak;
        bool has_stats = false;
        long long disk_free_mb = 0;
        long long temp_bytes = 0;
        int running = 0;
        int max_concurrent = 0;
    };
    struct MetricsDistItem
    {
        std::string key;
        std::string label;
        int count = 0;
        int pct = 0;
    };
    struct MetricsFailure
    {
        std::string time;
        uint64_t submission_id = 0;
        int attempt = 0;
        std::string machine;
        std::string code;
        std::string detail;
    };
    struct MetricsActiveAlert
    {
        std::string kind;
        std::string since;
        std::string last_notify;
        std::string detail;
    };
    // M2-1b：趋势图一行（由 metric_sample 取回，时间只保留 MM-DD HH:MM）。
    struct MetricsTrendRow
    {
        std::string time;
        int pending = 0;
        int online = 0;
        int total = 0;
        int recent_done = 0;
        int recent_failed = 0;
        int fail_pct = 0;
        int avg_ms = 0;
        int max_ms = 0;
        int avg_wait_ms = 0;
        int avg_compile_ms = 0;
    };
    // M2-1b：最近告警（来自 admin_log 的 metric_alert）。
    struct MetricsAlert
    {
        std::string time;
        std::string kind;
        std::string detail;
    };
    struct MetricsData
    {
        int pending = 0;
        int judging = 0;
        int done = 0;
        int total = 0;
        int recent_count = 0;   // 近 1 小时判完的条数
        int avg_ms = 0;         // 平均 CPU 时间
        int avg_mem_kb = 0;     // 平均峰值内存
        int max_ms = 0;         // 近 1 小时最大耗时
        int recent_failed = 0;  // 近 1 小时判题内部错误（SE）
        int recent_fail_pct = 0;
        int avg_wait_ms = 0;
        int max_wait_ms = 0;
        int avg_compile_ms = 0;
        int max_compile_ms = 0;
        int avg_run_wall_ms = 0;
        int max_run_wall_ms = 0;
        int recent_requeues = 0;
        int recent_backend_failures = 0;
        int failures_total = 0;
        long long min_disk_free_mb = 0;
        long long sum_temp_bytes = 0;
        int alert_pending_threshold = 20;
        int alert_offline_threshold = 1;
        int alert_fail_rate_pct = 20;
        int alert_fail_min_done = 5;
        long long alert_remind_sec = 21600;
        int online_machines = 0;
        int total_machines = 0;
        int sample_interval_sec = 60;
        std::string server_time;
        std::vector<MetricsMachine> machines;
        std::vector<MetricsTrendRow> trend;
        std::vector<MetricsAlert> alerts;
        std::vector<MetricsActiveAlert> active_alerts;
        std::vector<MetricsDistItem> dist_language;
        std::vector<MetricsDistItem> dist_mode;
        std::vector<MetricsDistItem> dist_verdict;
        std::vector<MetricsDistItem> dist_termination;
        std::vector<MetricsFailure> failures;
    };


    // 管理后台首页的关键指标概览。任何一项查询失败时保持 -1，页面显示 "—"。
    struct AdminHomeStats
    {
        int problems = -1;
        int users = -1;
        int pending = -1;
        int online_machines = -1;
        int total_machines = -1;
        int pending_reports = -1;
        int submissions = -1;
    };

    struct MailStatus
    {
        std::string backend;
        std::string url;
        std::string from;
        std::string base_url;
        std::size_t pending = 0;
        unsigned long long sent = 0;
        unsigned long long retried = 0;
        unsigned long long failed = 0;
        std::string last_error;
        std::string last_error_to;
        std::string last_error_at;
    };

    using namespace ns_model;

    // ctemplate 的 {{VAR}} 默认不做 HTML 转义（题目描述恰恰要保留原始 HTML 标签），
    // 所以凡是"用户可控"的字段（用户名 / 代码 / 标准输出）都得自己先转义一遍，
    // 否则在代码里写一句 <script> 就能在详情页执行。
    // 用户程序的输出可能带 NUL 等控制字符：HTML 里原样输出会截断/乱码，
    // 这里把除 \t \n 之外的控制字节换成 '·'，保证页面可读。
    static std::string Printable(const std::string &in)
    {
        std::string out;
        out.reserve(in.size());
        for (unsigned char c : in)
        {
            if (c < 0x20 && c != '\n' && c != '\t')
                out += "\xC2\xB7"; // UTF-8 的 '·'
            else
                out.push_back(static_cast<char>(c));
        }
        return out;
    }

    // M3-2a：提交语言展示名。兼容空值（旧记录默认 cpp）。
    // 实际峰值内存（rusage 的 memory_kb）统一显示成 MB。
    static std::string MemoryText(long long kb)
    {
        if (kb <= 0)
            return "0 MB";
        const long long tenths = (kb * 10 + 512) / 1024;
        if (tenths <= 0)
            return "0 MB";
        if (tenths % 10 == 0)
            return std::to_string(tenths / 10) + " MB";
        return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " MB";
    }

    // 题目/提交记录里的内存限制已经统一按 MB 存储（迁移 027），直接原样显示。
    static std::string MemoryLimitText(long long mb)
    {
        if (mb <= 0)
            return "0 MB";
        return std::to_string(mb) + " MB";
    }

    // 给代码块逐行套 <span class="code-line">，配合 CSS counter 显示行号。
    // 入参必须已经 HTML 转义；空代码也保留一行，避免代码块塌陷。
    static std::string CodeLinesHtml(const std::string &escaped)
    {
        std::string src = escaped;
        if (!src.empty() && src.back() == '\n')
            src.pop_back();
        if (!src.empty() && src.back() == '\r')
            src.pop_back();
        if (src.empty())
            return "<span class=\"code-line\"> </span>";
        std::string out;
        std::size_t start = 0;
        while (true)
        {
            std::size_t nl = src.find('\n', start);
            std::string line = (nl == std::string::npos) ? src.substr(start) : src.substr(start, nl - start);
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            out += "<span class=\"code-line\">" + line + "</span>";
            if (nl == std::string::npos)
                break;
            start = nl + 1;
        }
        return out;
    }

    static std::string LanguageName(const std::string &language)
    {
        if (language == "python3" || language == "python")
            return "Python 3";
        if (language == "cpp" || language == "cpp11" || language == "c++11" || language.empty())
            return "C++11";
        return language;
    }

    static std::string HtmlEscape(const std::string &in)
    {
        std::string out;
        out.reserve(in.size() + in.size() / 8);
        for (size_t i = 0; i < in.size(); ++i)
        {
            switch (in[i])
            {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += in[i];
            }
        }
        return out;
    }
    class View
    {
    public:
        View()
        {
        }
        ~View()
        {
        }

        // P12：统一的右下角分页控件。
        // path 形如 "/all_questions"，params 是已经 URL 编码好的过滤条件（"q=..&star=..&"，
        // 没有条件就是空串）。页码越界一律夹到 [1, max_page]，前端输入框再由 pager.js
        // 做一次夹取，保证不会跳到不存在的页。
        static std::string PagerHtml(const std::string &path, const std::string &params,
                                     int page, int max_page)
        {
            if (max_page < 1)
                max_page = 1;
            if (page < 1)
                page = 1;
            if (page > max_page)
                page = max_page;
            // 只有一页时不渲染整套翻页控件，避免一排禁用按钮和无效的页码输入
            if (max_page <= 1)
                return "";
            const std::string base = HtmlEscape(path + "?" + params);
            const auto pagerIcon = [](const char *name)
            {
                return std::string("<svg class=\"ico ico--14\" aria-hidden=\"true\"><use href=\"#i-") + name +
                       "\"/></svg>";
            };
            const std::string iFirst = pagerIcon("chevrons-left") + "首页";
            const std::string iPrev = pagerIcon("chevron-left") + "上一页";
            const std::string iNext = pagerIcon("chevron-right") + "下一页";
            const std::string iLast = pagerIcon("chevrons-right") + "尾页";
            std::string out;
            out += "<nav class=\"pager\" aria-label=\"分页\">";

            if (page > 1)
            {
                out += "<a class=\"pg-edge\" href=\"" + base + "page=1\">" + iFirst + "</a>";
                out += "<a class=\"pg-step\" href=\"" + base + "page=" + std::to_string(page - 1) + "\">" + iPrev + "</a>";
            }
            else
            {
                out += "<span class=\"pg-edge disabled\" aria-disabled=\"true\">" + iFirst + "</span>";
                out += "<span class=\"pg-step disabled\" aria-disabled=\"true\">" + iPrev + "</span>";
            }

            // 页码按钮：首尾固定，当前页前后各两页，间隔用省略号表示。
            const int window = 2;
            int first = page - window;
            int last = page + window;
            int prev = 0;
            for (int i = 1; i <= max_page; i++)
            {
                if (i > 1 && i < max_page && (i < first || i > last))
                    continue;
                if (prev < i - 1)
                    out += "<span class=\"pg-ellipsis\" aria-hidden=\"true\">…</span>";
                if (i == page)
                    out += "<span class=\"pg-num current\" aria-current=\"page\">" + std::to_string(i) + "</span>";
                else
                    out += "<a class=\"pg-num\" href=\"" + base + "page=" + std::to_string(i) + "\">" +
                           std::to_string(i) + "</a>";
                prev = i;
            }

            out += "<form class=\"pg-jump\" data-base=\"" + base + "\" data-max=\"" +
                   std::to_string(max_page) + "\">";
            out += "<span class=\"pg-label\">第</span>";
            out += "<input class=\"pg-input\" type=\"number\" inputmode=\"numeric\" min=\"1\" max=\"" +
                   std::to_string(max_page) + "\" value=\"" + std::to_string(page) +
                   "\" aria-label=\"跳转到页码\">";
            out += "<span class=\"pg-label\">/ " + std::to_string(max_page) + " 页</span>";
            out += "<button class=\"pg-go\" type=\"submit\">跳转</button>";
            out += "</form>";

            if (page < max_page)
            {
                out += "<a class=\"pg-step\" href=\"" + base + "page=" + std::to_string(page + 1) + "\">" + iNext + "</a>";
                out += "<a class=\"pg-edge\" href=\"" + base + "page=" + std::to_string(max_page) + "\">" + iLast + "</a>";
            }
            else
            {
                out += "<span class=\"pg-step disabled\" aria-disabled=\"true\">" + iNext + "</span>";
                out += "<span class=\"pg-edge disabled\" aria-disabled=\"true\">" + iLast + "</span>";
            }
            out += "</nav>";
            return out;
        }

        struct AdminActionName
        {
            const char *code;
            const char *label;
        };

        static const std::vector<AdminActionName> &AdminActionNames()
        {
            static const std::vector<AdminActionName> names = {
                {"create", "新建题目"}, {"update", "修改题目"}, {"offline", "下线题目"}, {"restore", "恢复上线"},
                {"case_add", "新增用例"}, {"case_update", "修改用例"}, {"case_delete", "删除用例"},
                {"rejudge", "重新判题"}, {"user_role", "调整角色"}, {"user_status", "调整账号状态"},
                {"user_kick", "强制下线"}, {"recovery", "恢复判题机"}, {"clean_orphans", "清理孤儿目录"},
                {"forum_post_hide", "隐藏主题"}, {"forum_post_restore", "恢复主题"},
                {"forum_post_pin", "置顶主题"}, {"forum_post_unpin", "取消置顶"},
                {"forum_post_feature", "加精主题"}, {"forum_post_unfeature", "取消加精"},
                {"forum_reply_hide", "隐藏回复"}, {"forum_reply_restore", "恢复回复"},
                {"forum_report_resolve", "处理举报"}, {"forum_report_dismiss", "驳回举报"},
                {"problem_set_create", "新建题单"}, {"problem_set_update", "修改题单"},
                {"problem_set_delete", "删除题单"}, {"problem_set_item_add", "添加题单题目"},
                {"problem_set_item_remove", "移除题单题目"}, {"problem_set_item_move", "调整题单顺序"},
                {"log_export", "导出日志"}, {"mail_test", "发送测试邮件"}, {"metric_alert", "指标告警"}};
            return names;
        }

        static std::string AdminActionLabel(const std::string &code)
        {
            for (const auto &a : AdminActionNames())
                if (code == a.code)
                    return a.label;
            return code;
        }

        // 日志对象列：把 post:6 / 12#3 / 裸 ID 转成带类型、可点击的对象。
        static std::string AdminTargetHtml(const std::string &action, const std::string &target)
        {
            if (target.empty() || target == "-" || target == "0")
                return "—";
            auto link = [](const std::string &href, const std::string &text) {
                return "<a class=\"link\" href=\"" + HtmlEscape(href) + "\">" + HtmlEscape(text) + "</a>";
            };
            if (target == "judge_machines")
                return link("/admin/metrics", "判题机");
            auto digits = [](const std::string &v) {
                if (v.empty())
                    return false;
                for (char c : v)
                    if (c < '0' || c > '9')
                        return false;
                return true;
            };
            const std::size_t colon = target.find(':');
            const std::string prefix = colon == std::string::npos ? std::string() : target.substr(0, colon);
            const std::string rest = colon == std::string::npos ? target : target.substr(colon + 1);
            if (prefix == "post" && digits(rest))
                return link("/forum/p/" + rest, "主题 #" + rest);
            if (prefix == "reply" && digits(rest))
                return link("/admin/forum", "回复 #" + rest);
            if (prefix == "report" && digits(rest))
                return link("/admin/forum/reports", "举报 #" + rest);
            if (prefix == "submission" && digits(rest))
                return link("/submission/" + rest, "提交 #" + rest);
            if (prefix == "problem" && digits(rest))
                return link("/question/" + rest, "题目 #" + rest);
            if (prefix == "problem_set" && digits(rest))
                return link("/admin/problem_sets/" + rest + "/items", "题单 #" + rest);
            if (prefix == "user" && digits(rest))
                return link("/admin/users", "用户 #" + rest);
            const std::size_t hash = target.find('#');
            if (hash != std::string::npos)
            {
                const std::string number = target.substr(0, hash);
                const std::string index = target.substr(hash + 1);
                if (digits(number))
                {
                    std::string text = "题目 #" + number;
                    if (!index.empty())
                        text += " 用例 #" + index;
                    return link("/admin/problems/" + number + "/cases", text);
                }
            }
            if (digits(target))
            {
                if (action == "user_role" || action == "user_status" || action == "user_kick")
                    return link("/admin/users", "用户 #" + target);
                if (action == "create" || action == "update" || action == "offline" || action == "restore")
                    return link("/question/" + target, "题目 #" + target);
                if (action.rfind("problem_set_", 0) == 0)
                    return link("/admin/problem_sets/" + target + "/items", "题单 #" + target);
                if (action.rfind("case_", 0) == 0)
                    return link("/admin/problems/" + target + "/cases", "题目 #" + target);
            }
            if (action == "mail_test")
                return "邮箱 " + HtmlEscape(target);
            static const std::map<std::string, std::string> types = {
                {"post", "主题"}, {"reply", "回复"}, {"report", "举报"}, {"submission", "提交"},
                {"problem", "题目"}, {"problem_set", "题单"}, {"user", "用户"}};
            auto it = types.find(prefix);
            if (it != types.end())
                return HtmlEscape(it->second) + " " + HtmlEscape(rest);
            return HtmlEscape(target);
        }

        // 审计日志的"动作"下拉：固定动作 + 全部；历史/未知动作也保留成一项，
        // 避免筛选后下拉框里显示不出当前条件。option value 保留原始动作码。
        static std::string ActionOptions(const std::string &current)
        {
            bool known = current.empty();
            for (const auto &a : AdminActionNames())
                if (current == a.code)
                    known = true;

            std::string out = "<option value=\"\"";
            if (current.empty())
                out += " selected";
            out += ">全部动作</option>";
            for (const auto &a : AdminActionNames())
            {
                out += "<option value=\"" + std::string(a.code) + "\"";
                if (current == a.code)
                    out += " selected";
                out += ">" + HtmlEscape(a.label) + "</option>";
            }
            if (!known)
                out += "<option value=\"" + HtmlEscape(current) + "\" selected>" +
                       HtmlEscape(current) + "（当前条件）</option>";
            return out;
        }
        // N5：题库页改成服务端筛选 + 分页，所以这里要把"当前筛选条件"回填到表单，
        // 并且翻页链接必须带上同样的条件（query_suffix），否则翻到第 2 页就变回全量了。
        void AllExpandHtml(const std::vector<Question> &rows,
                           const std::string &keyword, const std::string &star, const std::string &tag,
                           int page, int max_page, int total,
                           const std::vector<std::string> &all_tags,
                           bool logged_in, const std::map<std::string, int> &statuses,
                           std::string *html)
        {
            std::string src_html = template_path + "all_questions.html";
            ctemplate::TemplateDictionary root("all_questions");
            // P0-C3：题库页切换到新 UI 壳（双主题 + 同步渲染登录态）
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("total", std::to_string(total));
            root.SetValue("page", std::to_string(page));
            root.SetValue("max_page", std::to_string(max_page));
            root.SetValue("keyword", HtmlEscape(keyword));

            std::string params;
            if (!keyword.empty())
                params += "q=" + UrlEncode(keyword) + "&";
            if (!star.empty())
                params += "star=" + UrlEncode(star) + "&";
            if (!tag.empty())
                params += "tag=" + UrlEncode(tag) + "&";
            root.SetValue("pager_html", PagerHtml("/all_questions", params, page, max_page));

            // 难度下拉的选中项：ctemplate 没法定向设置 <option selected>，只能每种状态一个正向 section
            root.AddSectionDictionary(star == "简单" ? "sel_easy"
                                      : star == "中等" ? "sel_medium"
                                      : star == "困难" ? "sel_hard"
                                                       : "sel_all");
            for (size_t i = 0; i < all_tags.size(); i++)
            {
                ctemplate::TemplateDictionary *t = root.AddSectionDictionary("tag_list");
                t->SetValue("name", HtmlEscape(all_tags[i]));
                t->SetValue("selected", all_tags[i] == tag ? " selected" : "");
            }
            root.AddSectionDictionary(tag.empty() ? "tag_all_sel" : "tag_has_sel");

            for (auto &q : rows)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("question_list");
                sub->SetValue("number", q.number);
                sub->SetValue("title", q.title);
                sub->SetValue("star", q.star);
                // M4-4b：登录用户展示三态；未登录给"—"（不显示"未开始"字样）
                if (logged_in)
                {
                    std::map<std::string, int>::const_iterator it = statuses.find(q.number);
                    const int st = (it == statuses.end())
                                       ? ns_problem_status_model::kStatusNone
                                       : it->second;
                    if (st == ns_problem_status_model::kStatusNone)
                    {
                        sub->AddSectionDictionary("status_none");
                    }
                    else
                    {
                        ctemplate::TemplateDictionary *st_d = sub->AddSectionDictionary("status_known");
                        st_d->SetValue("status_class", ns_problem_status_model::CssClass(st));
                        st_d->SetValue("status_text", ns_problem_status_model::Text(st));
                    }
                }
                else
                {
                    sub->AddSectionDictionary("status_anon");
                }
                std::vector<std::string> ts;
                StringUtil::SplitString(q.tags, &ts, ",");
                for (size_t i = 0; i < ts.size(); i++)
                {
                    std::string t = ts[i];
                    while (!t.empty() && (t[0] == ' ' || t[0] == '\t'))
                        t.erase(t.begin());
                    while (!t.empty() && (t[t.size() - 1] == ' ' || t[t.size() - 1] == '\t'))
                        t.erase(t.size() - 1);
                    if (t.empty())
                        continue;
                    sub->AddSectionDictionary("tags")->SetValue("name", HtmlEscape(t));
                }
            }
            if (rows.empty())
                root.AddSectionDictionary("no_result");
            else
                root.AddSectionDictionary("has_result");
            // 获取渲染的html
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            // 模板里有语法错误时 GetTemplate 返回 nullptr，直接 Expand 会让整个进程段错误。
            // 宁可这一页显示"渲染失败"，也不能把服务带走。
            if (tpl == nullptr)
            {
                LOG(ERROR) << "题库模板渲染失败: " << src_html;
                *html = "<h2>页面渲染失败</h2><p>题库模板有语法错误，请查看服务端日志。</p>";
                return;
            }

            // 开始完成渲染功能
            tpl->Expand(html, &root);
        }
        bool SubmissionsExpandHtml(const std::vector<ns_submission_model::SubmissionRow> &rows,
                                   const std::string &verdict_filter, const std::string &keyword,
                                   int page, int max_page, int total, std::string *html)
        {
            std::string src_html = template_path + "submissions.html";
            ctemplate::TemplateDictionary root("submissions");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("keyword", HtmlEscape(keyword));
            root.SetValue("verdict_value", HtmlEscape(verdict_filter));
            root.SetValue("total", std::to_string(total));
            root.SetValue("page", std::to_string(page));
            root.SetValue("max_page", std::to_string(max_page > 0 ? max_page : 1));
            std::string params;
            if (!verdict_filter.empty())
                params += "verdict=" + UrlEncode(verdict_filter) + "&";
            if (!keyword.empty())
                params += "q=" + UrlEncode(keyword) + "&";
            root.SetValue("pager_html", PagerHtml("/submissions", params, page, max_page));
            for (auto &r : rows)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("submission_list");
                sub->SetValue("id", std::to_string(r.id));
                sub->SetValue("username", HtmlEscape(r.username));
                // M4-1c：普通用户名可点进个人主页；已注销用户保持纯文本
                if (!r.username.empty() && r.username != "已注销用户")
                {
                    sub->AddSectionDictionary("username_link")->SetValue(
                        "username_url", HtmlEscape("/user/" + UrlEncode(r.username)));
                }
                else
                {
                    sub->AddSectionDictionary("no_username_link");
                }
                sub->SetValue("number", r.question_number);
                if (!r.title.empty())
                {
                    sub->AddSectionDictionary("has_title")->SetValue("title", HtmlEscape(r.title));
                }
                else
                {
                    sub->AddSectionDictionary("no_title");
                }
                // S11c：异步判题刚入队时库里没有 verdict，列表里显示"判题中"而不是空白
                sub->SetValue("verdict", r.verdict.empty() ? std::string("判题中") : r.verdict);
                // 供 CSS 上色：v-AC / v-CE / v-TLE / v-MLE / v-RE / v-SE / v-PENDING
                sub->SetValue("verdict_class", r.verdict.empty() ? std::string("v-PENDING") : ("v-" + r.verdict));
                sub->SetValue("verdict_raw", r.verdict.empty() ? std::string("PENDING") : r.verdict);
                sub->SetValue("language", LanguageName(r.language));
                sub->SetValue("limits", std::to_string(r.cpu_limit) + "s / " + MemoryLimitText(r.mem_limit));
                sub->SetValue("time_limit_text", std::to_string(r.cpu_limit) + "s");
                sub->SetValue("memory_limit_text", MemoryLimitText(r.mem_limit));
                sub->SetValue("time", r.create_time);
            }
            if (rows.empty())
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("empty_list");
                sub->SetValue("empty_hint", (verdict_filter.empty() && keyword.empty())
                                                ? std::string("还没有任何提交记录，去题库里交一题试试？")
                                                : std::string("没有符合条件的提交记录，换个关键词或结果试试。"));
            }
            else
            {
                root.AddSectionDictionary("has_result");
            }
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            // 模板语法错/文件缺失时 GetTemplate 返回 nullptr，直接 Expand 会让整个进程段错误
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }
        // 管理端题目表单（P4 新增 / P5 编辑共用一套模板）。出错时把已填内容原样回填。
        bool AdminProblemFormExpandHtml(const std::map<std::string, std::string> &vals,
                                        const std::string &error, bool is_edit, const std::string &number,
                                        std::string *html)
        {
            std::string src_html = template_path + "admin_problem_form.html";
            ctemplate::TemplateDictionary root("admin_problem_form");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", is_edit ? ("编辑题目 #" + number) : "新增题目");
            root.SetValue("head_title", is_edit ? ("编辑题目 #" + number) : "新增题目");
            root.SetValue("form_action", is_edit ? ("/admin/problems/" + number + "/update") : "/admin/problems/create");
            root.SetValue("submit_label", is_edit ? "保存修改" : "保存题目");
            if (is_edit)
            {
                root.AddSectionDictionary("is_edit");
                root.SetValue("f_number", HtmlEscape(number));
            }
            else
            {
                root.AddSectionDictionary("is_new");
            }

            auto get = [&vals](const std::string &k, const std::string &def) -> std::string
            {
                auto it = vals.find(k);
                if (it == vals.end() || it->second.empty())
                    return def;
                return it->second;
            };

            if (!error.empty())
                root.AddSectionDictionary("error")->SetValue("error", HtmlEscape(error));

            root.SetValue("f_title", HtmlEscape(get("title", "")));
            {
                const std::string star = get("star", "简单");
                root.SetValue("f_star", HtmlEscape(star));
                if (star == "中等")
                    root.AddSectionDictionary("star_medium");
                else if (star == "困难")
                    root.AddSectionDictionary("star_hard");
                else
                    root.AddSectionDictionary("star_easy");
            }
            root.SetValue("f_cpu", HtmlEscape(get("cpu_limit", "1")));
            root.SetValue("f_mem", HtmlEscape(get("mem_limit", "30")));
            root.SetValue("f_desc", HtmlEscape(get("desc", "")));
            root.SetValue("f_header", HtmlEscape(get("header", "#include <iostream>\nusing namespace std;\n\nclass Solution {\npublic:\n    // 在这里写你的代码\n};\n")));
            root.SetValue("f_tail", HtmlEscape(get("tail", "")));
            root.SetValue("f_header_py", HtmlEscape(get("header_py", "")));
            root.SetValue("f_tail_py", HtmlEscape(get("tail_py", "")));
            root.SetValue("f_cases", HtmlEscape(get("cases", "")));
            root.SetValue("f_tags", HtmlEscape(get("tags", "")));

            const std::string mode = get("mode", "func");
            if (mode == "acm")
                root.AddSectionDictionary("mode_acm");
            else
                root.AddSectionDictionary("mode_func");

            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }

        // P9/P11：用户管理列表（分页 + 状态筛选）
        bool AdminUsersExpandHtml(const std::vector<ns_user_model::UserRow> &rows,
                                  const std::string &keyword, int status_filter,
                                  int page, int max_page, int total,
                                  const std::string &error, std::string *html)
        {
            std::string src_html = template_path + "admin_users.html";
            ctemplate::TemplateDictionary root("admin_users");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", "用户管理");
            root.SetValue("keyword", HtmlEscape(keyword));
            root.SetValue("total", std::to_string(total));
            root.SetValue("page", std::to_string(page));
            root.SetValue("max_page", std::to_string(max_page));
            std::string params;
            if (!keyword.empty())
                params += "q=" + UrlEncode(keyword) + "&";
            if (status_filter >= 0)
                params += "status=" + std::to_string(status_filter) + "&";
            root.SetValue("pager_html", PagerHtml("/admin/users", params, page, max_page));
            // 状态筛选：下拉框用 section 标出当前选中项（ctemplate 没法定向设置 option）
            root.SetValue("status_value", std::to_string(status_filter));
            root.SetValue("status_label", status_filter == 0 ? "只看正常" : (status_filter == 1 ? "只看已封禁" : "全部状态"));
            if (status_filter == 0)
                root.AddSectionDictionary("sel_normal");
            else if (status_filter == 1)
                root.AddSectionDictionary("sel_banned");
            else
                root.AddSectionDictionary("sel_all");
            std::string qs = "&q=" + UrlEncode(keyword);
            if (status_filter == 0 || status_filter == 1)
                qs += "&status=" + std::to_string(status_filter);
            root.SetValue("query_suffix", qs);
            if (!error.empty())
                root.AddSectionDictionary("error")->SetValue("error", HtmlEscape(error));
            for (const auto &u : rows)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("users");
                d->SetValue("id", std::to_string(u.id));
                d->SetValue("username", HtmlEscape(u.username));
                d->SetValue("email", HtmlEscape(u.email));
                d->SetValue("create_time", HtmlEscape(u.create_time));
                d->SetValue("role_text", u.role == 1 ? "管理员" : "普通用户");
                d->SetValue("role_class", u.role == 1 ? "badge role-admin" : "badge role-user");
                d->SetValue("status_text", u.status == 0 ? "正常" : "已封禁");
                d->SetValue("status_class", u.status == 0 ? "ok" : "banned");
                // 角色/封禁按钮的文案跟着当前状态走（点一下就是"切成另一种"）
                d->SetValue("role_action", u.role == 1 ? "0" : "1");
                d->SetValue("role_label", u.role == 1 ? "降为普通" : "设为管理员");
                d->SetValue("status_action", u.status == 0 ? "1" : "0");
                d->SetValue("status_label", u.status == 0 ? "封禁" : "解封");
                d->SetValue("status_btn_class", u.status == 0 ? "link-danger" : "");
            }
            if (rows.empty())
                root.AddSectionDictionary("no_users");
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }

        // P7：ACM 用例管理
        bool AdminCasesExpandHtml(const std::string &number,
                                  const std::vector<ns_admin_model::CaseManager::CaseData> &cases,
                                  const std::string &error, std::string *html)
        {
            std::string src_html = template_path + "admin_cases.html";
            ctemplate::TemplateDictionary root("admin_cases");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", "用例管理 #" + number);
            root.SetValue("head_title", "用例管理 #" + number);
            root.SetValue("number", HtmlEscape(number));
            root.SetValue("total", std::to_string(cases.size()));
            if (!error.empty())
                root.AddSectionDictionary("error")->SetValue("error", HtmlEscape(error));
            for (size_t i = 0; i < cases.size(); i++)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("cases");
                d->SetValue("idx", std::to_string(i + 1));
                d->SetValue("input", HtmlEscape(cases[i].input));
                d->SetValue("output", HtmlEscape(cases[i].output));
                d->SetValue("in_len", std::to_string(cases[i].input.size()));
                d->SetValue("out_len", std::to_string(cases[i].output.size()));
            }
            if (cases.empty() && error.empty())
                root.AddSectionDictionary("no_cases");
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }

        static std::string UrlEncode(const std::string &in)
        {
            static const char *hex = "0123456789ABCDEF";
            std::string out;
            for (unsigned char c : in)
            {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '_' || c == '.' || c == '~')
                    out += (char)c;
                else
                {
                    out += '%';
                    out += hex[c >> 4];
                    out += hex[c & 0x0F];
                }
            }
            return out;
        }

        // P7/P10：审计日志（过滤 + 分页）
        // F4：管理端论坛主题列表
        bool AdminForumPostsExpandHtml(const std::vector<ns_forum_model::AdminPostRow> &rows,
                                       const std::string &keyword, int status_filter,
                                       int page, int max_page, int total,
                                       const std::string &error, std::string *html)
        {
            ctemplate::TemplateDictionary root("admin_forum_posts");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", "论坛管理");
            root.SetValue("f_q", HtmlEscape(keyword));
            root.SetValue("total", std::to_string(total));
            root.SetValue("page", std::to_string(page));
            root.SetValue("max_page", std::to_string(max_page));
            std::string params;
            if (!keyword.empty())
                params += "q=" + UrlEncode(keyword) + "&";
            if (status_filter >= 0)
                params += "status=" + std::to_string(status_filter) + "&";
            root.SetValue("pager_html", PagerHtml("/admin/forum", params, page, max_page));
            if (status_filter == 0)
                root.AddSectionDictionary("status_visible");
            else if (status_filter == 1)
                root.AddSectionDictionary("status_hidden");
            else
                root.AddSectionDictionary("status_all");
            if (!error.empty())
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("error");
                d->SetValue("error", HtmlEscape(error));
            }
            for (const auto &p : rows)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("posts");
                d->SetValue("id", std::to_string(p.id));
                d->SetValue("title", HtmlEscape(p.title));
                d->SetValue("author", HtmlEscape(p.author_name));
                d->SetValue("ctx", HtmlEscape(p.board_name.empty()
                                                   ? ("题目 #" + p.question_number)
                                                   : p.board_name));
                d->SetValue("create_time", HtmlEscape(p.create_time));
                d->SetValue("reply_count", std::to_string(p.reply_count));
                d->SetValue("like_count", std::to_string(p.like_count));
                d->SetValue("report_count", std::to_string(p.report_count));
                if (p.status == 0)
                    d->AddSectionDictionary("visible");
                else
                    d->AddSectionDictionary("hidden");
                if (p.kind == 1)
                    d->AddSectionDictionary("solution");
                if (p.is_pinned)
                    d->AddSectionDictionary("pinned");
                else
                    d->AddSectionDictionary("unpinned");
                if (p.is_featured)
                    d->AddSectionDictionary("featured");
                else
                    d->AddSectionDictionary("unfeatured");
                if (p.report_count > 0)
                    d->AddSectionDictionary("has_report");
                else
                    d->AddSectionDictionary("no_report");
            }
            if (rows.empty())
                root.AddSectionDictionary("no_posts");
            const std::string src_html = template_path + "admin_forum_posts.html";
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }

        // F4：管理端举报队列
        bool AdminForumReportsExpandHtml(const std::vector<ns_forum_model::ReportRow> &rows,
                                         int status_filter, int page, int max_page, int total,
                                         const std::string &error, std::string *html)
        {
            ctemplate::TemplateDictionary root("admin_forum_reports");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", "论坛管理");
            root.SetValue("total", std::to_string(total));
            root.SetValue("page", std::to_string(page));
            root.SetValue("max_page", std::to_string(max_page));
            std::string params;
            if (status_filter >= 0)
                params += "status=" + std::to_string(status_filter) + "&";
            root.SetValue("pager_html", PagerHtml("/admin/forum/reports", params, page, max_page));
            if (status_filter == 0)
                root.AddSectionDictionary("tab_pending");
            else if (status_filter == 1)
                root.AddSectionDictionary("tab_resolved");
            else if (status_filter == 2)
                root.AddSectionDictionary("tab_dismissed");
            else
                root.AddSectionDictionary("tab_all");
            if (!error.empty())
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("error");
                d->SetValue("error", HtmlEscape(error));
            }
            for (const auto &r : rows)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("reports");
                d->SetValue("id", std::to_string(r.id));
                d->SetValue("reporter", HtmlEscape(r.reporter_name));
                d->SetValue("target_title", HtmlEscape(r.target_title));
                d->SetValue("reason", HtmlEscape(r.reason));
                d->SetValue("create_time", HtmlEscape(r.create_time));
                d->SetValue("post_id", std::to_string(r.post_id));
                if (r.target_type == 1)
                    d->AddSectionDictionary("target_post");
                else
                {
                    d->AddSectionDictionary("target_reply");
                    d->SetValue("reply_id", std::to_string(r.target_id));
                }
                if (r.status == 0)
                    d->AddSectionDictionary("pending");
                else if (r.status == 1)
                    d->AddSectionDictionary("resolved");
                else
                    d->AddSectionDictionary("dismissed");
                if (!r.handle_time.empty())
                    d->SetValue("handle_time", HtmlEscape(r.handle_time));
                if (!r.handle_note.empty())
                    d->SetValue("handle_note", HtmlEscape(r.handle_note));
            }
            if (rows.empty())
                root.AddSectionDictionary("no_reports");
            const std::string src_html = template_path + "admin_forum_reports.html";
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }

        bool AdminLogsExpandHtml(const std::vector<ns_admin_log_model::AdminLogEntry> &rows,
                                 const ns_admin_log_model::LogQuery &q,
                                 int page, int max_page, int total, std::string *html)
        {
            std::string src_html = template_path + "admin_logs.html";
            ctemplate::TemplateDictionary root("admin_logs");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", "操作日志");
            root.SetValue("f_action", HtmlEscape(q.action));
            root.SetValue("f_admin", HtmlEscape(q.admin_name));
            root.SetValue("f_target", HtmlEscape(q.target));
            root.SetValue("f_from", HtmlEscape(q.from_date));
            root.SetValue("f_to", HtmlEscape(q.to_date));
            root.SetValue("total", std::to_string(total));
            root.SetValue("page", std::to_string(page));
            root.SetValue("max_page", std::to_string(max_page));
            // 翻页链接要把当前过滤条件一起带上，否则"第 2 页"会跳回全量
            std::string params;
            if (!q.action.empty())
                params += "action=" + UrlEncode(q.action) + "&";
            if (!q.admin_name.empty())
                params += "admin=" + UrlEncode(q.admin_name) + "&";
            if (!q.target.empty())
                params += "target=" + UrlEncode(q.target) + "&";
            if (!q.from_date.empty())
                params += "from=" + UrlEncode(q.from_date) + "&";
            if (!q.to_date.empty())
                params += "to=" + UrlEncode(q.to_date) + "&";
            root.SetValue("pager_html", PagerHtml("/admin/logs", params, page, max_page));
            std::string export_qs = params;
            if (!export_qs.empty() && export_qs[export_qs.size() - 1] == '&')
                export_qs.pop_back();
            root.SetValue("export_url", HtmlEscape("/admin/logs/export" +
                                                   (export_qs.empty() ? std::string() : "?" + export_qs)));
            root.SetValue("action_options", ActionOptions(q.action));
            for (const auto &e : rows)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("logs");
                d->SetValue("id", std::to_string(e.id));
                d->SetValue("time", HtmlEscape(e.create_time));
                d->SetValue("admin", HtmlEscape(e.admin_name));
                d->SetValue("action", HtmlEscape(e.action));
                d->SetValue("action_label", HtmlEscape(AdminActionLabel(e.action)));
                d->SetValue("target", HtmlEscape(e.target));
                d->SetValue("target_html", AdminTargetHtml(e.action, e.target));
                d->SetValue("detail", HtmlEscape(e.detail));
                d->SetValue("ip", HtmlEscape(e.ip));
            }
            if (rows.empty())
                root.AddSectionDictionary("no_logs");
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }

        // P3：题目管理只读列表 + 一致性自检
        // 每一行除了元数据，还带上磁盘检查结果（目录/题面/模板/用例），有不一致就标红。
        bool AdminProblemsExpandHtml(const std::vector<ns_admin_model::AdminProblemRow> &rows,
                                     const std::vector<std::string> &orphan_dirs,
                                     const std::vector<std::string> &legacy_only,
                                     const std::string &notice,
                                     std::string *html)
        {
            std::string src_html = template_path + "admin_problems.html";
            ctemplate::TemplateDictionary root("admin_problems");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", "题目管理");

            int issue_count = 0;
            int offline_count = 0;
            for (const auto &r : rows)
            {
                // P6：在线题进主表（带编辑/下线），已下线的进"已下线"表（带恢复）
                if (r.p.status != 0)
                {
                    ctemplate::TemplateDictionary *o = root.AddSectionDictionary("offline_problems");
                    o->SetValue("number", r.p.number);
                    o->SetValue("title", HtmlEscape(r.p.title));
                    o->SetValue("star", HtmlEscape(r.p.star));
                    o->SetValue("mode", r.p.mode);
                    o->SetValue("mode_class", r.p.mode == "acm" ? "badge-acm" : "badge-func");
                    ++offline_count;
                    continue;
                }
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("problems");
                d->SetValue("number", r.p.number);
                d->SetValue("title", HtmlEscape(r.p.title));
                d->SetValue("star", HtmlEscape(r.p.star));
                d->SetValue("limits", std::to_string(r.p.cpu_limit) + "s / " + MemoryLimitText(r.p.mem_limit));
                d->SetValue("time_limit_text", std::to_string(r.p.cpu_limit) + "s");
                d->SetValue("memory_limit_text", MemoryLimitText(r.p.mem_limit));
                d->SetValue("mode", r.p.mode);
                d->SetValue("mode_class", r.p.mode == "acm" ? "badge-acm" : "badge-func");
                if (r.p.mode == "acm")
                    d->AddSectionDictionary("is_acm");
                d->SetValue("status_text", r.p.status == 0 ? "在线" : "已下线");
                d->SetValue("status_class", r.p.status == 0 ? "st-on" : "st-off");

                if (r.p.mode == "acm")
                {
                    d->SetValue("cases", std::to_string(r.case_in) + " 组");
                    d->SetValue("cases_class", r.case_in == r.case_out && r.case_in > 0 ? "cases-ok" : "cases-bad");
                }
                else
                {
                    d->SetValue("cases", "—");
                    d->SetValue("cases_class", "cases-na");
                }

                if (r.issues.empty())
                {
                    d->SetValue("health", "正常");
                    d->SetValue("health_class", "ok");
                }
                else
                {
                    std::string joined;
                    for (size_t i = 0; i < r.issues.size(); i++)
                    {
                        if (i)
                            joined += "、";
                        joined += r.issues[i];
                    }
                    d->SetValue("health", HtmlEscape(joined));
                    d->SetValue("health_class", "bad");
                    ++issue_count;
                }
            }

            root.SetValue("total", std::to_string(rows.size() - offline_count));
            root.SetValue("offline_total", std::to_string(offline_count));
            if (offline_count > 0)
                root.AddSectionDictionary("has_offline");
            root.SetValue("issue_count", std::to_string(issue_count));
            // 孤儿目录和 questions.list 残留同样属于一致性异常，不能同时显示"检查通过"。
            const bool all_clean = (issue_count == 0 && orphan_dirs.empty() && legacy_only.empty());
            if (all_clean)
                root.AddSectionDictionary("all_ok");
            if (issue_count > 0)
                root.AddSectionDictionary("has_issue");
            if (rows.empty())
                root.AddSectionDictionary("no_problems");

            if (!orphan_dirs.empty())
            {
                root.AddSectionDictionary("has_orphans");
                root.SetValue("orphan_count", std::to_string(orphan_dirs.size()));
            }
            if (!legacy_only.empty())
                root.AddSectionDictionary("has_legacy");
            for (const auto &n : orphan_dirs)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("orphans");
                d->SetValue("number", HtmlEscape(n));
            }
            for (const auto &n : legacy_only)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("legacy_only");
                d->SetValue("number", HtmlEscape(n));
            }

            // N2：清理孤儿目录的结果回显（清空前先把结果带到页面，refresh 后不再重复）
            if (!notice.empty())
            {
                root.AddSectionDictionary("has_notice")->SetValue("notice", HtmlEscape(notice));
            }

            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }

        // N4 / M2-1 / D3-b：观测性页面（队列、近 1 小时统计、判题机、趋势、分布、告警）
        bool AdminMetricsExpandHtml(const MetricsData &d, std::string *html)
        {
            std::string src_html = template_path + "admin_metrics.html";
            ctemplate::TemplateDictionary root("admin_metrics");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", "运行指标");
            root.SetValue("server_time", HtmlEscape(d.server_time));
            // 统计失败时控制层填 -1，页面上显示 "—"，别把"没查到"渲染成 0
            auto num = [](int v) { return v < 0 ? std::string("\u2014") : std::to_string(v); };
            auto numll = [](long long v) { return v < 0 ? std::string("\u2014") : std::to_string(v); };
            root.SetValue("pending", num(d.pending));
            root.SetValue("judging", num(d.judging));
            root.SetValue("done", num(d.done));
            root.SetValue("total", num(d.total));
            root.SetValue("recent_count", num(d.recent_count));
            root.SetValue("avg_ms", num(d.avg_ms));
            root.SetValue("avg_mem_kb", num(d.avg_mem_kb));
            root.SetValue("max_ms", num(d.max_ms));
            root.SetValue("recent_failed", num(d.recent_failed));
            root.SetValue("recent_fail_pct", num(d.recent_fail_pct));
            root.SetValue("recent_fail_text", d.recent_fail_pct < 0
                                                  ? std::string("\u2014")
                                                  : std::to_string(d.recent_fail_pct) + "%");
            root.SetValue("avg_wait_ms", num(d.avg_wait_ms));
            root.SetValue("max_wait_ms", num(d.max_wait_ms));
            root.SetValue("avg_compile_ms", num(d.avg_compile_ms));
            root.SetValue("max_compile_ms", num(d.max_compile_ms));
            root.SetValue("avg_run_wall_ms", num(d.avg_run_wall_ms));
            root.SetValue("max_run_wall_ms", num(d.max_run_wall_ms));
            root.SetValue("recent_requeues", num(d.recent_requeues));
            root.SetValue("recent_backend_failures", num(d.recent_backend_failures));
            root.SetValue("failures_total", num(d.failures_total));
            root.SetValue("min_disk_free_mb", numll(d.min_disk_free_mb));
            root.SetValue("sum_temp_bytes", numll(d.sum_temp_bytes));
            root.SetValue("sample_interval", d.sample_interval_sec > 0
                                                  ? std::to_string(d.sample_interval_sec)
                                                  : std::string("—"));
            root.SetValue("sample_interval_text", d.sample_interval_sec > 0
                                                       ? std::to_string(d.sample_interval_sec) + " 秒"
                                                       : std::string("已关闭"));
            root.SetValue("alert_pending_threshold", std::to_string(d.alert_pending_threshold));
            root.SetValue("alert_offline_threshold", std::to_string(d.alert_offline_threshold));
            root.SetValue("alert_fail_rate_pct", std::to_string(d.alert_fail_rate_pct));
            root.SetValue("alert_fail_min_done", std::to_string(d.alert_fail_min_done));
            root.SetValue("alert_remind_sec", std::to_string(d.alert_remind_sec));
            if (d.pending > 0)
                root.ShowSection("has_backlog");

            auto alert_text = [](const std::string &kind) -> std::string
            {
                if (kind == "queue_backlog")
                    return "待判题堆积";
                if (kind == "judge_machine_offline")
                    return "判题机离线";
                if (kind == "judge_failure_rate")
                    return "判题失败率";
                return kind;
            };
            if (d.sample_interval_sec <= 0)
                root.ShowSection("alerts_sampling_off");
            else if (d.active_alerts.empty())
                root.ShowSection("no_active_alerts");
            for (size_t i = 0; i < d.active_alerts.size(); i++)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("active_alerts");
                sub->SetValue("kind", HtmlEscape(alert_text(d.active_alerts[i].kind)));
                sub->SetValue("since", d.active_alerts[i].since.empty() ? "—" : HtmlEscape(d.active_alerts[i].since));
                sub->SetValue("last_notify", d.active_alerts[i].last_notify.empty() ? "—" : HtmlEscape(d.active_alerts[i].last_notify));
                sub->SetValue("detail", HtmlEscape(d.active_alerts[i].detail));
            }

            int online = 0;
            for (size_t i = 0; i < d.machines.size(); i++)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("machines");
                const MetricsMachine &m = d.machines[i];
                sub->SetValue("addr", HtmlEscape(m.addr));
                sub->SetValue("load", std::to_string(m.load));
                sub->SetValue("fail_streak", std::to_string(m.fail_streak));
                sub->SetValue("state_text", m.online ? "在线" : "离线");
                sub->SetValue("state_class", m.online ? "st-on" : "st-off");
                const bool stats_ok = m.online && m.has_stats;
                sub->SetValue("disk_free_text", stats_ok ? std::to_string(m.disk_free_mb) + " MB" : "—");
                sub->SetValue("temp_text", stats_ok ? std::to_string(m.temp_bytes) + " B" : "—");
                sub->SetValue("running_text", stats_ok ? std::to_string(m.running) + "/" + std::to_string(m.max_concurrent) : "—");
                if (m.online)
                    online++;
            }
            if (d.machines.empty())
                root.ShowSection("no_machines");
            root.SetValue("online_count", std::to_string(online));
            root.SetValue("machine_count", std::to_string(d.machines.size()));

            // 内联 SVG：320x92，左边距 8、右边距 312，顶部 10、底部 68。
            // which：0=待判题，1=在线判题机，2=近 1 小时 SE 率，3=平均等待，4=平均编译。
            auto make_svg = [&](const std::vector<MetricsTrendRow> &rows, int which,
                                const std::string &css_class) -> std::string
            {
                if (rows.empty())
                    return "";
                auto value_of = [which](const MetricsTrendRow &r) -> int {
                    if (which == 0)
                        return r.pending;
                    if (which == 1)
                        return r.online;
                    if (which == 2)
                        return r.fail_pct;
                    if (which == 3)
                        return r.avg_wait_ms;
                    return r.avg_compile_ms;
                };
                int maxv = 1, last = 0;
                for (size_t i = 0; i < rows.size(); i++)
                {
                    const int v = value_of(rows[i]);
                    if (v > maxv)
                        maxv = v;
                    last = v;
                }
                if (which == 1 && d.total_machines > maxv)
                    maxv = d.total_machines;
                if (which == 2)
                    maxv = 100;

                std::ostringstream svg;
                svg << "<svg class=\"trend\" viewBox=\"0 0 320 92\" role=\"img\" aria-label=\"趋势图\">";
                svg << "<line class=\"trend-base\" x1=\"8\" y1=\"68\" x2=\"312\" y2=\"68\" stroke-width=\"1\"/>";
                const int n = static_cast<int>(rows.size());
                std::string points;
                for (int i = 0; i < n; i++)
                {
                    const int x = (n == 1) ? 160 : 8 + (304 * i) / (n - 1);
                    int y = 68 - (value_of(rows[i]) * 58 / maxv);
                    if (y < 10)
                        y = 10;
                    if (y > 68)
                        y = 68;
                    points += std::to_string(x) + "," + std::to_string(y) + " ";
                }
                svg << "<polyline class=\"trend-line " << css_class
                    << "\" stroke-width=\"2\" stroke-linejoin=\"round\" points=\"" << points << "\"/>";
                svg << "<text class=\"trend-value\" x=\"8\" y=\"10\">" << last
                    << "</text>";
                svg << "<text class=\"trend-axis\" x=\"8\" y=\"89\">"
                    << HtmlEscape(rows.front().time) << "</text>";
                svg << "<text class=\"trend-axis\" x=\"312\" y=\"89\" text-anchor=\"end\">"
                    << HtmlEscape(rows.back().time) << "</text>";
                svg << "</svg>";
                return svg.str();
            };
            root.SetValue("trend_queue_svg", make_svg(d.trend, 0, "trend-queue"));
            root.SetValue("trend_online_svg", make_svg(d.trend, 1, "trend-online"));
            root.SetValue("trend_fail_svg", make_svg(d.trend, 2, "trend-fail"));
            root.SetValue("trend_wait_svg", make_svg(d.trend, 3, "trend-wait"));
            root.SetValue("trend_compile_svg", make_svg(d.trend, 4, "trend-compile"));
            root.SetValue("trend_sample_count", std::to_string(d.trend.size()));
            if (d.trend.empty())
                root.ShowSection("no_trend");

            auto add_dist = [&](const std::vector<MetricsDistItem> &items, const std::string &section,
                                const std::string &empty_section) {
                if (items.empty())
                {
                    root.ShowSection(empty_section);
                    return;
                }
                for (size_t i = 0; i < items.size(); i++)
                {
                    ctemplate::TemplateDictionary *sub = root.AddSectionDictionary(section);
                    std::string label = items[i].label.empty() ? items[i].key : items[i].label;
                    if (section == "dist_language")
                        label = LanguageName(label);
                    sub->SetValue("label", HtmlEscape(label));
                    sub->SetValue("count", std::to_string(items[i].count));
                    sub->SetValue("pct", std::to_string(items[i].pct));
                }
            };
            add_dist(d.dist_language, "dist_language", "no_dist_language");
            add_dist(d.dist_mode, "dist_mode", "no_dist_mode");
            add_dist(d.dist_verdict, "dist_verdict", "no_dist_verdict");
            add_dist(d.dist_termination, "dist_termination", "no_dist_termination");

            if (d.failures.empty())
                root.ShowSection("no_failures");
            for (size_t i = 0; i < d.failures.size(); i++)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("failures");
                sub->SetValue("time", HtmlEscape(d.failures[i].time));
                sub->SetValue("attempt", std::to_string(d.failures[i].attempt));
                sub->SetValue("machine", HtmlEscape(d.failures[i].machine));
                sub->SetValue("code", HtmlEscape(d.failures[i].code));
                sub->SetValue("detail", HtmlEscape(d.failures[i].detail));
                if (d.failures[i].submission_id > 0)
                {
                    sub->SetValue("submission_url", "/submission/" + std::to_string(d.failures[i].submission_id));
                    sub->SetValue("submission_text", std::to_string(d.failures[i].submission_id));
                }
                else
                {
                    sub->SetValue("submission_url", "#");
                    sub->SetValue("submission_text", "—");
                }
            }

            for (size_t i = 0; i < d.alerts.size(); i++)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("alerts");
                sub->SetValue("time", HtmlEscape(d.alerts[i].time));
                sub->SetValue("kind", HtmlEscape(alert_text(d.alerts[i].kind)));
                sub->SetValue("detail", HtmlEscape(d.alerts[i].detail));
            }
            if (d.alerts.empty())
                root.ShowSection("no_alerts");

            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }

        bool AdminExpandHtml(const std::string &title, const std::string &hint,
                             const AdminHomeStats &stats, std::string *html)
        {
            std::string src_html = template_path + "admin.html";
            ctemplate::TemplateDictionary root("admin");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", HtmlEscape(title));
            root.SetValue("hint", HtmlEscape(hint));
            auto num = [](int v) { return v < 0 ? std::string("—") : std::to_string(v); };
            root.SetValue("stat_problems", num(stats.problems));
            root.SetValue("stat_users", num(stats.users));
            root.SetValue("stat_pending", num(stats.pending));
            root.SetValue("stat_reports", num(stats.pending_reports));
            root.SetValue("stat_submissions", num(stats.submissions));
            root.SetValue("stat_machines", stats.total_machines < 0
                                               ? std::string("—")
                                               : (num(stats.online_machines) + " / " + std::to_string(stats.total_machines)));
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }
        // 单次提交详情页
        bool SubmissionExpandHtml(const ns_submission_model::Submission &s, bool is_admin, std::string *html)
        {
            std::string src_html = template_path + "submission.html";
            ctemplate::TemplateDictionary root("submission");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("id", std::to_string(s.id));
            root.SetValue("username", HtmlEscape(s.username));
            root.SetValue("number", s.question_number);
            // S11c：还没判完时库里 verdict 是空的，页面上不能显示成空白胶囊
            const bool judged = (s.state == "done");
            const std::string shown_verdict = judged ? s.verdict : std::string("判题中");
            root.SetValue("verdict", shown_verdict);
            root.SetValue("verdict_class", judged ? ("v-" + s.verdict) : std::string("v-PENDING"));
            root.SetValue("judge_state", judged ? "0" : "1");
            if (!judged)
                root.AddSectionDictionary("judging_banner");
            root.SetValue("status", std::to_string(s.status));
            root.SetValue("language", LanguageName(s.language));
            root.SetValue("limits", std::to_string(s.cpu_limit) + "s / " + MemoryLimitText(s.mem_limit));
            root.SetValue("time_limit_text", std::to_string(s.cpu_limit) + "s");
            root.SetValue("memory_limit_text", MemoryLimitText(s.mem_limit));
            // S9：编译错误/判题机不可用这类没有真正运行过的记录显示成 "—"。
            // 判据用内存而不是耗时：跑过的进程 maxrss 一定大于 0，而很快的程序 CPU 时间可能四舍五入成 0ms。
            root.SetValue("runtime", (s.time_ms > 0 || s.memory_kb > 0)
                                        ? std::to_string(s.time_ms) + " ms / " + MemoryText(s.memory_kb)
                                        : std::string("—"));
            root.SetValue("time", s.create_time);
            root.SetValue("code", HtmlEscape(Printable(s.code)));
            root.SetValue("code_lines", CodeLinesHtml(HtmlEscape(Printable(s.code))));
            root.SetValue("stdout", HtmlEscape(Printable(s.stdout_text)));
            root.SetValue("stderr", HtmlEscape(Printable(s.stderr_text)));
            // 第 46 轮：结论说明与"输出被截断"都要能在详情页看到，
            // 否则"第 3 组未通过"这类关键信息只能回判题时的那一刻去瞄一眼。
            if (!s.reason.empty())
                root.AddSectionDictionary("has_reason")->SetValue("reason", HtmlEscape(s.reason));
            if (s.truncated)
                root.AddSectionDictionary("has_truncated");
            // ctemplate 不支持 {{^section}} 这种取反，空输出只能由 C++ 侧决定显示哪一块
            if (s.stdout_text.empty())
                root.AddSectionDictionary("no_stdout")->SetValue("hint", "程序没有输出任何内容");
            else
                root.AddSectionDictionary("stdout_block");
            if (s.stderr_text.empty())
                root.AddSectionDictionary("no_stderr")->SetValue("hint", "没有错误输出");
            else
                root.AddSectionDictionary("stderr_block");
            // M3-1：管理员看得到"重判"入口；按钮 JS 调 POST /admin/rejudge/submission/{id}。
            // 是否真的有权限由服务端路由再校验一次，这里只控制展示。
            if (is_admin)
                root.AddSectionDictionary("admin_actions");
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }
        void OneExpandHtml(const Question &q, bool logged_in, int status, std::string *html)
        {
            std::string src_html = template_path + "one_question.html";
            ctemplate::TemplateDictionary root("one_question");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("number", q.number);
            root.SetValue("title", q.title);
            root.SetValue("star", q.star);
            // M4-4b：登录且已有记录时在难度旁展示三态；未尝试/匿名不展示
            if (logged_in && status != ns_problem_status_model::kStatusNone)
            {
                ctemplate::TemplateDictionary *st_d = root.AddSectionDictionary("status_badge");
                st_d->SetValue("status_class", ns_problem_status_model::CssClass(status));
                st_d->SetValue("status_text", ns_problem_status_model::Text(status));
            }
            root.SetValue("desc_html", q.desc_html);
            root.SetValue("pre_code", q.hander);
            root.SetValue("pre_code_py", q.header_py);
            if (q.supports_python)
                root.AddSectionDictionary("supports_python");
            root.SetValue("cpu_limit", std::to_string(q.cpu_limit));
            root.SetValue("mem_limit", MemoryLimitText(q.mem_limit));
            root.SetValue("mode_text", q.mode == "acm" ? "ACM 模式" : "函数式");
            // N5：标签（库内是逗号分隔的规范形式），页面上渲染成一排胶囊；
            // 顺便给出标签筛选链接，点一下回题库只看这个标签的题。
            std::vector<std::string> tags;
            StringUtil::SplitString(q.tags, &tags, ",");
            for (size_t i = 0; i < tags.size(); i++)
            {
                std::string t = tags[i];
                while (!t.empty() && (t[0] == ' ' || t[0] == '\t'))
                    t.erase(t.begin());
                while (!t.empty() && (t[t.size() - 1] == ' ' || t[t.size() - 1] == '\t'))
                    t.erase(t.size() - 1);
                if (t.empty())
                    continue;
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("tags");
                d->SetValue("name", HtmlEscape(t));
                d->SetValue("href", "/all_questions?tag=" + UrlEncode(t));
            }
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "题目模板渲染失败: " << src_html;
                *html = "<h2>页面渲染失败</h2><p>题目模板有语法错误，请查看服务端日志。</p>";
                return;
            }
            tpl->Expand(html, &root);
        }

        bool AdminMailExpandHtml(const MailStatus &m, const std::string &default_to,
                                 const std::string &result, const std::string &error,
                                 std::string *html)
        {
            std::string src_html = template_path + "admin_mail.html";
            ctemplate::TemplateDictionary root("admin_mail");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", "邮件自检");
            root.SetValue("backend", HtmlEscape(m.backend));
            root.SetValue("url", HtmlEscape(m.url.empty() ? "(未配置)" : m.url));
            root.SetValue("from", HtmlEscape(m.from));
            root.SetValue("base_url", HtmlEscape(m.base_url));
            root.SetValue("pending", std::to_string(m.pending));
            root.SetValue("sent", std::to_string(m.sent));
            root.SetValue("retried", std::to_string(m.retried));
            root.SetValue("failed", std::to_string(m.failed));
            root.SetValue("last_error", HtmlEscape(m.last_error));
            root.SetValue("last_error_to", HtmlEscape(m.last_error_to));
            root.SetValue("last_error_at", HtmlEscape(m.last_error_at));
            if (!m.last_error.empty())
                root.AddSectionDictionary("has_last_failure");
            root.SetValue("default_to", HtmlEscape(default_to));
            if (m.backend == "log")
                root.AddSectionDictionary("is_log");
            if (!result.empty())
            {
                root.SetValue("result", HtmlEscape(result));
                root.AddSectionDictionary("has_result");
            }
            if (!error.empty())
            {
                root.SetValue("error", HtmlEscape(error));
                root.AddSectionDictionary("has_error");
            }
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }
    };
}
