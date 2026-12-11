// 管理端操作审计（P7）
//
// 只做两件事：写一条日志、按时间倒序列出最近若干条。
// 设计上"尽力而为"：写日志失败不能让管理操作本身失败（否则删个题还删不掉了），
// 但失败会打 ERROR 日志，留痕。
#ifndef __ADMIN_LOG_MODEL_HPP__
#define __ADMIN_LOG_MODEL_HPP__

#include <mysql/mysql.h>
#include <mutex>
#include <string>
#include <vector>

#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "db_conf.hpp"

namespace ns_admin_log_model
{
    using namespace ns_log;

    struct AdminLogEntry
    {
        long long id = 0;
        uint64_t admin_id = 0;
        std::string admin_name;
        std::string action;
        std::string target;
        std::string detail;
        std::string ip;
        std::string create_time;
    };

    // 审计日志的过滤条件。空字符串 / -1 表示"这一项不过滤"。
    struct LogQuery
    {
        std::string action;
        std::string admin_name;
        std::string target;
        std::string from_date; // YYYY-MM-DD
        std::string to_date;   // YYYY-MM-DD，含当天
        int page = 1;          // 从 1 开始
        int page_size = 50;
    };

    class AdminLogModel
    {
    public:
        AdminLogModel()
        {
            mysql_init(&mysql_);
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(admin_log): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            mysql_set_character_set(&mysql_, "utf8mb4");
            LOG(INFO) << "连接MySQL成功(admin_log)\n";
            // DB 自愈：注册本连接的存活探测，mysqld 重启后由 main 的看护线程重启进程
            ns_db::ConfigureSession(&mysql_);
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }

        // 供 DB 看护线程探测连接是否仍有效（mysql_ping 失效返回非 0，不自动重连）
        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

        bool Insert(const AdminLogEntry &e)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "INSERT INTO admin_log(admin_id,admin_name,action,target,detail,ip) VALUES(" +
                std::to_string(e.admin_id) + ",'" + Escape(e.admin_name) + "','" + Escape(e.action) +
                "','" + Escape(e.target) + "','" + Escape(e.detail) + "','" + Escape(e.ip) + "')";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "写管理审计日志失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 过滤 + 分页。total 回传"满足条件的总条数"，页面据此画上一页/下一页。
        bool ListFiltered(const LogQuery &q, std::vector<AdminLogEntry> *out, int *total)
        {
            int page_size = q.page_size;
            if (page_size < 1)
                page_size = 1;
            if (page_size > 200)
                page_size = 200;
            int page = q.page < 1 ? 1 : q.page;
            std::lock_guard<std::mutex> lock(mtx_);

            std::string where = BuildWhere(q);
            std::string count_sql = "SELECT COUNT(*) FROM admin_log" + where;
            if (mysql_query(&mysql_, count_sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计审计日志失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *cres = mysql_store_result(&mysql_);
            if (cres == nullptr)
                return false;
            MYSQL_ROW crow = mysql_fetch_row(cres);
            *total = (crow && crow[0]) ? std::atoi(crow[0]) : 0;
            mysql_free_result(cres);

            // 页码越界时夹回最后一页，避免翻到空白页
            int max_page = (*total + page_size - 1) / page_size;
            if (max_page < 1)
                max_page = 1;
            if (page > max_page)
                page = max_page;

            std::string sql =
                "SELECT id,admin_id,admin_name,action,target,detail,ip,create_time FROM admin_log" + where +
                " ORDER BY id DESC LIMIT " + std::to_string(page_size) +
                " OFFSET " + std::to_string((page - 1) * page_size);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询管理审计日志失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                AdminLogEntry e;
                e.id = row[0] ? strtoll(row[0], nullptr, 10) : 0;
                e.admin_id = row[1] ? strtoull(row[1], nullptr, 10) : 0;
                e.admin_name = row[2] ? row[2] : "";
                e.action = row[3] ? row[3] : "";
                e.target = row[4] ? row[4] : "";
                e.detail = row[5] ? row[5] : "";
                e.ip = row[6] ? row[6] : "";
                e.create_time = row[7] ? row[7] : "";
                out->push_back(e);
            }
            mysql_free_result(res);
            return true;
        }

        bool ListRecent(int limit, std::vector<AdminLogEntry> *out)
        {
            if (limit < 1)
                limit = 1;
            if (limit > 500)
                limit = 500;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT id,admin_id,admin_name,action,target,detail,ip,create_time FROM admin_log "
                "ORDER BY id DESC LIMIT " + std::to_string(limit);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询管理审计日志失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                AdminLogEntry e;
                e.id = row[0] ? strtoll(row[0], nullptr, 10) : 0;
                e.admin_id = row[1] ? strtoull(row[1], nullptr, 10) : 0;
                e.admin_name = row[2] ? row[2] : "";
                e.action = row[3] ? row[3] : "";
                e.target = row[4] ? row[4] : "";
                e.detail = row[5] ? row[5] : "";
                e.ip = row[6] ? row[6] : "";
                e.create_time = row[7] ? row[7] : "";
                out->push_back(e);
            }
            mysql_free_result(res);
            return true;
        }

        // 留存策略：删除 create_time 早于 days 天前的审计记录，返回删除条数。
        // days<=0 表示不清理（调用方负责判断）。
        int DeleteBefore(int days)
        {
            if (days <= 0)
                return 0;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "DELETE FROM admin_log WHERE create_time < NOW() - INTERVAL " +
                              std::to_string(days) + " DAY";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "清理审计日志失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            return static_cast<int>(mysql_affected_rows(&mysql_));
        }

    private:
        // 所有条件都用 AND 拼；日期只接受 YYYY-MM-DD 形状的输入（严格校验后直接进 SQL，不做字符串拼接外的转义）
        std::string BuildWhere(const LogQuery &q)
        {
            std::vector<std::string> conds;
            if (!q.action.empty())
                conds.push_back("action='" + Escape(q.action) + "'");
            if (!q.admin_name.empty())
                conds.push_back("admin_name LIKE '%" + Escape(q.admin_name) + "%'");
            if (!q.target.empty())
                conds.push_back("target LIKE '%" + Escape(q.target) + "%'");
            if (IsDate(q.from_date))
                conds.push_back("create_time >= '" + q.from_date + " 00:00:00'");
            if (IsDate(q.to_date))
                conds.push_back("create_time < DATE_ADD('" + q.to_date + "', INTERVAL 1 DAY)");
            if (conds.empty())
                return "";
            std::string where = " WHERE ";
            for (size_t i = 0; i < conds.size(); i++)
            {
                if (i != 0)
                    where += " AND ";
                where += conds[i];
            }
            return where;
        }

        static bool IsDate(const std::string &s)
        {
            if (s.size() != 10 || s[4] != '-' || s[7] != '-')
                return false;
            for (size_t i = 0; i < s.size(); i++)
            {
                if (i == 4 || i == 7)
                    continue;
                if (s[i] < '0' || s[i] > '9')
                    return false;
            }
            return true;
        }

        std::string Escape(const std::string &in)
        {
            std::string out(in.size() * 2 + 1, '\0');
            unsigned long n = mysql_real_escape_string(&mysql_, &out[0], in.c_str(), in.size());
            out.resize(n);
            return out;
        }

        MYSQL mysql_;
        std::mutex mtx_;
    };
}

#endif
