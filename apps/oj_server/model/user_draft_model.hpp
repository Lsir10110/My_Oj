#pragma once
// 用户草稿（M4-4a / A1）MySQL 访问层。
//
// 一个用户一道题一种语言一份草稿，主键 (user_id, question_number, language)。
// 约定：字符串入 SQL 前必须过 Escape()；返回 false 表示内部错误（已打日志）。
// 草稿正文可能很大（≤64KB），查询时只按用户 + 题号 + 语言精确取，不做全表扫描。
#include <string>
#include <vector>
#include <mutex>
#include <cstdlib>
#include <mysql/mysql.h>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "db_conf.hpp"

namespace ns_user_draft_model
{
    using namespace ns_log;

    struct Draft
    {
        bool exists = false;
        uint64_t user_id = 0;
        int number = 0;
        std::string language;
        std::string code;
        std::string updated_at;
    };

    class UserDraftModel
    {
    public:
        UserDraftModel()
        {
            mysql_init(&mysql_);
            mysql_options(&mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(user_draft): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            ns_db::ConfigureSession(&mysql_);
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }
        ~UserDraftModel() { mysql_close(&mysql_); }

        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

        // 题目是否存在（只允许给真实题号存草稿，避免脏数据）。
        bool ProblemExists(int number, bool *exists)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "SELECT 1 FROM problem WHERE number='" + std::to_string(number) + "' LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取题目失败(user_draft): " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            *exists = mysql_fetch_row(res) != nullptr;
            mysql_free_result(res);
            return true;
        }

        // 取草稿；不存在不算错误（exists=false）。
        bool Get(uint64_t user_id, int number, const std::string &language, Draft *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string elang;
            if (!Escape(language, &elang))
                return false;
            std::string sql =
                "SELECT code, DATE_FORMAT(updated_at,'%Y-%m-%dT%H:%i:%s') FROM user_draft "
                "WHERE user_id=" + std::to_string(user_id) +
                " AND question_number='" + std::to_string(number) +
                "' AND language='" + elang + "' LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取草稿失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                out->exists = false;
                mysql_free_result(res);
                return true;
            }
            out->exists = true;
            out->user_id = user_id;
            out->number = number;
            out->language = language;
            out->code = row[0] ? row[0] : "";
            out->updated_at = row[1] ? row[1] : "";
            mysql_free_result(res);
            return true;
        }

        // 保存（覆盖写）；返回后 updated_at 为数据库时间。
        bool Save(uint64_t user_id, int number, const std::string &language,
                  const std::string &code, std::string *updated_at)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string ecode, elang;
            if (!Escape(code, &ecode) || !Escape(language, &elang))
                return false;
            std::string sql =
                "INSERT INTO user_draft (user_id, question_number, language, code) VALUES (" +
                std::to_string(user_id) + ",'" + std::to_string(number) + "','" + elang +
                "','" + ecode + "') "
                "ON DUPLICATE KEY UPDATE code=VALUES(code), updated_at=NOW()";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "保存草稿失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            std::string q =
                "SELECT DATE_FORMAT(updated_at,'%Y-%m-%dT%H:%i:%s') FROM user_draft "
                "WHERE user_id=" + std::to_string(user_id) +
                " AND question_number='" + std::to_string(number) +
                "' AND language='" + elang + "' LIMIT 1";
            if (mysql_query(&mysql_, q.c_str()) != 0)
            {
                LOG(ERROR) << "读取草稿时间失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            *updated_at = (row != nullptr && row[0]) ? row[0] : "";
            mysql_free_result(res);
            return true;
        }

        bool Delete(uint64_t user_id, int number, const std::string &language)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string elang;
            if (!Escape(language, &elang))
                return false;
            std::string sql =
                "DELETE FROM user_draft WHERE user_id=" + std::to_string(user_id) +
                " AND question_number='" + std::to_string(number) +
                "' AND language='" + elang + "'";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "删除草稿失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 单用户草稿份数（配额校验）。
        bool CountByUser(uint64_t user_id, int *count)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "SELECT COUNT(*) FROM user_draft WHERE user_id=" + std::to_string(user_id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计草稿数量失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            *count = (row != nullptr && row[0]) ? std::atoi(row[0]) : 0;
            mysql_free_result(res);
            return true;
        }

    private:
        bool Escape(const std::string &in, std::string *out)
        {
            std::string buf(in.size() * 2 + 1, '\0');
            unsigned long n = mysql_real_escape_string(&mysql_, &buf[0], in.data(),
                                                       static_cast<unsigned long>(in.size()));
            if (n == static_cast<unsigned long>(-1))
            {
                LOG(ERROR) << "草稿转义失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            buf.resize(n);
            *out = buf;
            return true;
        }

        MYSQL mysql_;
        std::mutex mtx_;
    };
} // namespace ns_user_draft_model
