#pragma once
// 用户数据的 MySQL 访问层（风格对齐 oj_model.hpp）
#include <iostream>
#include <string>
#include <cstdlib>
#include <mutex>
#include <mysql/mysql.h>
#include "../comm/Log.hpp"
#include "db_conf.hpp"

namespace ns_user_model
{
    using namespace ns_log;

    struct User
    {
        uint64_t id = 0;
        std::string username;
        std::string password_hash;
        std::string email;
        int role = 0;
        int status = 0;
        std::string create_time;
    };

    // 数据库连接配置统一在 db_conf.hpp（用户表 / 提交记录表共用一份）
    using ns_db::db_host;
    using ns_db::db_port;
    using ns_db::db_user;
    using ns_db::db_passwd;
    using ns_db::db_name;

    class UserModel
    {
    public:
        UserModel()
        {
            mysql_init(&mysql_);
            mysql_options(&mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4"); // 防中文乱码
            if (mysql_real_connect(&mysql_, db_host.c_str(), db_user.c_str(), db_passwd.c_str(),
                                   db_name.c_str(), db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败: " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            LOG(INFO) << "连接MySQL成功\n";
        }
        ~UserModel()
        {
            mysql_close(&mysql_);
        }

        // 新增用户。返回值: 0成功 / 1用户名已存在 / -1内部错误
        int Insert(const User &u)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            // 用户名在业务层已做正则白名单，这里再做转义双保险
            char esc_name[128] = {0};
            mysql_real_escape_string(&mysql_, esc_name, u.username.c_str(), (unsigned long)u.username.size());
            char esc_email[256] = {0};
            mysql_real_escape_string(&mysql_, esc_email, u.email.c_str(), (unsigned long)u.email.size());
            // password_hash 只含 hex 与 '$'，无注入风险 
            std::string sql = "INSERT INTO user(username, password_hash, email) VALUES('" +
                              std::string(esc_name) + "', '" + u.password_hash + "', '" +
                              std::string(esc_email) + "')";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                if (mysql_errno(&mysql_) == 1062) // UNIQUE 冲突 = 用户名已存在
                    return 1;
                LOG(ERROR) << "插入用户失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            return 0;
        }

        // 按 id 查询（管理鉴权用：角色必须现查库，不能信 JWT 里的快照）
        bool SelectById(uint64_t id, User *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT id, username, password_hash, email, role, status, create_time "
                "FROM user WHERE id=" + std::to_string(id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "按 id 查询用户失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                mysql_free_result(res);
                return false; // 用户不存在（比如注册后被删）
            }
            out->id = std::strtoull(row[0], nullptr, 10);
            out->username = row[1] ? row[1] : "";
            out->password_hash = row[2] ? row[2] : "";
            out->email = row[3] ? row[3] : "";
            out->role = row[4] ? std::atoi(row[4]) : 0;
            out->status = row[5] ? std::atoi(row[5]) : 0;
            out->create_time = row[6] ? row[6] : "";
            mysql_free_result(res);
            return true;
        }

        // 按用户名查询。查到返回 true 并填充 out
        bool SelectByName(const std::string &username, User *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_name[128] = {0};
            mysql_real_escape_string(&mysql_, esc_name, username.c_str(), (unsigned long)username.size());
            std::string sql =
                "SELECT id, username, password_hash, email, role, status, create_time "
                "FROM user WHERE username='" + std::string(esc_name) + "'";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询用户失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                mysql_free_result(res);
                return false; // 用户不存在
            }
            out->id = std::strtoull(row[0], nullptr, 10);
            out->username = row[1] ? row[1] : "";
            out->password_hash = row[2] ? row[2] : "";
            out->email = row[3] ? row[3] : "";
            out->role = row[4] ? std::atoi(row[4]) : 0;
            out->status = row[5] ? std::atoi(row[5]) : 0;
            out->create_time = row[6] ? row[6] : "";
            mysql_free_result(res);
            return true;
        }

    private:
        MYSQL mysql_;
        std::mutex mtx_; // 同一条 MySQL 连接不能被多线程并发使用，cpp-httplib 是多线程的，必须加锁
    };
}