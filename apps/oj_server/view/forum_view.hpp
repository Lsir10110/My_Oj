#pragma once
// 论坛视图：首页、版块列表、题目讨论列表、帖子详情、发帖/编辑表单。
// 所有用户可控字段先 HtmlEscape；Markdown 正文交给 markdown.hpp 渲染。
#include <ctemplate/template.h>
#include <string>
#include <vector>
#include "forum_model.hpp"
#include "oj_view.hpp"
#include "markdown.hpp"
#include "../../../libs/common/Log.hpp"
#include "common_view.hpp"

using namespace ns_log;

namespace ns_forum_view
{
    using namespace ns_forum_model;

    // 列表页的"能不能发帖"状态：由控制层按登录态/邮箱验证/版块权限算好
    struct ListOptions
    {
        bool can_post = false;
        bool can_solution = false;
        std::string new_url;
        std::string solution_url;
    };

    // 帖子详情页的浏览者状态
    struct PostOptions
    {
        bool logged_in = false;
        bool verified = false;
        bool can_reply = false;
        bool can_edit = false;
        bool can_moderate = false;
        bool can_accept = false;
        bool can_report = false;       // 登录且不是作者：可以举报这篇主题
        bool has_actions = false;      // 是否渲染标题右上角的操作区（编辑/删除/举报）
        bool reported = false;         // 刚提交过举报，显示成功提示
        std::string report_error;      // 举报失败原因（重复/自身/超长等）
        uint64_t viewer_id = 0;
        bool deleted = false;
        std::string login_url;
        std::string write_hint;
        std::string reply_error;
        std::string reply_draft;
    };

    // 发帖/编辑表单的数据
    struct PostForm
    {
        bool edit = false;
        bool solution_locked = false;
        uint64_t post_id = 0;
        std::string board_slug;
        std::string board_name;
        std::string question_number;
        std::string question_title;
        std::string kind;
        std::string title;
        std::string body;
        std::string error;
        std::string cancel_url;
    };

    class ForumView
    {
    public:
        bool Index(const std::vector<Board> &boards,
                   const std::vector<PostRow> &latest,
                   const std::vector<PostRow> &hot,
                   std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_index");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("board_count", std::to_string(boards.size()));
            for (const auto &b : boards)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("boards");
                d->SetValue("slug", ns_view::HtmlEscape(b.slug));
                d->SetValue("name", ns_view::HtmlEscape(b.name));
                d->SetValue("description", ns_view::HtmlEscape(b.description));
                d->SetValue("post_count", std::to_string(b.post_count));
                d->SetValue("board_icon", b.slug == "notice" ? "megaphone" : (b.slug == "help" ? "help-circle" : (b.slug == "chat" ? "chat" : "message")));
            }
            if (boards.empty())
                root.AddSectionDictionary("no_boards");
            AddPostList(&root, "latest", latest);
            AddPostList(&root, "hot", hot);
            if (latest.empty())
                root.AddSectionDictionary("no_latest");
            if (hot.empty())
                root.AddSectionDictionary("no_hot");
            return Render("forum_index.html", &root, html);
        }

        bool BoardPage(const Board &board, const std::vector<PostRow> &posts,
                       const std::string &sort, int page, int max_page, int total,
                       const ListOptions &opts, std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_board");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("name", ns_view::HtmlEscape(board.name));
            root.SetValue("slug", ns_view::HtmlEscape(board.slug));
            root.SetValue("description", ns_view::HtmlEscape(board.description));
            root.SetValue("total", std::to_string(total));
            root.SetValue("sort_latest_class", sort == "hot" ? "forum-tab" : "forum-tab active");
            root.SetValue("sort_hot_class", sort == "hot" ? "forum-tab active" : "forum-tab");
            root.SetValue("pager_html",
                          ns_view::View::PagerHtml("/forum/b/" + board.slug, "sort=" + sort + "&",
                                                   page, max_page));
            if (opts.can_post)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("can_post");
                d->SetValue("new_url", ns_view::HtmlEscape(opts.new_url));
            }
            AddPostList(&root, "posts", posts);
            if (posts.empty())
                root.AddSectionDictionary("empty");
            return Render("forum_board.html", &root, html);
        }

        bool ProblemPage(const std::string &number, const std::string &title,
                         const std::vector<PostRow> &posts,
                         const std::string &sort, const std::string &kind,
                         int page, int max_page, int total,
                         const ListOptions &opts, std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_problem");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("number", ns_view::HtmlEscape(number));
            root.SetValue("title", ns_view::HtmlEscape(title));
            root.SetValue("total", std::to_string(total));
            root.SetValue("sort_value", sort);
            root.SetValue("kind_value", kind);
            root.SetValue("sort_latest_class", sort == "hot" ? "forum-tab" : "forum-tab active");
            root.SetValue("sort_hot_class", sort == "hot" ? "forum-tab active" : "forum-tab");
            root.SetValue("kind_all_class", kind == "solution" ? "forum-tab" : "forum-tab active");
            root.SetValue("kind_solution_class", kind == "solution" ? "forum-tab active" : "forum-tab");
            std::string params = "sort=" + sort + "&kind=" + kind + "&";
            root.SetValue("pager_html",
                          ns_view::View::PagerHtml("/forum/q/" + number, params, page, max_page));
            if (opts.can_post)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("can_post");
                d->SetValue("new_url", ns_view::HtmlEscape(opts.new_url));
            }
            if (opts.can_solution)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("can_solution");
                d->SetValue("solution_url", ns_view::HtmlEscape(opts.solution_url));
            }
            AddPostList(&root, "posts", posts);
            if (posts.empty())
                root.AddSectionDictionary("empty");
            return Render("forum_problem.html", &root, html);
        }

        bool PostPage(const PostDetail &post, const std::vector<ReplyRow> &replies,
                      const std::string &question_title,
                      int page, int max_page, int total,
                      const PostOptions &opts, std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_post");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("id", std::to_string(post.id));
            root.SetValue("title", ns_view::HtmlEscape(post.title));
            root.SetValue("author", ns_view::HtmlEscape(post.author_name));
            root.SetValue("author_url", "/user/" + ns_view::HtmlEscape(post.author_name));
            root.SetValue("create_time", ns_view::HtmlEscape(post.create_time));
            root.SetValue("last_active_time", ns_view::HtmlEscape(post.last_active_time));
            root.SetValue("reply_count", std::to_string(post.reply_count));
            root.SetValue("like_count", std::to_string(post.like_count));
            root.SetValue("view_count", std::to_string(post.view_count));
            root.SetValue("body_html", ns_markdown::Renderer::ToHtml(post.body));
            root.SetValue("post_liked_attr", post.liked ? "true" : "false");
            root.SetValue("post_like_disabled", post.status == 0 ? "" : " disabled");
            if (post.liked)
                root.AddSectionDictionary("post_liked");
            if (post.status == 0)
                root.AddSectionDictionary("post_likeable");
            root.SetValue("reply_total", std::to_string(total));
            root.SetValue("login_url", ns_view::HtmlEscape(opts.login_url));
            root.SetValue("reply_draft", ns_view::HtmlEscape(opts.reply_draft));
            root.SetValue("pager_html",
                          ns_view::View::PagerHtml("/forum/p/" + std::to_string(post.id), "", page, max_page));
            root.SetValue("report_login_url", ns_view::HtmlEscape("/login.html?next=/forum/p/" + std::to_string(post.id)));

            if (post.kind == 1)
                root.AddSectionDictionary("badge_solution");
            if (post.is_pinned)
                root.AddSectionDictionary("badge_pinned");
            if (post.is_featured)
                root.AddSectionDictionary("badge_featured");
            if (opts.deleted)
                root.AddSectionDictionary("deleted");
            if (opts.can_edit)
                root.AddSectionDictionary("can_edit");
            if (opts.can_report)
                root.AddSectionDictionary("can_report");
            if (opts.has_actions)
                root.AddSectionDictionary("has_actions");
            if (opts.reported)
                root.AddSectionDictionary("reported");
            if (!opts.report_error.empty())
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("report_error");
                d->SetValue("report_error", ns_view::HtmlEscape(opts.report_error));
            }
            if (opts.can_reply)
                root.AddSectionDictionary("can_reply");
            else if (opts.deleted)
            {
                // 已删除的主题顶部已有提示，不再叠加"去登录/验证邮箱"
            }
            else if (!opts.logged_in)
                root.AddSectionDictionary("need_login");
            else
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("write_blocked");
                d->SetValue("write_hint", ns_view::HtmlEscape(opts.write_hint));
            }
            if (!opts.reply_error.empty())
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("reply_error");
                d->SetValue("reply_error", ns_view::HtmlEscape(opts.reply_error));
            }

            if (!post.board_slug.empty())
            {
                ctemplate::TemplateDictionary *ctx = root.AddSectionDictionary("board_ctx");
                ctx->SetValue("name", ns_view::HtmlEscape(post.board_name));
                ctx->SetValue("slug", ns_view::HtmlEscape(post.board_slug));
            }
            else if (!post.question_number.empty())
            {
                ctemplate::TemplateDictionary *ctx = root.AddSectionDictionary("question_ctx");
                ctx->SetValue("number", ns_view::HtmlEscape(post.question_number));
                ctx->SetValue("question_title", ns_view::HtmlEscape(question_title));
            }

            int floor = 1;
            for (const auto &r : replies)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("replies");
                d->SetValue("id", std::to_string(r.id));
                d->SetValue("floor", std::to_string((page - 1) * 20 + floor));
                d->SetValue("author", ns_view::HtmlEscape(r.author_name));
                d->SetValue("author_url", "/user/" + ns_view::HtmlEscape(r.author_name));
                d->SetValue("create_time", ns_view::HtmlEscape(r.create_time));
                d->SetValue("like_count", std::to_string(r.like_count));
                d->SetValue("liked_attr", r.liked ? "true" : "false");
                if (r.liked)
                    d->AddSectionDictionary("liked");
                d->SetValue("body_html", ns_markdown::Renderer::ToHtml(r.body));
                if (opts.logged_in && (opts.can_moderate || opts.viewer_id == r.author_id))
                    d->AddSectionDictionary("can_delete");
                if (opts.logged_in && opts.viewer_id != r.author_id)
                    d->AddSectionDictionary("can_report");
                if (opts.can_accept && r.id != post.accepted_reply_id)
                {
                    d->AddSectionDictionary("can_accept");
                    d->SetValue("post_id", std::to_string(post.id));
                    d->SetValue("accept_label", post.accepted_reply_id != 0 ? "改为采纳" : "采纳");
                }
                if (post.accepted_reply_id != 0 && post.accepted_reply_id == r.id)
                    d->AddSectionDictionary("accepted");
                ++floor;
            }
            if (replies.empty())
                root.AddSectionDictionary("no_replies");
            return Render("forum_post.html", &root, html);
        }

        // F3：我的主题 / 我的回复
        bool MinePage(const std::string &tab, const std::vector<PostRow> &posts,
                      const std::vector<MineReply> &replies, int page, int max_page,
                      int total, std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_mine");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            const bool reply_tab = (tab == "replies");
            root.SetValue("total", std::to_string(total));
            if (reply_tab)
                root.AddSectionDictionary("tab_replies_active");
            else
                root.AddSectionDictionary("tab_posts_active");
            root.SetValue("tab_posts_class", reply_tab ? "forum-tab" : "forum-tab active");
            root.SetValue("tab_replies_class", reply_tab ? "forum-tab active" : "forum-tab");
            root.SetValue("pager_html", ns_view::View::PagerHtml(
                                            "/forum/mine",
                                            std::string("tab=") + (reply_tab ? "replies" : "posts") + "&",
                                            page, max_page));

            if (reply_tab)
            {
                for (const auto &r : replies)
                {
                    ctemplate::TemplateDictionary *d = root.AddSectionDictionary("mine_replies");
                    d->SetValue("id", std::to_string(r.id));
                    d->SetValue("post_id", std::to_string(r.post_id));
                    d->SetValue("post_title", ns_view::HtmlEscape(r.post_title));
                    d->SetValue("excerpt", ns_view::HtmlEscape(Excerpt(r.body, 160)));
                    d->SetValue("like_count", std::to_string(r.like_count));
                    d->SetValue("create_time", ns_view::HtmlEscape(r.create_time));
                }
                if (replies.empty())
                    root.AddSectionDictionary("no_replies");
            }
            else
            {
                AddPostList(&root, "mine_posts", posts);
                if (posts.empty())
                    root.AddSectionDictionary("no_posts");
            }
            return Render("forum_mine.html", &root, html);
        }

        // F4：论坛搜索结果
        bool SearchPage(const std::string &keyword, const std::vector<PostRow> &posts,
                        int page, int max_page, int total, std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_search");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("keyword", ns_view::HtmlEscape(keyword));
            root.SetValue("total", std::to_string(total));
            root.SetValue("pager_html", ns_view::View::PagerHtml(
                "/forum/search", "q=" + UrlEncode(keyword) + "&", page, max_page));
            if (!keyword.empty())
                root.AddSectionDictionary("has_keyword");
            if (keyword.empty())
                root.AddSectionDictionary("empty_keyword");
            else if (posts.empty())
                root.AddSectionDictionary("no_result");
            else
                AddPostList(&root, "posts", posts);
            return Render("forum_search.html", &root, html);
        }

        // URL 编码（分页参数里的关键词）
        static std::string UrlEncode(const std::string &in)
        {
            static const char *hex = "0123456789ABCDEF";
            std::string out;
            for (unsigned char c : in)
            {
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
                    out.push_back(static_cast<char>(c));
                else
                {
                    out.push_back('%');
                    out.push_back(hex[c >> 4]);
                    out.push_back(hex[c & 0x0f]);
                }
            }
            return out;
        }

        bool FormPage(const PostForm &form, std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_form");
            root.SetValue("NAV", ns_view::ArenaNavHtml());
            root.SetValue("FOOT", ns_view::ArenaFootHtml());
            root.SetValue("post_id", std::to_string(form.post_id));
            root.SetValue("title_value", ns_view::HtmlEscape(form.title));
            root.SetValue("body_value", ns_view::HtmlEscape(form.body));
            root.SetValue("kind_value", ns_view::HtmlEscape(form.kind));
            root.SetValue("cancel_url", ns_view::HtmlEscape(form.cancel_url));
            root.SetValue("heading", form.edit ? "编辑主题" : "发布主题");
            root.SetValue("submit_text", form.edit ? "保存修改" : "发布主题");
            root.SetValue("board_value", ns_view::HtmlEscape(form.board_slug));
            root.SetValue("question_value", ns_view::HtmlEscape(form.question_number));
            root.SetValue("action", form.edit ? "/forum/p/" + std::to_string(form.post_id) + "/edit"
                                              : "/forum/posts");
            if (form.edit)
                root.AddSectionDictionary("edit");
            if (form.solution_locked)
                root.AddSectionDictionary("locked");
            if (!form.error.empty())
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("error");
                d->SetValue("error", ns_view::HtmlEscape(form.error));
            }
            if (!form.board_slug.empty())
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("board_ctx");
                d->SetValue("slug", ns_view::HtmlEscape(form.board_slug));
                d->SetValue("name", ns_view::HtmlEscape(form.board_name));
                (void)d;
            }
            else
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("question_ctx");
                d->SetValue("number", ns_view::HtmlEscape(form.question_number));
                d->SetValue("question_title", ns_view::HtmlEscape(form.question_title));
                (void)d;
            }
            return Render("forum_form.html", &root, html);
        }

    private:
        // 截断到不超过 limit 字节，且不切断 UTF-8 字符
        static std::string Excerpt(const std::string &s, size_t limit)
        {
            if (s.size() <= limit)
                return s;
            size_t n = limit;
            while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
                --n;
            std::string out = s.substr(0, n);
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' '))
                out.pop_back();
            return out + "…";
        }

        void AddPostList(ctemplate::TemplateDictionary *root, const std::string &section,
                         const std::vector<PostRow> &posts)
        {
            for (const auto &p : posts)
            {
                ctemplate::TemplateDictionary *d = root->AddSectionDictionary(section);
                d->SetValue("id", std::to_string(p.id));
                d->SetValue("title", ns_view::HtmlEscape(p.title));
                d->SetValue("author", ns_view::HtmlEscape(p.author_name));
                d->SetValue("author_url", "/user/" + ns_view::HtmlEscape(p.author_name));
                d->SetValue("reply_count", std::to_string(p.reply_count));
                d->SetValue("like_count", std::to_string(p.like_count));
                d->SetValue("view_count", std::to_string(p.view_count));
                d->SetValue("last_active_time", ns_view::HtmlEscape(p.last_active_time));
                d->SetValue("create_time", ns_view::HtmlEscape(p.create_time));
                if (!p.board_slug.empty())
                {
                    d->SetValue("ctx", ns_view::HtmlEscape(p.board_name));
                    d->SetValue("ctx_url", "/forum/b/" + ns_view::HtmlEscape(p.board_slug));
                }
                else
                {
                    d->SetValue("ctx", "题目 #" + ns_view::HtmlEscape(p.question_number) + " 讨论");
                    d->SetValue("ctx_url", "/forum/q/" + ns_view::HtmlEscape(p.question_number));
                }
                if (p.is_pinned)
                    d->AddSectionDictionary("pinned");
                if (p.is_featured)
                    d->AddSectionDictionary("featured");
                if (p.kind == 1)
                    d->AddSectionDictionary("solution");
                if (p.has_accepted)
                    d->AddSectionDictionary("accepted");
            }
        }

        bool Render(const std::string &file, ctemplate::TemplateDictionary *dict, std::string *html)
        {
            const std::string path = ns_view::template_path + file;
            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(path, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "论坛模板加载失败：" << path << "\n";
                return false;
            }
            return tpl->Expand(html, dict);
        }
    };
}
