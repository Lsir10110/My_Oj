#pragma once
// 论坛控制层：参数校验、登录/封禁/邮箱门槛、频率限制、分页夹取与写操作。
// 设计见 docs/forum-design.md §8–§12；F2 开放发帖/回复/编辑/软删除/预览。
#include <string>
#include <vector>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <map>
#include <mutex>
#include <jsoncpp/json/json.h>
#include "forum_model.hpp"
#include "forum_view.hpp"
#include "user_control.hpp"
#include "../../../libs/common/Log.hpp"

namespace ns_forum_control
{
    using namespace ns_forum_model;
    using namespace ns_forum_view;

    class ForumControl
    {
    public:
        static const int kPageSize = 20;

        explicit ForumControl(ns_user_control::UserControl *user_ctrl) : user_ctrl_(user_ctrl) {}

        // ==================== 只读页面 ====================

        bool Index(std::string *html, int *http_code)
        {
            std::vector<Board> boards;
            std::vector<PostRow> latest, hot;
            if (!model_.ListBoards(&boards) ||
                !model_.ListRecent(10, &latest) ||
                !model_.ListHot(10, &hot))
            {
                *http_code = 500;
                return false;
            }
            if (!view_.Index(boards, latest, hot, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        bool BoardPage(const std::string &slug, int page, const std::string &sort,
                       const std::string &cookie, std::string *html, int *http_code)
        {
            if (!ValidSlug(slug))
            {
                *http_code = 404;
                return false;
            }
            Board board;
            if (!model_.GetBoardBySlug(slug, &board))
            {
                *http_code = 404;
                return false;
            }
            const std::string s = (sort == "hot") ? "hot" : "latest";
            int total = 0;
            std::vector<PostRow> posts;
            if (!model_.ListPosts(board.id, "", "", s, ClampPage(page), kPageSize, &posts, &total))
            {
                *http_code = 500;
                return false;
            }
            const int max_page = MaxPage(total);
            page = ClampPage(page);
            if (page > max_page)
            {
                page = max_page;
                posts.clear();
                if (!model_.ListPosts(board.id, "", "", s, page, kPageSize, &posts, &total))
                {
                    *http_code = 500;
                    return false;
                }
            }
            ListOptions opts;
            ns_user_model::User u;
            bool logged = false;
            LoadViewer(cookie, &u, &logged);
            opts.can_post = logged && CanWrite(u) && board.min_role <= u.role;
            opts.new_url = "/forum/new?board=" + slug;
            if (!view_.BoardPage(board, posts, s, page, max_page, total, opts, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        bool ProblemPage(const std::string &number, int page, const std::string &sort,
                         const std::string &kind, const std::string &cookie,
                         std::string *html, int *http_code)
        {
            if (!ValidNumber(number))
            {
                *http_code = 404;
                return false;
            }
            std::string title;
            if (!model_.GetProblemTitle(number, &title))
            {
                *http_code = 404;
                return false;
            }
            const std::string s = (sort == "hot") ? "hot" : "latest";
            const std::string k = (kind == "solution") ? "solution" : "all";
            const std::string kind_filter = (k == "solution") ? "1" : "";
            int total = 0;
            std::vector<PostRow> posts;
            if (!model_.ListPosts(0, number, kind_filter, s, ClampPage(page), kPageSize, &posts, &total))
            {
                *http_code = 500;
                return false;
            }
            const int max_page = MaxPage(total);
            page = ClampPage(page);
            if (page > max_page)
            {
                page = max_page;
                posts.clear();
                if (!model_.ListPosts(0, number, kind_filter, s, page, kPageSize, &posts, &total))
                {
                    *http_code = 500;
                    return false;
                }
            }
            ListOptions opts;
            ns_user_model::User u;
            bool logged = false;
            LoadViewer(cookie, &u, &logged);
            opts.can_post = logged && CanWrite(u);
            opts.can_solution = opts.can_post && model_.HasAccepted(u.id, number);
            opts.new_url = "/forum/new?q=" + number;
            opts.solution_url = "/forum/new?q=" + number + "&kind=solution";
            if (!view_.ProblemPage(number, title, posts, s, k, page, max_page, total, opts, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        bool PostPage(uint64_t id, int page, const std::string &cookie,
                      std::string *html, int *http_code, bool reported = false)
        {
            return ShowPost(id, page, cookie, "", "", html, http_code, "", reported);
        }

        // ==================== 发帖 / 编辑表单 ====================

        // 401 表示需要登录（路由跳登录页），其它失败会直接返回错误页
        bool NewPage(const std::string &cookie, const std::string &board, const std::string &number,
                     const std::string &kind, std::string *html, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                if (*http_code != 401)
                    *html = ErrorHtml(err, "/forum");
                return false;
            }
            PostForm form;
            form.kind = "0";
            if (!board.empty())
            {
                Board b;
                if (!model_.GetBoardBySlug(board, &b))
                {
                    *http_code = 404;
                    *html = ErrorHtml("版块不存在。", "/forum");
                    return false;
                }
                if (b.min_role > u.role)
                {
                    *http_code = 403;
                    *html = ErrorHtml("你没有在这个版块发帖的权限。", "/forum");
                    return false;
                }
                form.board_slug = b.slug;
                form.board_name = b.name;
                form.cancel_url = "/forum/b/" + b.slug;
            }
            else if (!number.empty())
            {
                std::string title;
                if (!ValidNumber(number) || !model_.GetProblemTitle(number, &title))
                {
                    *http_code = 404;
                    *html = ErrorHtml("题目不存在或已下线。", "/forum");
                    return false;
                }
                form.question_number = number;
                form.question_title = title;
                form.cancel_url = "/forum/q/" + number;
                if (kind == "solution")
                {
                    form.kind = "1";
                    if (!model_.HasAccepted(u.id, number))
                    {
                        form.solution_locked = true;
                        form.error = "发题解需要先通过这道题，当前账号还没有该题的 AC 记录。";
                    }
                }
            }
            else
            {
                *http_code = 400;
                *html = ErrorHtml("请选择要发帖的版块或题目。", "/forum");
                return false;
            }
            if (!view_.FormPage(form, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        bool EditPage(uint64_t id, const std::string &cookie, std::string *html, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                if (*http_code != 401)
                    *html = ErrorHtml(err, "/forum");
                return false;
            }
            PostDetail post;
            if (id == 0 || !model_.GetPost(id, &post) || post.status != 0)
            {
                *http_code = 404;
                *html = ErrorHtml("主题不存在或已删除。", "/forum");
                return false;
            }
            if (post.author_id != u.id && u.role != 1)
            {
                *http_code = 403;
                *html = ErrorHtml("只有作者本人或管理员可以编辑这篇主题。", "/forum/p/" + std::to_string(id));
                return false;
            }
            PostForm form;
            form.edit = true;
            form.post_id = post.id;
            form.title = post.title;
            form.body = post.body;
            form.kind = std::to_string(post.kind);
            form.cancel_url = "/forum/p/" + std::to_string(post.id);
            if (!post.board_slug.empty())
            {
                form.board_slug = post.board_slug;
                form.board_name = post.board_name;
            }
            else
            {
                form.question_number = post.question_number;
                model_.GetProblemTitle(post.question_number, &form.question_title);
            }
            if (!view_.FormPage(form, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        // ==================== 写操作 ====================

        bool CreatePost(const std::string &cookie, const std::string &board, const std::string &number,
                        const std::string &kind, const std::string &title_in, const std::string &body_in,
                        std::string *html, std::string *redirect, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                if (*http_code != 401)
                    *html = ErrorHtml(err, "/forum");
                return false;
            }
            PostForm form;
            form.title = title_in;
            form.body = body_in;
            form.kind = (kind == "1" || kind == "solution") ? "1" : "0";
            if (!board.empty() && !number.empty())
            {
                *http_code = 400;
                form.error = "版块帖和题目讨论只能二选一。";
                form.cancel_url = "/forum";
                return RenderForm(&form, html, http_code);
            }
            if (!board.empty())
            {
                Board b;
                if (!ValidSlug(board) || !model_.GetBoardBySlug(board, &b))
                {
                    *http_code = 404;
                    *html = ErrorHtml("版块不存在。", "/forum");
                    return false;
                }
                form.board_slug = b.slug;
                form.board_name = b.name;
                form.kind = "0";
                form.cancel_url = "/forum/b/" + b.slug;
                if (b.min_role > u.role)
                {
                    *http_code = 403;
                    *html = ErrorHtml("你没有在这个版块发帖的权限。", form.cancel_url);
                    return false;
                }
            }
            else if (!number.empty())
            {
                std::string qtitle;
                if (!ValidNumber(number) || !model_.GetProblemTitle(number, &qtitle))
                {
                    *http_code = 404;
                    *html = ErrorHtml("题目不存在或已下线。", "/forum");
                    return false;
                }
                form.question_number = number;
                form.question_title = qtitle;
                form.cancel_url = "/forum/q/" + number;
                if (form.kind == "1" && !model_.HasAccepted(u.id, number))
                {
                    *http_code = 403;
                    *html = ErrorHtml("发题解需要先通过这道题。", form.cancel_url);
                    return false;
                }
            }
            else
            {
                *http_code = 400;
                form.error = "请选择要发帖的版块或题目。";
                form.cancel_url = "/forum";
                return RenderForm(&form, html, http_code);
            }

            std::string title = Trim(title_in);
            std::string body = Trim(body_in);
            if ((err = ValidateTitle(title)).empty() == false)
            {
                *http_code = 400;
                form.error = err;
                form.title = title;
                form.body = body;
                return RenderForm(&form, html, http_code);
            }
            if ((err = ValidateBody(body, 20000)).empty() == false)
            {
                *http_code = 400;
                form.error = err;
                form.title = title;
                form.body = body;
                return RenderForm(&form, html, http_code);
            }
            // 频率：60 秒一帖、每天 20 帖（可用 OJ_FORUM_POST_INTERVAL / _DAILY 覆盖）
            if (model_.CountPostsSince(u.id, EnvInt("OJ_FORUM_POST_INTERVAL", 60)) > 0)
            {
                *http_code = 429;
                form.title = title;
                form.body = body;
                form.error = "发帖太频繁了，请稍后再试。";
                return RenderForm(&form, html, http_code);
            }
            if (model_.CountPostsToday(u.id) >= EnvInt("OJ_FORUM_POST_DAILY", 20))
            {
                *http_code = 429;
                form.title = title;
                form.body = body;
                form.error = "今天发帖次数已达上限，请明天再来。";
                return RenderForm(&form, html, http_code);
            }

            uint64_t board_id = 0;
            if (!form.board_slug.empty())
            {
                Board b;
                model_.GetBoardBySlug(form.board_slug, &b);
                board_id = b.id;
            }
            uint64_t new_id = 0;
            if (!model_.CreatePost(board_id, form.question_number, atoi(form.kind.c_str()),
                                   title, body, u.id, &new_id, &err))
            {
                *http_code = 500;
                form.title = title;
                form.body = body;
                form.error = "发布失败，请稍后重试。";
                return RenderForm(&form, html, http_code);
            }
            *http_code = 302;
            *redirect = "/forum/p/" + std::to_string(new_id);
            return true;
        }

        bool UpdatePost(uint64_t id, const std::string &cookie, const std::string &title_in,
                        const std::string &body_in, std::string *html, std::string *redirect, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                if (*http_code != 401)
                    *html = ErrorHtml(err, "/forum");
                return false;
            }
            PostDetail post;
            if (id == 0 || !model_.GetPost(id, &post) || post.status != 0)
            {
                *http_code = 404;
                *html = ErrorHtml("主题不存在或已删除。", "/forum");
                return false;
            }
            if (post.author_id != u.id && u.role != 1)
            {
                *http_code = 403;
                *html = ErrorHtml("只有作者本人或管理员可以编辑这篇主题。",
                                  "/forum/p/" + std::to_string(id));
                return false;
            }
            PostForm form;
            form.edit = true;
            form.post_id = post.id;
            form.title = title_in;
            form.body = body_in;
            form.kind = std::to_string(post.kind);
            form.cancel_url = "/forum/p/" + std::to_string(post.id);
            if (!post.board_slug.empty())
            {
                form.board_slug = post.board_slug;
                form.board_name = post.board_name;
            }
            else
            {
                form.question_number = post.question_number;
                model_.GetProblemTitle(post.question_number, &form.question_title);
            }
            std::string title = Trim(title_in);
            std::string body = Trim(body_in);
            if ((err = ValidateTitle(title)).empty() == false)
            {
                *http_code = 400;
                form.error = err;
                form.title = title;
                form.body = body;
                return RenderForm(&form, html, http_code);
            }
            if ((err = ValidateBody(body, 20000)).empty() == false)
            {
                *http_code = 400;
                form.error = err;
                form.title = title;
                form.body = body;
                return RenderForm(&form, html, http_code);
            }
            if (!model_.UpdatePost(id, title, body, &err))
            {
                *http_code = 400;
                form.error = "保存失败，请稍后重试。";
                form.title = title;
                form.body = body;
                return RenderForm(&form, html, http_code);
            }
            *http_code = 302;
            *redirect = "/forum/p/" + std::to_string(id);
            return true;
        }

        bool DeletePost(uint64_t id, const std::string &cookie,
                        std::string *html, std::string *redirect, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                if (*http_code != 401)
                    *html = ErrorHtml(err, "/forum");
                return false;
            }
            PostDetail post;
            if (id == 0 || !model_.GetPost(id, &post))
            {
                *http_code = 404;
                *html = ErrorHtml("主题不存在。", "/forum");
                return false;
            }
            if (post.author_id != u.id && u.role != 1)
            {
                *http_code = 403;
                *html = ErrorHtml("只有作者本人或管理员可以删除这篇主题。",
                                  "/forum/p/" + std::to_string(id));
                return false;
            }
            if (post.status == 0 && !model_.SoftDeletePost(id, &err))
            {
                *http_code = 500;
                *html = ErrorHtml("删除失败，请稍后重试。", "/forum/p/" + std::to_string(id));
                return false;
            }
            *http_code = 302;
            if (!post.board_slug.empty())
                *redirect = "/forum/b/" + post.board_slug;
            else if (!post.question_number.empty())
                *redirect = "/forum/q/" + post.question_number;
            else
                *redirect = "/forum";
            return true;
        }

        bool CreateReply(uint64_t post_id, const std::string &cookie, const std::string &body_in,
                         std::string *html, std::string *redirect, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                if (*http_code != 401)
                    *html = ErrorHtml(err, "/forum/p/" + std::to_string(post_id));
                return false;
            }
            PostDetail post;
            if (post_id == 0 || !model_.GetPost(post_id, &post) || post.status != 0)
            {
                *http_code = 404;
                *html = ErrorHtml("主题不存在或已删除。", "/forum");
                return false;
            }
            std::string body = Trim(body_in);
            if ((err = ValidateBody(body, 10000)).empty() == false)
                return ReplyFail(post_id, cookie, err, body_in, 400, html, http_code);
            if (model_.CountRepliesSince(u.id, EnvInt("OJ_FORUM_REPLY_INTERVAL", 20)) > 0)
                return ReplyFail(post_id, cookie, "回复太频繁了，请稍后再试。", body_in, 429, html, http_code);
            if (model_.CountRepliesToday(u.id) >= EnvInt("OJ_FORUM_REPLY_DAILY", 200))
                return ReplyFail(post_id, cookie, "今天回复次数已达上限，请明天再来。", body_in, 429,
                                 html, http_code);
            uint64_t new_id = 0;
            if (!model_.CreateReply(post_id, u.id, body, &new_id, &err))
                return ReplyFail(post_id, cookie, "回复失败，请稍后重试。", body_in, 500, html, http_code);
            *http_code = 302;
            *redirect = "/forum/p/" + std::to_string(post_id) + "?p=" +
                        std::to_string(MaxPage(post.reply_count + 1));
            return true;
        }

        bool DeleteReply(uint64_t id, const std::string &cookie,
                         std::string *html, std::string *redirect, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                if (*http_code != 401)
                    *html = ErrorHtml(err, "/forum");
                return false;
            }
            ReplyRow reply;
            if (id == 0 || !model_.GetReply(id, &reply))
            {
                *http_code = 404;
                *html = ErrorHtml("回复不存在。", "/forum");
                return false;
            }
            if (reply.author_id != u.id && u.role != 1)
            {
                *http_code = 403;
                *html = ErrorHtml("只有作者本人或管理员可以删除这条回复。",
                                  "/forum/p/" + std::to_string(reply.post_id));
                return false;
            }
            if (reply.status == 0 && !model_.SoftDeleteReply(id, reply.post_id, &err))
            {
                *http_code = 500;
                *html = ErrorHtml("删除回复失败，请稍后重试。",
                                  "/forum/p/" + std::to_string(reply.post_id));
                return false;
            }
            // 已删除的回复直接当作成功处理（幂等）
            *http_code = 302;
            *redirect = "/forum/p/" + std::to_string(reply.post_id);
            return true;
        }

        // ==================== F3：点赞 / 采纳 / 我的主题 ====================

        bool LikePost(uint64_t id, const std::string &cookie, std::string *out_json, int *http_code)
        {
            return ToggleLikeObject(1, id, cookie, out_json, http_code);
        }

        bool LikeReply(uint64_t id, const std::string &cookie, std::string *out_json, int *http_code)
        {
            return ToggleLikeObject(2, id, cookie, out_json, http_code);
        }

        // 采纳：仅楼主、仅讨论帖、回复必须属于该帖且未删除
        bool Accept(uint64_t post_id, const std::string &reply_id_text, const std::string &cookie,
                    std::string *html, std::string *redirect, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                if (*http_code != 401)
                    *html = ErrorHtml(err, "/forum/p/" + std::to_string(post_id));
                return false;
            }
            PostDetail post;
            if (post_id == 0 || !model_.GetPost(post_id, &post) || post.status != 0)
            {
                *http_code = 404;
                *html = ErrorHtml("主题不存在或已删除。", "/forum");
                return false;
            }
            if (post.author_id != u.id)
            {
                *http_code = 403;
                *html = ErrorHtml("只有楼主可以采纳答案。",
                                  "/forum/p/" + std::to_string(post_id));
                return false;
            }
            if (post.kind != 0)
            {
                *http_code = 400;
                *html = ErrorHtml("题解帖不能采纳答案，可以给有帮助的回复点赞。",
                                  "/forum/p/" + std::to_string(post_id));
                return false;
            }
            uint64_t reply_id = ParseU64(reply_id_text);
            ReplyRow reply;
            if (reply_id == 0 || !model_.GetReply(reply_id, &reply) || reply.status != 0)
            {
                *http_code = 400;
                *html = ErrorHtml("要采纳的回复不存在或已删除。",
                                  "/forum/p/" + std::to_string(post_id));
                return false;
            }
            if (reply.post_id != post_id)
            {
                *http_code = 400;
                *html = ErrorHtml("这条回复不属于当前主题。",
                                  "/forum/p/" + std::to_string(post_id));
                return false;
            }
            if (!model_.SetAccepted(post_id, reply_id, u.id, &err))
            {
                *http_code = 500;
                *html = ErrorHtml("采纳失败，请稍后重试。", "/forum/p/" + std::to_string(post_id));
                return false;
            }
            *http_code = 302;
            *redirect = "/forum/p/" + std::to_string(post_id) + "#reply-" + std::to_string(reply_id);
            return true;
        }

        bool MinePage(const std::string &tab, int page, const std::string &cookie,
                      std::string *html, int *http_code)
        {
            ns_user_model::User u;
            bool logged = false;
            if (!LoadViewer(cookie, &u, &logged) || !logged)
            {
                *http_code = 401;
                return false;
            }
            const bool reply_tab = (tab == "replies");
            page = ClampPage(page);
            int total = 0;
            if (reply_tab)
            {
                std::vector<MineReply> replies;
                if (!model_.ListRepliesByAuthor(u.id, page, kPageSize, &replies, &total))
                {
                    *http_code = 500;
                    return false;
                }
                const int max_page = MaxPage(total);
                if (page > max_page)
                {
                    page = max_page;
                    replies.clear();
                    if (!model_.ListRepliesByAuthor(u.id, page, kPageSize, &replies, &total))
                    {
                        *http_code = 500;
                        return false;
                    }
                }
                if (!view_.MinePage("replies", {}, replies, page, max_page, total, html))
                {
                    *http_code = 500;
                    return false;
                }
            }
            else
            {
                std::vector<PostRow> posts;
                if (!model_.ListPostsByAuthor(u.id, page, kPageSize, &posts, &total))
                {
                    *http_code = 500;
                    return false;
                }
                const int max_page = MaxPage(total);
                if (page > max_page)
                {
                    page = max_page;
                    posts.clear();
                    if (!model_.ListPostsByAuthor(u.id, page, kPageSize, &posts, &total))
                    {
                        *http_code = 500;
                        return false;
                    }
                }
                if (!view_.MinePage("posts", posts, {}, page, max_page, total, html))
                {
                    *http_code = 500;
                    return false;
                }
            }
            *http_code = 200;
            return true;
        }

        // Markdown 预览：JSON 请求体 {"text":"..."}，返回 {"status":0,"html":"..."}
        // ==================== F4：搜索 ====================

        bool SearchPage(const std::string &keyword_in, int page,
                        std::string *html, int *http_code)
        {
            const std::string keyword = Trim(keyword_in);
            if (keyword.size() > 100)
            {
                *http_code = 400;
                return false;
            }
            int total = 0;
            std::vector<PostRow> posts;
            if (!keyword.empty() &&
                !model_.SearchPosts(keyword, ClampPage(page), kPageSize, &posts, &total))
            {
                *http_code = 500;
                return false;
            }
            const int max_page = MaxPage(total);
            page = ClampPage(page);
            if (page > max_page)
            {
                page = max_page;
                posts.clear();
                if (!keyword.empty() &&
                    !model_.SearchPosts(keyword, page, kPageSize, &posts, &total))
                {
                    *http_code = 500;
                    return false;
                }
            }
            if (!view_.SearchPage(keyword, posts, page, max_page, total, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        // ==================== F4：举报 ====================
        // type: 1 帖子，2 回复；成功时 redirect 指向详情并带 reported=1
        bool Report(int type, uint64_t id, const std::string &cookie, const std::string &reason_in,
                    std::string *html, std::string *redirect, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
                return false;

            uint64_t post_id = 0;
            uint64_t author_id = 0;
            if (type == 1)
            {
                PostDetail post;
                if (id == 0 || !model_.GetPost(id, &post) || post.status != 0)
                {
                    *http_code = 404;
                    return false;
                }
                post_id = post.id;
                author_id = post.author_id;
            }
            else
            {
                ReplyRow r;
                PostDetail post;
                if (id == 0 || !model_.GetReply(id, &r) || r.status != 0 ||
                    !model_.GetPost(r.post_id, &post) || post.status != 0)
                {
                    *http_code = 404;
                    return false;
                }
                post_id = post.id;
                author_id = r.author_id;
            }

            const std::string reason = Trim(reason_in);
            const std::string fail = author_id == u.id
                                         ? "不能举报自己的内容"
                                         : (reason.empty() ? "请填写举报理由"
                                                           : (reason.size() > 255 ? "举报理由不能超过 255 字节" : ""));
            if (!fail.empty())
                return ReportFail(post_id, cookie, fail, html, http_code);

            const int daily = EnvInt("OJ_FORUM_REPORT_DAILY", 20);
            if (model_.CountReportsToday(u.id) >= daily)
                return ReportFail(post_id, cookie, "今天的举报次数已用完，请明天再试", html, http_code, 429);

            bool duplicate = false;
            if (!model_.CreateReport(type, id, u.id, reason, &duplicate, &err))
            {
                if (duplicate)
                    return ReportFail(post_id, cookie, "你已经举报过这条内容，管理员会尽快处理", html, http_code, 409);
                return ReportFail(post_id, cookie, "提交举报失败，请稍后重试", html, http_code, 500);
            }
            *redirect = "/forum/p/" + std::to_string(post_id) + "?reported=1";
            if (type == 2)
                *redirect += "#reply-" + std::to_string(id);
            *http_code = 302;
            return true;
        }

        bool ReportFail(uint64_t post_id, const std::string &cookie,
                        const std::string &msg, std::string *html, int *http_code, int code = 400)
        {
            // 重新渲染详情页：保留帖子上下文，把举报错误显示在顶部
            std::string ignored;
            if (!ShowPost(post_id, 1, cookie, ignored, ignored, html, http_code, msg, false))
                return false;
            *http_code = code;
            return true;
        }

        bool Preview(const std::string &cookie, const std::string &in_json,
                     std::string *out_json, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                *out_json = MakeFail(*http_code, err);
                return false;
            }
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("text") || !in["text"].isString())
            {
                *http_code = 400;
                *out_json = MakeFail(400, "请求格式错误");
                return false;
            }
            const std::string text = in["text"].asString();
            if (text.size() > 20000)
            {
                *http_code = 400;
                *out_json = MakeFail(400, "正文不能超过 20000 字节");
                return false;
            }
            if (!PreviewAllowed(u.id))
            {
                *http_code = 429;
                *out_json = MakeFail(429, "预览太频繁了，请稍后再试");
                return false;
            }
            Json::Value root;
            root["status"] = 0;
            root["html"] = ns_markdown::Renderer::ToHtml(text);
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            *out_json = Json::writeString(builder, root);
            *http_code = 200;
            return true;
        }

    private:
        // ==================== 浏览者 / 权限 ====================

        bool LoadViewer(const std::string &cookie, ns_user_model::User *u, bool *logged)
        {
            *logged = false;
            if (cookie.empty() || user_ctrl_ == nullptr)
                return false;
            Json::Value payload;
            if (!user_ctrl_->CheckToken(cookie, &payload))
                return false;
            if (!user_ctrl_->GetUserById(static_cast<uint64_t>(payload["sub"].asUInt64()), u))
                return false;
            *logged = true;
            return true;
        }

        // 写操作门槛：登录 + 未封禁 + 至少一个已验证邮箱
        bool LoadUser(const std::string &cookie, ns_user_model::User *u,
                      int *http_code, std::string *err)
        {
            bool logged = false;
            if (!LoadViewer(cookie, u, &logged) || !logged)
            {
                *http_code = 401;
                *err = "请先登录";
                return false;
            }
            if (u->status != 0)
            {
                *http_code = 403;
                *err = "账号已被封禁，无法发言";
                return false;
            }
            if (!model_.HasVerifiedEmail(u->id))
            {
                *http_code = 403;
                *err = "请先验证邮箱后再发言";
                return false;
            }
            return true;
        }

        bool ToggleLikeObject(int target_type, uint64_t id, const std::string &cookie,
                              std::string *out_json, int *http_code)
        {
            ns_user_model::User u;
            std::string err;
            if (!LoadUser(cookie, &u, http_code, &err))
            {
                *out_json = MakeFail(*http_code, err);
                return false;
            }
            if (id == 0)
            {
                *http_code = 404;
                *out_json = MakeFail(404, "点赞对象不存在");
                return false;
            }
            if (target_type == 1)
            {
                PostDetail post;
                if (!model_.GetPost(id, &post) || post.status != 0)
                {
                    *http_code = 404;
                    *out_json = MakeFail(404, "主题不存在或已删除");
                    return false;
                }
            }
            else
            {
                ReplyRow reply;
                PostDetail post;
                if (!model_.GetReply(id, &reply) || reply.status != 0 ||
                    !model_.GetPost(reply.post_id, &post) || post.status != 0)
                {
                    *http_code = 404;
                    *out_json = MakeFail(404, "回复不存在或已删除");
                    return false;
                }
            }
            bool liked = false;
            int count = 0;
            if (!model_.ToggleLike(u.id, target_type, id, &liked, &count, &err))
            {
                *http_code = 500;
                *out_json = MakeFail(500, "点赞失败，请稍后重试");
                return false;
            }
            Json::Value root;
            root["status"] = 0;
            root["liked"] = liked;
            root["like_count"] = count;
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            *out_json = Json::writeString(builder, root);
            *http_code = 200;
            return true;
        }

        static uint64_t ParseU64(const std::string &s)
        {
            if (s.empty())
                return 0;
            uint64_t n = 0;
            for (char c : s)
            {
                if (c < '0' || c > '9')
                    return 0;
                n = n * 10 + static_cast<uint64_t>(c - '0');
            }
            return n;
        }

        // 只判断"能不能发言"，不区分失败原因（列表页只需要一个布尔值）
        bool CanWrite(const ns_user_model::User &u)
        {
            return u.status == 0 && model_.HasVerifiedEmail(u.id);
        }

        // 回复失败时把错误渲染回详情页（保留草稿），并保留本来的 HTTP 状态码
        bool ReplyFail(uint64_t post_id, const std::string &cookie, const std::string &msg,
                       const std::string &draft, int wanted, std::string *html, int *http_code)
        {
            PostDetail post;
            int page = 1;
            if (model_.GetPost(post_id, &post))
                page = MaxPage(post.reply_count);
            if (!ShowPost(post_id, page, cookie, msg, draft, html, http_code))
                return false;
            *http_code = wanted;
            return false;
        }

        bool ShowPost(uint64_t id, int page, const std::string &cookie,
                      const std::string &reply_error, const std::string &reply_draft,
                      std::string *html, int *http_code,
                      const std::string &report_error = "", bool reported = false)
        {
            PostDetail post;
            if (id == 0 || !model_.GetPost(id, &post))
            {
                *http_code = 404;
                return false;
            }
            ns_user_model::User u;
            bool logged = false;
            LoadViewer(cookie, &u, &logged);
            const bool is_author = logged && post.author_id == u.id;
            const bool is_admin = logged && u.role == 1;
            if (post.status != 0 && !(is_author || is_admin))
            {
                *http_code = 404;
                return false;
            }

            int total = 0;
            std::vector<ReplyRow> replies;
            if (post.status == 0)
            {
                model_.IncrementView(id);
                post.view_count += 1;
                if (!model_.ListReplies(id, ClampPage(page), kPageSize, &replies, &total))
                {
                    *http_code = 500;
                    return false;
                }
                const int max_page = MaxPage(total);
                page = ClampPage(page);
                if (page > max_page)
                {
                    page = max_page;
                    replies.clear();
                    if (!model_.ListReplies(id, page, kPageSize, &replies, &total))
                    {
                        *http_code = 500;
                        return false;
                    }
                }
            }
            const int max_page = MaxPage(total);
            page = ClampPage(page);
            if (logged)
            {
                post.liked = model_.IsLiked(u.id, 1, post.id);
                for (auto &r : replies)
                    r.liked = model_.IsLiked(u.id, 2, r.id);
            }

            std::string question_title;
            if (!post.question_number.empty())
                model_.GetProblemTitle(post.question_number, &question_title);

            PostOptions opts;
            opts.logged_in = logged;
            opts.viewer_id = logged ? u.id : 0;
            opts.can_moderate = is_admin;
            opts.can_accept = logged && is_author && post.kind == 0 && post.status == 0;
            opts.deleted = post.status != 0;
            opts.can_edit = logged && post.status == 0 && (is_author || is_admin);
            opts.can_report = logged && post.status == 0 && !is_author;
            opts.has_actions = opts.can_edit || opts.can_report;
            opts.reported = reported;
            opts.report_error = report_error;
            opts.verified = logged && model_.HasVerifiedEmail(u.id);
            opts.can_reply = logged && post.status == 0 && u.status == 0 && opts.verified;
            opts.login_url = logged ? "" : "/login.html?next=/forum/p/" + std::to_string(id);
            opts.reply_error = reply_error;
            opts.reply_draft = reply_draft;
            if (logged && u.status != 0)
                opts.write_hint = "账号已被封禁，无法回复。";
            else
                opts.write_hint = "请先验证邮箱后再回复。";

            if (!view_.PostPage(post, replies, question_title, page, max_page, total, opts, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        bool RenderForm(PostForm *form, std::string *html, int *http_code)
        {
            if (!view_.FormPage(*form, html))
            {
                *http_code = 500;
                return false;
            }
            return false; // 调用方按 http_code 返回失败页面
        }

        // ==================== 参数校验 ====================

        static std::string Trim(const std::string &s)
        {
            size_t b = 0, e = s.size();
            while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n'))
                ++b;
            while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n'))
                --e;
            return s.substr(b, e - b);
        }

        static size_t Utf8Len(const std::string &s)
        {
            size_t n = 0;
            for (unsigned char c : s)
                if ((c & 0xC0) != 0x80)
                    ++n;
            return n;
        }

        static std::string ValidateTitle(const std::string &title)
        {
            if (title.empty())
                return "标题不能为空";
            if (Utf8Len(title) > 120 || title.size() > 480)
                return "标题不能超过 120 个字符";
            return "";
        }

        static std::string ValidateBody(const std::string &body, size_t limit)
        {
            if (body.empty())
                return "正文不能为空";
            if (body.size() > limit)
                return "正文不能超过 " + std::to_string(limit) + " 字节";
            return "";
        }

        static int ClampPage(int page) { return page < 1 ? 1 : page; }
        static int MaxPage(int total) { return total <= 0 ? 1 : (total + kPageSize - 1) / kPageSize; }

        static bool ValidSlug(const std::string &slug)
        {
            if (slug.empty() || slug.size() > 32)
                return false;
            for (unsigned char c : slug)
                if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
                    return false;
            return true;
        }

        static bool ValidNumber(const std::string &number)
        {
            if (number.empty() || number.size() > 6)
                return false;
            for (unsigned char c : number)
                if (c < '0' || c > '9')
                    return false;
            return true;
        }

        static int EnvInt(const char *name, int def)
        {
            const char *v = getenv(name);
            if (v == nullptr || *v == '\0')
                return def;
            int n = atoi(v);
            return n > 0 ? n : def;
        }

        // 预览频率：内存滑动窗口，进程重启后清零（预览本身不落库，够用）
        bool PreviewAllowed(uint64_t user_id)
        {
            const int limit = EnvInt("OJ_FORUM_PREVIEW_HOURLY", 120);
            const std::time_t now = std::time(nullptr);
            std::lock_guard<std::mutex> lock(preview_mtx_);
            std::deque<std::time_t> &q = preview_hits_[user_id];
            while (!q.empty() && now - q.front() > 3600)
                q.pop_front();
            if (static_cast<int>(q.size()) >= limit)
                return false;
            q.push_back(now);
            return true;
        }

        static std::string MakeFail(int code, const std::string &reason)
        {
            Json::Value root;
            root["status"] = -1;
            root["reason"] = reason;
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            (void)code;
            return Json::writeString(builder, root);
        }

        static std::string ErrorHtml(const std::string &msg, const std::string &back)
        {
            return "<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"UTF-8\">"
                   "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">"
                   "<title>论坛 · OnlineJudge</title><link rel=\"stylesheet\" href=\"/oj.css\"></head>"
                   "<body><header class=\"top\"><div class=\"wrap topbar\">"
                   "<a class=\"brand\" href=\"/\"><span class=\"brand-mark\" aria-hidden=\"true\">&lt;/&gt;</span>OnlineJudge</a>"
                   "<nav class=\"nav\" aria-label=\"主导航\"><a class=\"nav-btn\" href=\"/\">首页</a>"
                   "<a class=\"nav-btn\" href=\"/all_questions\">题库</a>"
                   "<a class=\"nav-btn\" href=\"/forum\">论坛</a>"
                   "<a class=\"nav-btn\" href=\"/submissions\">提交记录</a></nav>"
                   "<a class=\"login\" id=\"login_entry\" href=\"/login.html\">登录</a></div></header>"
                   "<main class=\"wrap\"><section class=\"board\"><h1>无法完成操作</h1>"
                   "<p class=\"notice\">" + ns_view::HtmlEscape(msg) + "</p>"
                   "<p><a class=\"btn\" href=\"" + ns_view::HtmlEscape(back) + "\">返回</a></p>"
                   "</section></main></body></html>";
        }

        ForumModel model_;
        ForumView view_;
        ns_user_control::UserControl *user_ctrl_ = nullptr;
        std::mutex preview_mtx_;
        std::map<uint64_t, std::deque<std::time_t>> preview_hits_;
    };
}
