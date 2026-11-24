#pragma once
// 论坛控制层（F1 只读）：参数校验、分页夹取、404/500 判定，再交给视图。
#include <string>
#include <vector>
#include <cstdlib>
#include "forum_model.hpp"
#include "forum_view.hpp"
#include "../comm/Log.hpp"

namespace ns_forum_control
{
    using namespace ns_forum_model;
    using namespace ns_forum_view;

    class ForumControl
    {
    public:
        static const int kPageSize = 20;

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

        // 版块列表：slug 只允许小写字母、数字和短横线
        bool BoardPage(const std::string &slug, int page, const std::string &sort,
                       std::string *html, int *http_code)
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
            // 直接访问 ?p=999 时夹到最后一页并重新取数，避免"页码夹了但列表是空的"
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
            if (!view_.BoardPage(board, posts, s, page, max_page, total, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        // 题目讨论区：题号必须是纯数字，题目必须存在且未下线
        bool ProblemPage(const std::string &number, int page, const std::string &sort,
                         const std::string &kind, std::string *html, int *http_code)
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
            if (!view_.ProblemPage(number, title, posts, s, k, page, max_page, total, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

        bool PostPage(uint64_t id, int page, std::string *html, int *http_code)
        {
            PostDetail post;
            if (id == 0 || !model_.GetPost(id, &post))
            {
                *http_code = 404;
                return false;
            }
            int total = 0;
            std::vector<ReplyRow> replies;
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
            std::string question_title;
            if (!post.question_number.empty())
                model_.GetProblemTitle(post.question_number, &question_title);
            if (!view_.PostPage(post, replies, question_title, page, max_page, total, html))
            {
                *http_code = 500;
                return false;
            }
            *http_code = 200;
            return true;
        }

    private:
        static int ClampPage(int page)
        {
            return page < 1 ? 1 : page;
        }

        static int MaxPage(int total)
        {
            return total <= 0 ? 1 : (total + kPageSize - 1) / kPageSize;
        }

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

        ForumModel model_;
        ForumView view_;
    };
}
