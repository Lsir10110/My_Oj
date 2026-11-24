#pragma once
// 论坛视图（F1 只读）：首页、版块列表、题目讨论列表、帖子详情。
// 所有用户可控字段先 HtmlEscape；Markdown 正文交给 markdown.hpp 渲染。
#include <ctemplate/template.h>
#include <string>
#include <vector>
#include "forum_model.hpp"
#include "oj_view.hpp"
#include "markdown.hpp"
#include "../comm/Log.hpp"

using namespace ns_log;

namespace ns_forum_view
{
    using namespace ns_forum_model;

    class ForumView
    {
    public:
        bool Index(const std::vector<Board> &boards,
                   const std::vector<PostRow> &latest,
                   const std::vector<PostRow> &hot,
                   std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_index");
            root.SetValue("board_count", std::to_string(boards.size()));
            for (const auto &b : boards)
            {
                ctemplate::TemplateDictionary *d = root.AddSectionDictionary("boards");
                d->SetValue("slug", ns_view::HtmlEscape(b.slug));
                d->SetValue("name", ns_view::HtmlEscape(b.name));
                d->SetValue("description", ns_view::HtmlEscape(b.description));
                d->SetValue("post_count", std::to_string(b.post_count));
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
                       std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_board");
            root.SetValue("name", ns_view::HtmlEscape(board.name));
            root.SetValue("slug", ns_view::HtmlEscape(board.slug));
            root.SetValue("description", ns_view::HtmlEscape(board.description));
            root.SetValue("total", std::to_string(total));
            root.SetValue("sort_latest_class", sort == "hot" ? "forum-tab" : "forum-tab active");
            root.SetValue("sort_hot_class", sort == "hot" ? "forum-tab active" : "forum-tab");
            root.SetValue("pager_html",
                          ns_view::View::PagerHtml("/forum/b/" + board.slug, "sort=" + sort + "&",
                                                   page, max_page));
            AddPostList(&root, "posts", posts);
            if (posts.empty())
                root.AddSectionDictionary("empty");
            return Render("forum_board.html", &root, html);
        }

        bool ProblemPage(const std::string &number, const std::string &title,
                         const std::vector<PostRow> &posts,
                         const std::string &sort, const std::string &kind,
                         int page, int max_page, int total, std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_problem");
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
            AddPostList(&root, "posts", posts);
            if (posts.empty())
                root.AddSectionDictionary("empty");
            return Render("forum_problem.html", &root, html);
        }

        bool PostPage(const PostDetail &post, const std::vector<ReplyRow> &replies,
                      const std::string &question_title,
                      int page, int max_page, int total, std::string *html)
        {
            ctemplate::TemplateDictionary root("forum_post");
            root.SetValue("id", std::to_string(post.id));
            root.SetValue("title", ns_view::HtmlEscape(post.title));
            root.SetValue("author", ns_view::HtmlEscape(post.author_name));
            root.SetValue("create_time", ns_view::HtmlEscape(post.create_time));
            root.SetValue("last_active_time", ns_view::HtmlEscape(post.last_active_time));
            root.SetValue("reply_count", std::to_string(post.reply_count));
            root.SetValue("like_count", std::to_string(post.like_count));
            root.SetValue("view_count", std::to_string(post.view_count));
            root.SetValue("body_html", ns_markdown::Renderer::ToHtml(post.body));
            root.SetValue("reply_total", std::to_string(total));
            root.SetValue("pager_html",
                          ns_view::View::PagerHtml("/forum/p/" + std::to_string(post.id), "", page, max_page));

            if (post.kind == 1)
                root.AddSectionDictionary("badge_solution");
            if (post.is_pinned)
                root.AddSectionDictionary("badge_pinned");
            if (post.is_featured)
                root.AddSectionDictionary("badge_featured");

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
                d->SetValue("floor", std::to_string((page - 1) * 20 + floor));
                d->SetValue("author", ns_view::HtmlEscape(r.author_name));
                d->SetValue("create_time", ns_view::HtmlEscape(r.create_time));
                d->SetValue("like_count", std::to_string(r.like_count));
                d->SetValue("body_html", ns_markdown::Renderer::ToHtml(r.body));
                if (post.accepted_reply_id != 0 && post.accepted_reply_id == r.id)
                    d->AddSectionDictionary("accepted");
                ++floor;
            }
            if (replies.empty())
                root.AddSectionDictionary("no_replies");
            return Render("forum_post.html", &root, html);
        }

    private:
        void AddPostList(ctemplate::TemplateDictionary *root, const std::string &section,
                         const std::vector<PostRow> &posts)
        {
            for (const auto &p : posts)
            {
                ctemplate::TemplateDictionary *d = root->AddSectionDictionary(section);
                d->SetValue("id", std::to_string(p.id));
                d->SetValue("title", ns_view::HtmlEscape(p.title));
                d->SetValue("author", ns_view::HtmlEscape(p.author_name));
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
