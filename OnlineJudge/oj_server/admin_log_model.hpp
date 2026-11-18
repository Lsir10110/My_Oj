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

#include "../comm/Log.hpp"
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

    private:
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
