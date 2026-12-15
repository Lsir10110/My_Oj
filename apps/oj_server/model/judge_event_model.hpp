#pragma once
// D3-a：判题后端请求失败事件（短期诊断数据）。
// 只记录"失败尝试"，成功判题不写事件；写入失败只记日志，绝不影响判题主流程。
#include <string>
#include <sstream>
#include <cstdlib>
#include <vector>
#include <mutex>
#include <mysql/mysql.h>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "db_conf.hpp"

namespace ns_judge_event_model
{
    using namespace ns_log;

    struct JudgeEvent
    {
        uint64_t id = 0;
        uint64_t submission_id = 0;
        int judge_attempt = 0;
        std::string event_type;
        std::string machine;
        std::string code;
        std::string detail;
        std::string create_time;
    };

    class JudgeEventModel
    {
    public:
        JudgeEventModel()
        {
            mysql_init(&mysql_);
            mysql_options(&mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(judge_event): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            ns_db::ConfigureSession(&mysql_);
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }

        ~JudgeEventModel()
        {
            mysql_close(&mysql_);
        }

        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

        // 写入一次后端失败尝试。submission_id=0 表示同步请求还没有提交记录。
        bool Insert(uint64_t submission_id, int judge_attempt, const std::string &event_type,
                    const std::string &machine, const std::string &code, const std::string &detail)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "INSERT INTO judge_event(submission_id, judge_attempt, event_type, machine, code, detail) VALUES(" +
                std::to_string(submission_id) + ", " + std::to_string(judge_attempt) + ", '" +
                Escape(TruncateUtf8(event_type, 24)) + "', '" +
                Escape(TruncateUtf8(machine, 64)) + "', '" +
                Escape(TruncateUtf8(code, 32)) + "', '" +
                Escape(TruncateUtf8(detail, 255)) + "')";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(WARNING) << "写入判题事件失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 近 window_sec 秒内某类事件条数；event_type 为空时统计全部类型。
        bool CountSince(int window_sec, const std::string &event_type, int *out)
        {
            if (out == nullptr)
                return false;
            if (window_sec < 0)
                window_sec = 0;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT COUNT(*) FROM judge_event WHERE create_time >= NOW() - INTERVAL " +
                std::to_string(window_sec) + " SECOND";
            if (!event_type.empty())
                sql += " AND event_type='" + Escape(event_type) + "'";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计判题事件失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            *out = (row && row[0]) ? std::atoi(row[0]) : 0;
            mysql_free_result(res);
            return true;
        }

        // 最近若干条后端失败事件（指标页诊断用）。
        bool RecentFailures(int limit, std::vector<JudgeEvent> *out)
        {
            return Recent(limit, out, "backend_fail");
        }

        // 删除早于 days 天前的事件；单轮最多 limit 条，避免长事务/长锁。
        // 返回删除条数（出错返回 -1）。
        int DeleteBefore(int days, int limit = 10000)
        {
            if (days <= 0)
                return 0;
            if (limit < 1)
                limit = 1;
            if (limit > 10000)
                limit = 10000;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "DELETE FROM judge_event WHERE create_time < NOW() - INTERVAL " +
                              std::to_string(days) + " DAY ORDER BY id LIMIT " + std::to_string(limit);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "清理判题事件失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            return static_cast<int>(mysql_affected_rows(&mysql_));
        }

        // 最近 limit 条事件（可按 event_type 过滤）。limit 夹到 [1, 200]。
        bool Recent(int limit, std::vector<JudgeEvent> *out, const std::string &event_type = "")
        {
            if (out == nullptr)
                return false;
            if (limit < 1)
                limit = 1;
            if (limit > 200)
                limit = 200;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT id, submission_id, judge_attempt, event_type, machine, code, detail, create_time "
                "FROM judge_event";
            if (!event_type.empty())
                sql += " WHERE event_type='" + Escape(event_type) + "'";
            sql += " ORDER BY id DESC LIMIT " + std::to_string(limit);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询判题事件失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                JudgeEvent e;
                e.id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                e.submission_id = row[1] ? std::strtoull(row[1], nullptr, 10) : 0;
                e.judge_attempt = row[2] ? std::atoi(row[2]) : 0;
                e.event_type = row[3] ? row[3] : "";
                e.machine = row[4] ? row[4] : "";
                e.code = row[5] ? row[5] : "";
                e.detail = row[6] ? row[6] : "";
                e.create_time = row[7] ? row[7] : "";
                out->push_back(e);
            }
            mysql_free_result(res);
            return true;
        }

    private:
        static std::string TruncateUtf8(const std::string &s, size_t limit)
        {
            if (s.size() <= limit)
                return s;
            size_t n = limit;
            while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
                --n;
            return s.substr(0, n);
        }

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
