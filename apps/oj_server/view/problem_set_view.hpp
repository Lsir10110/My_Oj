#pragma once
// 题单（M4-2）视图：公开列表/详情 + 管理端列表/表单/条目维护。
// 所有用户可控字段先 HtmlEscape；模板在 assets/templates/ 下，进程启动后改动需重启。
#include <ctemplate/template.h>
#include <string>
#include <vector>
#include "problem_set_model.hpp"
#include "problem_status_model.hpp"
#include "oj_view.hpp"
#include "common_view.hpp"
#include "../../../libs/common/Log.hpp"

namespace ns_problem_set_view
{
    using namespace ns_problem_set_model;
    using namespace ns_log;

    class ProblemSetView
    {
    public:
        // 公开题单列表
        bool SetsExpandHtml(const std::vector<ProblemSet> &rows, bool logged_in,
                            const std::map<uint64_t, int> &solved, std::string *html)
        {
            ctemplate::TemplateDictionary root("problem_sets");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("logged_in_hint", logged_in ? "" : "登录后可以看到每道题的完成标记。");
            for (const auto &s : rows)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("set_list");
                sub->SetValue("id", std::to_string(s.id));
                sub->SetValue("title", ns_view::HtmlEscape(s.title));
                sub->SetValue("description", ns_view::HtmlEscape(s.description));
                sub->SetValue("count", std::to_string(s.item_count));
                sub->SetValue("updated", ns_view::HtmlEscape(s.update_time));
                if (logged_in)
                {
                    std::map<uint64_t, int>::const_iterator it = solved.find(s.id);
                    const int done = (it == solved.end()) ? 0 : it->second;
                    sub->SetValue("done_count", std::to_string(done));
                    sub->AddSectionDictionary("has_progress");
                }
                else
                {
                    sub->AddSectionDictionary("anonymous");
                }
            }
            if (rows.empty())
                root.AddSectionDictionary("empty_list");
            return Expand("problem_sets.html", &root, html);
        }

        // 公开题单详情（solved 是当前用户已 AC 的题号，未登录时为空）
        bool SetDetailExpandHtml(const ProblemSet &s, const std::vector<SetItem> &items, bool logged_in,
                                 const std::map<std::string, int> &statuses, std::string *html)
        {
            ctemplate::TemplateDictionary root("problem_set_detail");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("title", ns_view::HtmlEscape(s.title));
            root.SetValue("description", ns_view::HtmlEscape(s.description));
            root.SetValue("count", std::to_string(items.size()));
            root.SetValue("updated", ns_view::HtmlEscape(s.update_time));
            if (logged_in)
            {
                // 完成度只算 AC（与"已完成 X/Y"口径一致）
                int done = 0;
                for (const auto &it : items)
                {
                    std::map<std::string, int>::const_iterator st = statuses.find(std::to_string(it.number));
                    if (st != statuses.end() && st->second == ns_problem_status_model::kStatusPass)
                        ++done;
                }
                root.SetValue("solved", std::to_string(done));
                root.SetValue("total", std::to_string(items.size()));
                root.SetValue("percent", std::to_string(items.empty() ? 0 : done * 100 / static_cast<int>(items.size())));
                root.AddSectionDictionary("logged_in");
            }
            else
            {
                root.AddSectionDictionary("anonymous");
            }
            for (const auto &it : items)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("item_list");
                sub->SetValue("number", std::to_string(it.number));
                sub->SetValue("title", ns_view::HtmlEscape(it.title.empty() ? "（题目已删除）" : it.title));
                sub->SetValue("star", ns_view::HtmlEscape(it.star));
                if (it.status != 0)
                {
                    sub->AddSectionDictionary("offline");
                }
                else
                {
                    sub->AddSectionDictionary("online");
                    if (logged_in)
                    {
                        std::map<std::string, int>::const_iterator st =
                            statuses.find(std::to_string(it.number));
                        const int sval = (st == statuses.end()) ? ns_problem_status_model::kStatusNone
                                                                : st->second;
                        if (sval == ns_problem_status_model::kStatusNone)
                        {
                            sub->AddSectionDictionary("status_none");
                        }
                        else
                        {
                            ctemplate::TemplateDictionary *st_d = sub->AddSectionDictionary("status_known");
                            st_d->SetValue("status_class", ns_problem_status_model::CssClass(sval));
                            st_d->SetValue("status_text", ns_problem_status_model::Text(sval));
                        }
                    }
                    else
                    {
                        sub->AddSectionDictionary("status_anon");
                    }
                }
            }
            return Expand("problem_set_detail.html", &root, html);
        }

        // 管理端列表
        bool AdminListExpandHtml(const std::vector<ProblemSet> &rows, const std::string &keyword,
                                 int page, int max_page, int total, std::string *html)
        {
            ctemplate::TemplateDictionary root("admin_problem_sets");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("keyword", ns_view::HtmlEscape(keyword));
            root.SetValue("total", std::to_string(total));
            std::string params;
            if (!keyword.empty())
                params += "q=" + ns_view::View::UrlEncode(keyword) + "&";
            root.SetValue("pager_html", ns_view::View::PagerHtml("/admin/problem_sets", params, page, max_page));
            for (const auto &s : rows)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("set_list");
                sub->SetValue("id", std::to_string(s.id));
                sub->SetValue("title", ns_view::HtmlEscape(s.title));
                sub->SetValue("description", ns_view::HtmlEscape(s.description));
                sub->SetValue("count", std::to_string(s.item_count));
                sub->SetValue("updated", ns_view::HtmlEscape(s.update_time));
                sub->SetValue("public_text", s.is_public ? "公开" : "私有");
                if (s.is_public)
                    sub->AddSectionDictionary("is_public");
                else
                    sub->AddSectionDictionary("is_private");
            }
            if (rows.empty())
                root.AddSectionDictionary("empty_list");
            return Expand("admin_problem_sets.html", &root, html);
        }

        // 管理端新建/编辑表单
        bool AdminFormExpandHtml(const ProblemSet &s, bool is_edit, const std::string &error, std::string *html)
        {
            ctemplate::TemplateDictionary root("admin_problem_set_form");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("head_title", is_edit ? "编辑题单" : "新建题单");
            root.SetValue("title_value", ns_view::HtmlEscape(s.title));
            root.SetValue("description_value", ns_view::HtmlEscape(s.description));
            root.SetValue("form_action", is_edit ? ("/admin/problem_sets/" + std::to_string(s.id) + "/update")
                                                 : std::string("/admin/problem_sets/create"));
            if (!error.empty())
            {
                root.SetValue("error", ns_view::HtmlEscape(error));
                root.AddSectionDictionary("has_error");
            }
            if (!is_edit || s.is_public)
                root.AddSectionDictionary("public_checked");
            else
                root.AddSectionDictionary("private_checked");
            if (is_edit)
            {
                root.AddSectionDictionary("is_edit");
                root.SetValue("id", std::to_string(s.id));
                root.SetValue("items_url", "/admin/problem_sets/" + std::to_string(s.id) + "/items");
            }
            return Expand("admin_problem_set_form.html", &root, html);
        }

        // 管理端条目维护
        bool AdminItemsExpandHtml(const ProblemSet &s, const std::vector<SetItem> &items,
                                  const std::string &error, std::string *html)
        {
            ctemplate::TemplateDictionary root("admin_problem_set_items");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            if (!error.empty())
            {
                root.SetValue("error", ns_view::HtmlEscape(error));
                root.AddSectionDictionary("has_error");
            }
            root.SetValue("id", std::to_string(s.id));
            root.SetValue("title", ns_view::HtmlEscape(s.title));
            root.SetValue("description", ns_view::HtmlEscape(s.description));
            root.SetValue("count", std::to_string(items.size()));
            root.SetValue("public_text", s.is_public ? "公开" : "私有");
            int pos = 0;
            for (const auto &it : items)
            {
                ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("item_list");
                sub->SetValue("number", std::to_string(it.number));
                sub->SetValue("position", std::to_string(++pos));
                sub->SetValue("title", ns_view::HtmlEscape(it.title.empty() ? "（题目已删除）" : it.title));
                sub->SetValue("star", ns_view::HtmlEscape(it.star));
                if (it.status != 0)
                    sub->AddSectionDictionary("offline");
            }
            if (items.empty())
                root.AddSectionDictionary("empty_list");
            return Expand("admin_problem_set_items.html", &root, html);
        }

    private:
        static const std::string &TemplatePath()
        {
            static const std::string path = "./assets/templates/";
            return path;
        }

        static bool Expand(const std::string &file, ctemplate::TemplateDictionary *root, std::string *html)
        {
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(TemplatePath() + file, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << file << "\n";
                return false;
            }
            tpl->Expand(html, root);
            return true;
        }
    };
}
