#pragma once
// M4-1：用户主页视图（hero + 统计卡 + 最近提交；热力图在 M4-1b 加入）。
// 只接收 model 的只读结构体，不访问数据库/不依赖 control。
#include <string>
#include <vector>
#include <ctemplate/template.h>
#include "../../../libs/common/Log.hpp"
#include "submission_model.hpp"
#include "user_model.hpp"
#include "oj_view.hpp"      // HtmlEscape / template_path
#include "common_view.hpp"  // NavHtml

namespace ns_view
{
    class UserHomeView
    {
    public:
        bool UserHomeExpandHtml(const ns_user_model::User &u,
                                const ns_submission_model::UserHomeStats &stats,
                                const std::vector<ns_submission_model::UserRecentRow> &recent,
                                std::string *html)
        {
            const std::string src_html = template_path + "user_home.html";
            ctemplate::TemplateDictionary root("user_home");
            root.SetValue("NAV", NavHtml());
            root.SetValue("username", HtmlEscape(u.username));
            root.SetValue("role_text", u.role == 1 ? "管理员" : "普通用户");
            root.SetValue("joined", u.create_time.size() >= 10 ? u.create_time.substr(0, 10)
                                                               : u.create_time);
            root.SetValue("total", std::to_string(stats.total));
            root.SetValue("solved", std::to_string(stats.solved));
            root.SetValue("attempted", std::to_string(stats.attempted));
            root.SetValue("ac", std::to_string(stats.ac));
            if (stats.attempted > 0)
            {
                // 题维度通过率，四舍五入到整数百分比
                const unsigned long long pct =
                    (stats.solved * 100 + stats.attempted / 2) / stats.attempted;
                root.SetValue("pass_rate", std::to_string(pct) + "%");
            }
            else
            {
                root.SetValue("pass_rate", "—");
            }

            if (!recent.empty())
            {
                root.AddSectionDictionary("has_recent");
                root.AddSectionDictionary("has_last_submit")->SetValue("last_submit", recent.front().create_time);
                for (const auto &r : recent)
                {
                    ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("recent_list");
                    sub->SetValue("id", std::to_string(r.id));
                    sub->SetValue("number", HtmlEscape(r.question_number));
                    const bool judged = (r.state == "done");
                    sub->SetValue("verdict", judged ? HtmlEscape(r.verdict) : std::string("判题中"));
                    sub->SetValue("verdict_class", judged ? ("v-" + r.verdict) : std::string("v-PENDING"));
                    sub->SetValue("runtime", (r.time_ms > 0 || r.memory_kb > 0)
                                                 ? std::to_string(r.time_ms) + " ms / " +
                                                       std::to_string(r.memory_kb) + " KB"
                                                 : std::string("—"));
                    sub->SetValue("time", HtmlEscape(r.create_time));
                    if (!r.title.empty())
                    {
                        sub->AddSectionDictionary("has_title")->SetValue("title", HtmlEscape(r.title));
                    }
                    else
                    {
                        sub->AddSectionDictionary("no_title");
                    }
                }
            }
            else
            {
                root.AddSectionDictionary("empty_recent");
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
} // namespace ns_view
