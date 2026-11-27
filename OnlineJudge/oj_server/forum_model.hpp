#pragma once
// 论坛数据访问（F1 只读）：版块、帖子列表、帖子详情、回复列表。
// 设计见 docs/forum-design.md §7；写接口在 F2 之后再补。
#include <mysql/mysql.h>
#include <string>
#include <vector>
#include <mutex>
#include <cstring>
#include "../comm/Log.hpp"
#include "db_conf.hpp"

using namespace ns_log;

namespace ns_forum_model
{
    struct Board
    {
        uint64_t id;
        std::string slug;
        std::string name;
        std::string description;
        int min_role;
        int sort_order;
        int post_count;
        Board() : id(0), min_role(0), sort_order(0), post_count(0) {}
    };

    struct PostRow
    {
        uint64_t id;
        uint64_t board_id;
        std::string board_slug;
        std::string board_name;
        std::string question_number;
        int kind;
        std::string title;
        std::string author_name;
        int reply_count;
        int like_count;
        int view_count;
        int is_pinned;
        int is_featured;
        int has_accepted;
        std::string last_active_time;
        std::string create_time;
        PostRow()
            : id(0), board_id(0), kind(0), reply_count(0), like_count(0), view_count(0),
              is_pinned(0), is_featured(0), has_accepted(0) {}
    };

    struct PostDetail
    {
        uint64_t id;
        uint64_t board_id;
        std::string board_slug;
        std::string board_name;
        std::string question_number;
        int kind;
        std::string title;
        std::string body;
        uint64_t author_id;
        std::string author_name;
        int reply_count;
        int like_count;
        int view_count;
        int is_pinned;
        int is_featured;
        uint64_t accepted_reply_id;
        int status;
        bool liked = false;      // 当前浏览者是否点过赞（运行期字段，不入库）
        std::string create_time;
        std::string last_active_time;
        PostDetail()
            : id(0), board_id(0), kind(0), author_id(0), reply_count(0), like_count(0),
              view_count(0), is_pinned(0), is_featured(0), accepted_reply_id(0), status(0) {}
    };

    struct ReplyRow
    {
        uint64_t id;
        uint64_t post_id;
        uint64_t author_id;
        std::string author_name;
        std::string body;
        int status;
        int like_count;
        bool liked = false;      // 同上，运行期字段
        std::string create_time;
        ReplyRow() : id(0), post_id(0), author_id(0), status(0), like_count(0) {}
    };

    // F3：我的回复列表（带主题标题，便于跳回）
    struct MineReply
    {
        uint64_t id = 0;
        uint64_t post_id = 0;
        std::string post_title;
        std::string body;
        int like_count = 0;
        std::string create_time;
    };

    class ForumModel
    {
    public:
        ForumModel()
        {
            mysql_init(&mysql_);
            mysql_options(&mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "论坛模块连接MySQL失败: " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
        }
        ~ForumModel()
        {
            mysql_close(&mysql_);
        }

        // 版块列表（带主题数），论坛首页/版块页共用
        bool ListBoards(std::vector<Board> *out, std::string *err = nullptr)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            const char *sql =
                "SELECT b.id, b.slug, b.name, b.description, b.min_role, b.sort_order, "
                "(SELECT COUNT(*) FROM forum_post p WHERE p.board_id=b.id AND p.status=0) "
                "FROM forum_board b WHERE b.status=0 ORDER BY b.sort_order, b.id";
            if (mysql_query(&mysql_, sql) != 0)
                return Fail("查询版块失败", err);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取版块结果失败", err);
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                unsigned long *lens = mysql_fetch_lengths(res);
                Board b;
                b.id = StrToU64(row[0]);
                b.slug = Cell(row, lens, 1);
                b.name = Cell(row, lens, 2);
                b.description = Cell(row, lens, 3);
                b.min_role = atoi(row[4] ? row[4] : "0");
                b.sort_order = atoi(row[5] ? row[5] : "0");
                b.post_count = atoi(row[6] ? row[6] : "0");
                out->push_back(b);
            }
            mysql_free_result(res);
            return true;
        }

        bool GetBoardBySlug(const std::string &slug, Board *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string esc = Escape(slug);
            std::string sql =
                "SELECT b.id, b.slug, b.name, b.description, b.min_role, b.sort_order, "
                "(SELECT COUNT(*) FROM forum_post p WHERE p.board_id=b.id AND p.status=0) "
                "FROM forum_board b WHERE b.status=0 AND b.slug='" + esc + "' LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询版块失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取版块结果失败", nullptr);
            MYSQL_ROW row = mysql_fetch_row(res);
            bool ok = false;
            if (row != nullptr)
            {
                unsigned long *lens = mysql_fetch_lengths(res);
                out->id = StrToU64(row[0]);
                out->slug = Cell(row, lens, 1);
                out->name = Cell(row, lens, 2);
                out->description = Cell(row, lens, 3);
                out->min_role = atoi(row[4] ? row[4] : "0");
                out->sort_order = atoi(row[5] ? row[5] : "0");
                out->post_count = atoi(row[6] ? row[6] : "0");
                ok = true;
            }
            mysql_free_result(res);
            return ok;
        }

        // 只认正常状态的题目：下线题目的讨论区不再展示题名
        bool GetProblemTitle(const std::string &number, std::string *title)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string esc = Escape(number);
            std::string sql = "SELECT title FROM problem WHERE status=0 AND number='" + esc + "' LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询题目失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取题目结果失败", nullptr);
            MYSQL_ROW row = mysql_fetch_row(res);
            bool ok = false;
            if (row != nullptr)
            {
                unsigned long *lens = mysql_fetch_lengths(res);
                *title = Cell(row, lens, 0);
                ok = true;
            }
            mysql_free_result(res);
            return ok;
        }

        // 版块列表 / 题目讨论列表共用。board_id=0 表示不按版块过滤；
        // question 非空表示题目讨论；kind 取值 "" / "0"（讨论）/ "1"（题解）。
        bool ListPosts(uint64_t board_id, const std::string &question, const std::string &kind,
                       const std::string &sort, int page, int page_size,
                       std::vector<PostRow> *out, int *total)
        {
            if (page < 1)
                page = 1;
            if (page_size < 1 || page_size > 100)
                page_size = 20;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string where = "p.status=0";
            if (board_id > 0)
                where += " AND p.board_id=" + std::to_string(board_id);
            if (!question.empty())
                where += " AND p.question_number='" + Escape(question) + "'";
            if (kind == "0" || kind == "1")
                where += " AND p.kind=" + kind;

            std::string count_sql = "SELECT COUNT(*) FROM forum_post p WHERE " + where;
            if (mysql_query(&mysql_, count_sql.c_str()) != 0)
                return Fail("统计主题失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取主题统计失败", nullptr);
            MYSQL_ROW row = mysql_fetch_row(res);
            *total = row != nullptr && row[0] != nullptr ? atoi(row[0]) : 0;
            mysql_free_result(res);

            const char *order = (sort == "hot")
                                    ? "(p.like_count*2 + p.reply_count) DESC, p.like_count DESC, p.id DESC"
                                    : "p.last_active_time DESC, p.id DESC";
            std::string sql = PostSelect() + " WHERE " + where + " ORDER BY p.is_pinned DESC, " +
                              order + " LIMIT " + std::to_string((page - 1) * page_size) + "," +
                              std::to_string(page_size);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询主题失败", nullptr);
            res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取主题结果失败", nullptr);
            FillPosts(res, out);
            mysql_free_result(res);
            return true;
        }

        bool ListRecent(int limit, std::vector<PostRow> *out)
        {
            return ListTop(limit, "p.last_active_time DESC, p.id DESC", out);
        }

        bool ListHot(int limit, std::vector<PostRow> *out)
        {
            return ListTop(limit, "(p.like_count*2 + p.reply_count) DESC, p.like_count DESC, p.id DESC", out);
        }

        bool GetPost(uint64_t id, PostDetail *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT p.id, p.board_id, IFNULL(b.slug,''), IFNULL(b.name,''), p.question_number, "
                "p.kind, p.title, p.body, p.author_id, u.username, p.reply_count, p.like_count, "
                "p.view_count, p.is_pinned, p.is_featured, p.accepted_reply_id, "
                "p.status, p.create_time, p.last_active_time "
                "FROM forum_post p JOIN user u ON u.id=p.author_id "
                "LEFT JOIN forum_board b ON b.id=p.board_id "
                "WHERE p.id=" + std::to_string(id) + " LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询主题失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取主题结果失败", nullptr);
            MYSQL_ROW row = mysql_fetch_row(res);
            bool ok = false;
            if (row != nullptr)
            {
                unsigned long *lens = mysql_fetch_lengths(res);
                out->id = StrToU64(row[0]);
                out->board_id = StrToU64(row[1]);
                out->board_slug = Cell(row, lens, 2);
                out->board_name = Cell(row, lens, 3);
                out->question_number = Cell(row, lens, 4);
                out->kind = atoi(row[5] ? row[5] : "0");
                out->title = Cell(row, lens, 6);
                out->body = Cell(row, lens, 7);
                out->author_id = StrToU64(row[8]);
                out->author_name = Cell(row, lens, 9);
                out->reply_count = atoi(row[10] ? row[10] : "0");
                out->like_count = atoi(row[11] ? row[11] : "0");
                out->view_count = atoi(row[12] ? row[12] : "0");
                out->is_pinned = atoi(row[13] ? row[13] : "0");
                out->is_featured = atoi(row[14] ? row[14] : "0");
                out->accepted_reply_id = StrToU64(row[15]);
                out->status = atoi(row[16] ? row[16] : "0");
                out->create_time = Cell(row, lens, 17);
                out->last_active_time = Cell(row, lens, 18);
                ok = true;
            }
            mysql_free_result(res);
            return ok;
        }

        bool ListReplies(uint64_t post_id, int page, int page_size,
                         std::vector<ReplyRow> *out, int *total)
        {
            if (page < 1)
                page = 1;
            if (page_size < 1 || page_size > 100)
                page_size = 20;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string where = "r.post_id=" + std::to_string(post_id) + " AND r.status=0";
            std::string count_sql = "SELECT COUNT(*) FROM forum_reply r WHERE " + where;
            if (mysql_query(&mysql_, count_sql.c_str()) != 0)
                return Fail("统计回复失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取回复统计失败", nullptr);
            MYSQL_ROW row = mysql_fetch_row(res);
            *total = row != nullptr && row[0] != nullptr ? atoi(row[0]) : 0;
            mysql_free_result(res);

            std::string sql =
                "SELECT r.id, r.post_id, r.author_id, u.username, r.body, r.status, r.like_count, "
                "r.create_time FROM forum_reply r JOIN user u ON u.id=r.author_id "
                "WHERE " + where + " ORDER BY r.id ASC LIMIT " +
                std::to_string((page - 1) * page_size) + "," + std::to_string(page_size);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询回复失败", nullptr);
            res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取回复结果失败", nullptr);
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                unsigned long *lens = mysql_fetch_lengths(res);
                ReplyRow r;
                r.id = StrToU64(row[0]);
                r.post_id = StrToU64(row[1]);
                r.author_id = StrToU64(row[2]);
                r.author_name = Cell(row, lens, 3);
                r.body = Cell(row, lens, 4);
                r.status = atoi(row[5] ? row[5] : "0");
                r.like_count = atoi(row[6] ? row[6] : "0");
                r.create_time = Cell(row, lens, 7);
                out->push_back(r);
            }
            mysql_free_result(res);
            return true;
        }


        // ==================== F2：写操作与校验查询 ====================
        // 调用方（ForumControl）已经完成权限、频率与长度校验，这里只负责落库。

        long long CountPostsSince(uint64_t user_id, int seconds)
        {
            return CountWhere("SELECT COUNT(*) FROM forum_post WHERE author_id=" +
                              std::to_string(user_id) + " AND create_time >= NOW() - INTERVAL " +
                              std::to_string(seconds) + " SECOND");
        }

        long long CountPostsToday(uint64_t user_id)
        {
            return CountWhere("SELECT COUNT(*) FROM forum_post WHERE author_id=" +
                              std::to_string(user_id) + " AND create_time >= CURDATE()");
        }

        long long CountRepliesSince(uint64_t user_id, int seconds)
        {
            return CountWhere("SELECT COUNT(*) FROM forum_reply WHERE author_id=" +
                              std::to_string(user_id) + " AND create_time >= NOW() - INTERVAL " +
                              std::to_string(seconds) + " SECOND");
        }

        long long CountRepliesToday(uint64_t user_id)
        {
            return CountWhere("SELECT COUNT(*) FROM forum_reply WHERE author_id=" +
                              std::to_string(user_id) + " AND create_time >= CURDATE()");
        }

        // 发题解的前置条件：该作者在该题上有 AC 记录
        bool HasAccepted(uint64_t user_id, const std::string &question_number)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "SELECT COUNT(*) FROM submission WHERE user_id=" +
                              std::to_string(user_id) + " AND question_number='" +
                              Escape(question_number) + "' AND verdict='AC'";
            return CountWhereLocked(sql) > 0;
        }

        // 主邮箱未验证时，再查一次"是否存在任意已验证邮箱"（§9 的判定顺序）
        bool HasVerifiedEmail(uint64_t user_id)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return CountWhereLocked("SELECT COUNT(*) FROM user_identity WHERE user_id=" +
                                    std::to_string(user_id) +
                                    " AND type='email' AND verified=1") > 0;
        }

        bool CreatePost(uint64_t board_id, const std::string &question_number, int kind,
                        const std::string &title, const std::string &body, uint64_t author_id,
                        uint64_t *out_id, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string q = question_number.empty() ? "''" : "'" + Escape(question_number) + "'";
            std::string sql =
                "INSERT INTO forum_post(board_id,question_number,kind,title,body,author_id,last_active_time) VALUES(" +
                std::to_string(board_id) + "," + q + "," + std::to_string(kind) + ",'" +
                Escape(title) + "','" + Escape(body) + "'," + std::to_string(author_id) + ",NOW())";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("发布主题失败", err);
            *out_id = static_cast<uint64_t>(mysql_insert_id(&mysql_));
            return true;
        }

        bool UpdatePost(uint64_t id, const std::string &title, const std::string &body, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE forum_post SET title='" + Escape(title) + "', body='" +
                              Escape(body) + "' WHERE id=" + std::to_string(id) + " AND status=0";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("保存主题失败", err);
            return true;
        }

        bool SoftDeletePost(uint64_t id, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE forum_post SET status=1 WHERE id=" + std::to_string(id) +
                              " AND status=0";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("删除主题失败", err);
            return mysql_affected_rows(&mysql_) > 0;
        }

        bool GetReply(uint64_t id, ReplyRow *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT r.id, r.post_id, r.author_id, u.username, r.body, r.status, r.like_count, "
                "r.create_time FROM forum_reply r JOIN user u ON u.id=r.author_id WHERE r.id=" +
                std::to_string(id) + " LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询回复失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取回复失败", nullptr);
            MYSQL_ROW row = mysql_fetch_row(res);
            bool ok = false;
            if (row != nullptr)
            {
                unsigned long *lens = mysql_fetch_lengths(res);
                out->id = StrToU64(row[0]);
                out->post_id = StrToU64(row[1]);
                out->author_id = StrToU64(row[2]);
                out->author_name = Cell(row, lens, 3);
                out->body = Cell(row, lens, 4);
                out->status = atoi(row[5] ? row[5] : "0");
                out->like_count = atoi(row[6] ? row[6] : "0");
                out->create_time = Cell(row, lens, 7);
                ok = true;
            }
            mysql_free_result(res);
            return ok;
        }

        bool CreateReply(uint64_t post_id, uint64_t author_id, const std::string &body,
                         uint64_t *out_id, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "START TRANSACTION") != 0)
                return Fail("开启事务失败", err);
            std::string sql = "INSERT INTO forum_reply(post_id,author_id,body) VALUES(" +
                              std::to_string(post_id) + "," + std::to_string(author_id) + ",'" +
                              Escape(body) + "')";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("回复失败", err);
            }
            *out_id = static_cast<uint64_t>(mysql_insert_id(&mysql_));
            std::string upd = "UPDATE forum_post SET reply_count=reply_count+1, "
                              "last_active_time=NOW() WHERE id=" + std::to_string(post_id);
            if (mysql_query(&mysql_, upd.c_str()) != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("更新主题回复数失败", err);
            }
            if (mysql_query(&mysql_, "COMMIT") != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("提交事务失败", err);
            }
            return true;
        }

        bool SoftDeleteReply(uint64_t id, uint64_t post_id, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "START TRANSACTION") != 0)
                return Fail("开启事务失败", err);
            std::string upd = "UPDATE forum_reply SET status=1 WHERE id=" + std::to_string(id) +
                              " AND status=0";
            if (mysql_query(&mysql_, upd.c_str()) != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("删除回复失败", err);
            }
            const bool changed = mysql_affected_rows(&mysql_) > 0;
            if (!changed)
            {
                // 已经删过：保持幂等，别再减一次 reply_count
                mysql_query(&mysql_, "COMMIT");
                return true;
            }
            std::string post = "UPDATE forum_post SET reply_count=GREATEST(reply_count-1,0), "
                               "accepted_reply_id=IF(accepted_reply_id=" + std::to_string(id) +
                               ",0,accepted_reply_id) WHERE id=" + std::to_string(post_id);
            if (mysql_query(&mysql_, post.c_str()) != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("更新主题回复数失败", err);
            }
            if (mysql_query(&mysql_, "COMMIT") != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("提交事务失败", err);
            }
            return true;
        }

        bool IncrementView(uint64_t id)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE forum_post SET view_count=view_count+1 WHERE id=" +
                              std::to_string(id);
            return mysql_query(&mysql_, sql.c_str()) == 0;
        }


        // ==================== F3：点赞 / 采纳 / 我的主题 ====================

        bool IsLiked(uint64_t user_id, int target_type, uint64_t target_id)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return CountWhereLocked("SELECT COUNT(*) FROM forum_like WHERE user_id=" +
                                    std::to_string(user_id) + " AND target_type=" +
                                    std::to_string(target_type) + " AND target_id=" +
                                    std::to_string(target_id)) > 0;
        }

        // 点赞/取消点赞：同一用户对同一对象切换，计数在事务内维护
        bool ToggleLike(uint64_t user_id, int target_type, uint64_t target_id,
                        bool *liked, int *like_count, std::string *err)
        {
            if (target_type != 1 && target_type != 2)
                return Fail("未知的点赞对象", err);
            const std::string table = target_type == 1 ? "forum_post" : "forum_reply";
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "START TRANSACTION") != 0)
                return Fail("开启事务失败", err);

            // 锁住目标行，避免并发自增丢失
            std::string lock_sql = "SELECT like_count FROM " + table + " WHERE id=" +
                                   std::to_string(target_id) + " FOR UPDATE";
            if (mysql_query(&mysql_, lock_sql.c_str()) != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("查询点赞对象失败", err);
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("读取点赞对象失败", err);
            }
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                mysql_free_result(res);
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("点赞对象不存在", err);
            }
            int count = atoi(row[0] ? row[0] : "0");
            mysql_free_result(res);

            std::string key = " WHERE user_id=" + std::to_string(user_id) +
                              " AND target_type=" + std::to_string(target_type) +
                              " AND target_id=" + std::to_string(target_id);
            std::string ins = "INSERT IGNORE INTO forum_like(user_id,target_type,target_id) VALUES(" +
                              std::to_string(user_id) + "," + std::to_string(target_type) + "," +
                              std::to_string(target_id) + ")";
            if (mysql_query(&mysql_, ins.c_str()) != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("写入点赞失败", err);
            }
            const bool added = mysql_affected_rows(&mysql_) > 0;
            std::string upd;
            if (added)
            {
                upd = "UPDATE " + table + " SET like_count=like_count+1 WHERE id=" +
                      std::to_string(target_id);
                count += 1;
                *liked = true;
            }
            else
            {
                std::string del = "DELETE FROM forum_like" + key;
                if (mysql_query(&mysql_, del.c_str()) != 0)
                {
                    mysql_query(&mysql_, "ROLLBACK");
                    return Fail("取消点赞失败", err);
                }
                upd = "UPDATE " + table + " SET like_count=GREATEST(like_count-1,0) WHERE id=" +
                      std::to_string(target_id);
                count = count > 0 ? count - 1 : 0;
                *liked = false;
            }
            if (mysql_query(&mysql_, upd.c_str()) != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("更新点赞数失败", err);
            }
            if (mysql_query(&mysql_, "COMMIT") != 0)
            {
                mysql_query(&mysql_, "ROLLBACK");
                return Fail("提交事务失败", err);
            }
            *like_count = count;
            return true;
        }

        // 采纳：只更新指针，权限与回复归属由控制层校验
        bool SetAccepted(uint64_t post_id, uint64_t reply_id, uint64_t author_id, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE forum_post SET accepted_reply_id=" + std::to_string(reply_id) +
                              " WHERE id=" + std::to_string(post_id) +
                              " AND author_id=" + std::to_string(author_id) +
                              " AND kind=0 AND status=0";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("采纳答案失败", err);
            if (mysql_affected_rows(&mysql_) > 0)
                return true;
            // 选择同一条回复时 affected=0，再确认一次当前值
            return CountWhereLocked("SELECT COUNT(*) FROM forum_post WHERE id=" +
                                    std::to_string(post_id) + " AND author_id=" +
                                    std::to_string(author_id) + " AND kind=0 AND status=0 AND accepted_reply_id=" +
                                    std::to_string(reply_id)) > 0;
        }

        bool ListPostsByAuthor(uint64_t user_id, int page, int page_size,
                               std::vector<PostRow> *out, int *total)
        {
            if (page < 1)
                page = 1;
            if (page_size < 1 || page_size > 100)
                page_size = 20;
            std::lock_guard<std::mutex> lock(mtx_);
            const std::string where = "p.author_id=" + std::to_string(user_id) + " AND p.status=0";
            *total = static_cast<int>(CountWhereLocked("SELECT COUNT(*) FROM forum_post p WHERE " + where));
            std::string sql = PostSelect() + " WHERE " + where + " ORDER BY p.last_active_time DESC, p.id DESC LIMIT " +
                              std::to_string((page - 1) * page_size) + "," + std::to_string(page_size);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询我的主题失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取我的主题失败", nullptr);
            FillPosts(res, out);
            mysql_free_result(res);
            return true;
        }

        bool ListRepliesByAuthor(uint64_t user_id, int page, int page_size,
                                 std::vector<MineReply> *out, int *total)
        {
            if (page < 1)
                page = 1;
            if (page_size < 1 || page_size > 100)
                page_size = 20;
            std::lock_guard<std::mutex> lock(mtx_);
            const std::string where = "r.author_id=" + std::to_string(user_id) +
                                      " AND r.status=0 AND p.status=0";
            *total = static_cast<int>(CountWhereLocked(
                "SELECT COUNT(*) FROM forum_reply r JOIN forum_post p ON p.id=r.post_id WHERE " + where));
            std::string sql = "SELECT r.id, r.post_id, p.title, r.body, r.like_count, r.create_time "
                              "FROM forum_reply r JOIN forum_post p ON p.id=r.post_id WHERE " +
                              where + " ORDER BY r.id DESC LIMIT " +
                              std::to_string((page - 1) * page_size) + "," + std::to_string(page_size);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询我的回复失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取我的回复失败", nullptr);
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                unsigned long *lens = mysql_fetch_lengths(res);
                MineReply r;
                r.id = StrToU64(row[0]);
                r.post_id = StrToU64(row[1]);
                r.post_title = Cell(row, lens, 2);
                r.body = Cell(row, lens, 3);
                r.like_count = atoi(row[4] ? row[4] : "0");
                r.create_time = Cell(row, lens, 5);
                out->push_back(r);
            }
            mysql_free_result(res);
            return true;
        }

    private:
        long long CountWhere(const std::string &sql)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return CountWhereLocked(sql);
        }

        long long CountWhereLocked(const std::string &sql)
        {
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return -1;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            long long n = (row != nullptr && row[0] != nullptr) ? atoll(row[0]) : 0;
            mysql_free_result(res);
            return n;
        }

        bool ListTop(int limit, const std::string &order, std::vector<PostRow> *out)
        {
            if (limit < 1 || limit > 100)
                limit = 10;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = PostSelect() + " WHERE p.status=0 ORDER BY " + order +
                              " LIMIT " + std::to_string(limit);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return Fail("查询主题失败", nullptr);
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return Fail("读取主题结果失败", nullptr);
            FillPosts(res, out);
            mysql_free_result(res);
            return true;
        }

        static std::string PostSelect()
        {
            return "SELECT p.id, p.board_id, IFNULL(b.slug,''), IFNULL(b.name,''), "
                   "p.question_number, p.kind, p.title, u.username, p.reply_count, p.like_count, "
                   "p.view_count, p.is_pinned, p.is_featured, p.accepted_reply_id, "
                   "p.last_active_time, p.create_time "
                   "FROM forum_post p JOIN user u ON u.id=p.author_id "
                   "LEFT JOIN forum_board b ON b.id=p.board_id";
        }

        static void FillPosts(MYSQL_RES *res, std::vector<PostRow> *out)
        {
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                unsigned long *lens = mysql_fetch_lengths(res);
                PostRow p;
                p.id = StrToU64(row[0]);
                p.board_id = StrToU64(row[1]);
                p.board_slug = Cell(row, lens, 2);
                p.board_name = Cell(row, lens, 3);
                p.question_number = Cell(row, lens, 4);
                p.kind = atoi(row[5] ? row[5] : "0");
                p.title = Cell(row, lens, 6);
                p.author_name = Cell(row, lens, 7);
                p.reply_count = atoi(row[8] ? row[8] : "0");
                p.like_count = atoi(row[9] ? row[9] : "0");
                p.view_count = atoi(row[10] ? row[10] : "0");
                p.is_pinned = atoi(row[11] ? row[11] : "0");
                p.is_featured = atoi(row[12] ? row[12] : "0");
                p.has_accepted = StrToU64(row[13]) != 0;
                p.last_active_time = Cell(row, lens, 14);
                p.create_time = Cell(row, lens, 15);
                out->push_back(p);
            }
        }

        // 调用方必须已持锁
        std::string Escape(const std::string &in)
        {
            if (in.empty())
                return "";
            std::vector<char> buf(in.size() * 2 + 1, 0);
            unsigned long n = mysql_real_escape_string(&mysql_, buf.data(), in.c_str(),
                                                       static_cast<unsigned long>(in.size()));
            return std::string(buf.data(), n);
        }

        static std::string Cell(MYSQL_ROW row, unsigned long *lens, int idx)
        {
            if (row[idx] == nullptr)
                return "";
            return std::string(row[idx], lens != nullptr ? lens[idx] : std::strlen(row[idx]));
        }

        static uint64_t StrToU64(const char *s)
        {
            if (s == nullptr)
                return 0;
            return static_cast<uint64_t>(strtoull(s, nullptr, 10));
        }

        bool Fail(const char *what, std::string *err)
        {
            std::string msg = std::string(what) + ": " + mysql_error(&mysql_);
            LOG(ERROR) << msg << "\n";
            if (err != nullptr)
                *err = msg;
            return false;
        }

        MYSQL mysql_;
        std::mutex mtx_;
    };
}
