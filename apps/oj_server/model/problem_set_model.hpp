#pragma once
// 题单（M4-2）MySQL 访问层。
//
// 两张表：problem_set（题单元信息）、problem_set_item（题目 + 展示顺序）。
// 每日一题不落库：由 control 按日期从 status=0 的题号里确定性选取，避免每天写库。
//
// 约定：所有字符串入 SQL 前必须过 Escape()；方法返回 false 表示内部错误（已打日志），
// 业务性失败（题目不存在、重复添加）用 err 返回给 control 展示。
#include <string>
#include <vector>
#include <mutex>
#include <cstdlib>
#include <mysql/mysql.h>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "db_conf.hpp"

namespace ns_problem_set_model
{
    using namespace ns_log;

    struct ProblemSet
    {
        uint64_t id = 0;
        std::string title;
        std::string description;
        int is_public = 1;
        uint64_t created_by = 0;
        std::string create_time;
        std::string update_time;
        int item_count = 0;
    };

    struct SetItem
    {
        int number = 0;
        std::string title; // 题目被删/改号时为空的兜底
        std::string star;
        int status = 0; // problem.status：0 正常 / 1 已下线
        int position = 0;
    };

    class ProblemSetModel
    {
    public:
        ProblemSetModel()
        {
            mysql_init(&mysql_);
            mysql_options(&mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(problem_set): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            ns_db::ConfigureSession(&mysql_);
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }
        ~ProblemSetModel() { mysql_close(&mysql_); }

        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

        // 管理端：全部题单（含私有），keyword 过滤标题，按更新时间倒序。
        bool ListAll(const std::string &keyword, int page, int page_size,
                     std::vector<ProblemSet> *out, int *total)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string where = "WHERE 1=1";
            if (!keyword.empty())
                where += " AND title LIKE '%" + Escape(keyword) + "%'";
            std::string count_sql = "SELECT COUNT(*) FROM problem_set " + where;
            if (mysql_query(&mysql_, count_sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计题单失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            *total = row && row[0] ? std::atoi(row[0]) : 0;
            mysql_free_result(res);

            if (page < 1)
                page = 1;
            int offset = (page - 1) * page_size;
            std::string sql =
                "SELECT id, title, description, is_public, created_by, "
                "DATE_FORMAT(create_time,'%Y-%m-%d %H:%i:%s'), DATE_FORMAT(update_time,'%Y-%m-%d %H:%i:%s'), "
                "(SELECT COUNT(*) FROM problem_set_item i WHERE i.set_id = problem_set.id) "
                "FROM problem_set " + where +
                " ORDER BY update_time DESC, id DESC LIMIT " + std::to_string(page_size) +
                " OFFSET " + std::to_string(offset);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取题单列表失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                ProblemSet s;
                s.id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                s.title = row[1] ? row[1] : "";
                s.description = row[2] ? row[2] : "";
                s.is_public = row[3] ? std::atoi(row[3]) : 0;
                s.created_by = row[4] ? std::strtoull(row[4], nullptr, 10) : 0;
                s.create_time = row[5] ? row[5] : "";
                s.update_time = row[6] ? row[6] : "";
                s.item_count = row[7] ? std::atoi(row[7]) : 0;
                out->push_back(s);
            }
            mysql_free_result(res);
            return true;
        }

        // 公开首页/列表：只取公开题单，按更新时间倒序。
        bool ListPublic(int limit, std::vector<ProblemSet> *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT id, title, description, is_public, created_by, "
                "DATE_FORMAT(create_time,'%Y-%m-%d %H:%i:%s'), DATE_FORMAT(update_time,'%Y-%m-%d %H:%i:%s'), "
                "(SELECT COUNT(*) FROM problem_set_item i WHERE i.set_id = problem_set.id) "
                "FROM problem_set WHERE is_public=1 ORDER BY update_time DESC, id DESC LIMIT " +
                std::to_string(limit);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取公开题单失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                ProblemSet s;
                s.id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                s.title = row[1] ? row[1] : "";
                s.description = row[2] ? row[2] : "";
                s.is_public = row[3] ? std::atoi(row[3]) : 0;
                s.created_by = row[4] ? std::strtoull(row[4], nullptr, 10) : 0;
                s.create_time = row[5] ? row[5] : "";
                s.update_time = row[6] ? row[6] : "";
                s.item_count = row[7] ? std::atoi(row[7]) : 0;
                out->push_back(s);
            }
            mysql_free_result(res);
            return true;
        }

        bool Get(uint64_t id, ProblemSet *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT id, title, description, is_public, created_by, "
                "DATE_FORMAT(create_time,'%Y-%m-%d %H:%i:%s'), DATE_FORMAT(update_time,'%Y-%m-%d %H:%i:%s'), "
                "(SELECT COUNT(*) FROM problem_set_item i WHERE i.set_id = problem_set.id) "
                "FROM problem_set WHERE id=" + std::to_string(id) + " LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取题单失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            bool found = row != nullptr;
            if (found)
            {
                out->id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                out->title = row[1] ? row[1] : "";
                out->description = row[2] ? row[2] : "";
                out->is_public = row[3] ? std::atoi(row[3]) : 0;
                out->created_by = row[4] ? std::strtoull(row[4], nullptr, 10) : 0;
                out->create_time = row[5] ? row[5] : "";
                out->update_time = row[6] ? row[6] : "";
                out->item_count = row[7] ? std::atoi(row[7]) : 0;
            }
            mysql_free_result(res);
            return found;
        }

        bool Create(const std::string &title, const std::string &description, int is_public,
                    uint64_t created_by, std::string *err, uint64_t *new_id)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "INSERT INTO problem_set (title, description, is_public, created_by) VALUES ('" +
                Escape(title) + "', '" + Escape(description) + "', " + std::to_string(is_public ? 1 : 0) +
                ", " + std::to_string(created_by) + ")";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "创建题单失败: " << mysql_error(&mysql_) << "\n";
                if (err)
                    *err = "创建题单失败（数据库错误）";
                return false;
            }
            if (new_id)
                *new_id = static_cast<uint64_t>(mysql_insert_id(&mysql_));
            return true;
        }

        bool Update(uint64_t id, const std::string &title, const std::string &description, int is_public)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "UPDATE problem_set SET title='" + Escape(title) + "', description='" + Escape(description) +
                "', is_public=" + std::to_string(is_public ? 1 : 0) +
                " WHERE id=" + std::to_string(id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "更新题单失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        bool Delete(uint64_t id)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, ("DELETE FROM problem_set_item WHERE set_id=" + std::to_string(id)).c_str()) != 0)
            {
                LOG(ERROR) << "删除题单条目失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            if (mysql_query(&mysql_, ("DELETE FROM problem_set WHERE id=" + std::to_string(id)).c_str()) != 0)
            {
                LOG(ERROR) << "删除题单失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        bool Items(uint64_t set_id, std::vector<SetItem> *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT i.problem_number, COALESCE(p.title,''), COALESCE(p.star,''), COALESCE(p.status,1), i.position "
                "FROM problem_set_item i LEFT JOIN problem p ON p.number = i.problem_number "
                "WHERE i.set_id=" + std::to_string(set_id) + " ORDER BY i.position, i.problem_number";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取题单条目失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                SetItem it;
                it.number = row[0] ? std::atoi(row[0]) : 0;
                it.title = row[1] ? row[1] : "";
                it.star = row[2] ? row[2] : "";
                it.status = row[3] ? std::atoi(row[3]) : 1;
                it.position = row[4] ? std::atoi(row[4]) : 0;
                out->push_back(it);
            }
            mysql_free_result(res);
            return true;
        }

        // 加题：题目必须存在且未下线；重复加返回业务错误。
        bool AddItem(uint64_t set_id, int number, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string check = "SELECT number FROM problem WHERE number=" + std::to_string(number) +
                                " AND status=0 LIMIT 1";
            if (mysql_query(&mysql_, check.c_str()) != 0)
            {
                LOG(ERROR) << "校验题号失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            bool exists = mysql_fetch_row(res) != nullptr;
            mysql_free_result(res);
            if (!exists)
            {
                if (err)
                    *err = "题目不存在或已下线";
                return true;
            }
            int next_pos = 0;
            std::string pos_sql = "SELECT COALESCE(MAX(position)+1,0) FROM problem_set_item WHERE set_id=" +
                                  std::to_string(set_id);
            if (mysql_query(&mysql_, pos_sql.c_str()) == 0)
            {
                MYSQL_RES *r2 = mysql_store_result(&mysql_);
                if (r2 != nullptr)
                {
                    MYSQL_ROW row = mysql_fetch_row(r2);
                    next_pos = (row && row[0]) ? std::atoi(row[0]) : 0;
                    mysql_free_result(r2);
                }
            }
            std::string sql = "INSERT IGNORE INTO problem_set_item (set_id, problem_number, position) VALUES (" +
                              std::to_string(set_id) + ", " + std::to_string(number) + ", " +
                              std::to_string(next_pos) + ")";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "添加题单条目失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            if (mysql_affected_rows(&mysql_) == 0)
            {
                if (err)
                    *err = "这道题已经在题单里了";
                return true;
            }
            TouchLocked(set_id);
            return true;
        }

        bool RemoveItem(uint64_t set_id, int number)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "DELETE FROM problem_set_item WHERE set_id=" + std::to_string(set_id) +
                              " AND problem_number=" + std::to_string(number);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "移除题单条目失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            TouchLocked(set_id);
            return true;
        }

        // direction=-1 上移 / +1 下移；与相邻条目交换 position。
        bool MoveItem(uint64_t set_id, int number, int direction)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string cur_sql = "SELECT position FROM problem_set_item WHERE set_id=" + std::to_string(set_id) +
                                  " AND problem_number=" + std::to_string(number);
            if (mysql_query(&mysql_, cur_sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取题单位置失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                mysql_free_result(res);
                return true;
            }
            int pos = std::atoi(row[0]);
            mysql_free_result(res);

            std::string nb_sql;
            if (direction < 0)
                nb_sql = "SELECT problem_number, position FROM problem_set_item WHERE set_id=" +
                         std::to_string(set_id) + " AND position < " + std::to_string(pos) +
                         " ORDER BY position DESC LIMIT 1";
            else
                nb_sql = "SELECT problem_number, position FROM problem_set_item WHERE set_id=" +
                         std::to_string(set_id) + " AND position > " + std::to_string(pos) +
                         " ORDER BY position ASC LIMIT 1";
            if (mysql_query(&mysql_, nb_sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取相邻题单条目失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                mysql_free_result(res);
                return true; // 已经在头/尾
            }
            int nb_number = std::atoi(row[0]);
            int nb_pos = std::atoi(row[1]);
            mysql_free_result(res);

            std::string a = "UPDATE problem_set_item SET position=" + std::to_string(nb_pos) +
                            " WHERE set_id=" + std::to_string(set_id) +
                            " AND problem_number=" + std::to_string(number);
            std::string b = "UPDATE problem_set_item SET position=" + std::to_string(pos) +
                            " WHERE set_id=" + std::to_string(set_id) +
                            " AND problem_number=" + std::to_string(nb_number);
            mysql_query(&mysql_, "START TRANSACTION");
            bool ok = mysql_query(&mysql_, a.c_str()) == 0 && mysql_query(&mysql_, b.c_str()) == 0;
            if (ok)
                mysql_query(&mysql_, "COMMIT");
            else
                mysql_query(&mysql_, "ROLLBACK");
            if (!ok)
                LOG(ERROR) << "移动题单条目失败: " << mysql_error(&mysql_) << "\n";
            else
                TouchLocked(set_id);
            return ok;
        }

        // 公开详情页：当前用户在该题单里已 AC 的题号（匿名时调用方不查）。
        bool SolvedNumbers(uint64_t user_id, uint64_t set_id, std::vector<std::string> *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT DISTINCT s.question_number FROM submission s "
                "JOIN problem_set_item i ON i.problem_number = s.question_number "
                "WHERE i.set_id=" + std::to_string(set_id) +
                " AND s.user_id=" + std::to_string(user_id) +
                " AND s.state='done' AND s.verdict='AC' AND s.question_number <> 'TESTQ'";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取题单完成度失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
                out->push_back(row[0] ? row[0] : "");
            mysql_free_result(res);
            return true;
        }

        // 每日一题候选：所有未下线题号，升序。
        bool PublishedNumbers(std::vector<int> *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "SELECT number FROM problem WHERE status=0 ORDER BY number";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取每日一题候选失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
                out->push_back(row[0] ? std::atoi(row[0]) : 0);
            mysql_free_result(res);
            return true;
        }

        // 每日一题：只取标题/难度。
        bool ProblemTitle(int number, std::string *title, std::string *star)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "SELECT title, star FROM problem WHERE number=" + std::to_string(number) +
                              " AND status=0 LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取每日一题失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            bool found = row != nullptr;
            if (found)
            {
                *title = row[0] ? row[0] : "";
                *star = row[1] ? row[1] : "";
            }
            mysql_free_result(res);
            return found;
        }

        // 每日一题完成标记：该用户是否已 AC 这道题（不限定今天，题一直可做）。
        bool SolvedNumber(uint64_t user_id, int number, bool *done)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "SELECT 1 FROM submission WHERE user_id=" + std::to_string(user_id) +
                              " AND question_number='" + std::to_string(number) +
                              "' AND state='done' AND verdict='AC' LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取每日一题完成状态失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            *done = mysql_fetch_row(res) != nullptr;
            mysql_free_result(res);
            return true;
        }

        // 题目是否已在某公开题单里，用于首页"每日一题"跳转提示（可选）。
        bool TouchLocked(uint64_t set_id)
        {
            std::string sql = "UPDATE problem_set SET update_time=NOW() WHERE id=" + std::to_string(set_id);
            return mysql_query(&mysql_, sql.c_str()) == 0;
        }

    private:
        std::string Escape(const std::string &in)
        {
            std::string out(in.size() * 2 + 1, '\0');
            unsigned long n = mysql_real_escape_string(&mysql_, &out[0], in.data(),
                                                       static_cast<unsigned long>(in.size()));
            if (n == static_cast<unsigned long>(-1))
                return std::string();
            out.resize(n);
            return out;
        }

        MYSQL mysql_;
        std::mutex mtx_;
    };
}
