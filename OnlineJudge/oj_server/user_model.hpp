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

    // 管理端用户列表用的轻量结构：刻意不带 password_hash（列表页面完全不需要它）
    struct UserRow
    {
        uint64_t id = 0;
        std::string username;
        std::string email;
        int role = 0;
        int status = 0;
        std::string create_time;
    };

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
            ns_db::ApplySessionTz(&mysql_);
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

        // === P9：用户管理（管理端） ===
        // 按用户名模糊搜索 + 状态过滤（status_filter：-1 全部 / 0 正常 / 1 已封禁），分页。
        // total 回传满足条件的总条数，页面用它画上一页/下一页。
        bool ListUsers(const std::string &keyword, int status_filter, int page, int page_size,
                       std::vector<UserRow> *out, int *total)
        {
            if (page_size < 1)
                page_size = 1;
            if (page_size > 200)
                page_size = 200;
            if (page < 1)
                page = 1;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string where;
            std::vector<std::string> conds;
            if (!keyword.empty())
            {
                char esc[512] = {0};
                mysql_real_escape_string(&mysql_, esc, keyword.c_str(), (unsigned long)keyword.size());
                conds.push_back("username LIKE '%" + std::string(esc) + "%'");
            }
            if (status_filter == 0 || status_filter == 1)
                conds.push_back("status=" + std::to_string(status_filter));
            if (!conds.empty())
            {
                where = " WHERE ";
                for (size_t i = 0; i < conds.size(); i++)
                {
                    if (i != 0)
                        where += " AND ";
                    where += conds[i];
                }
            }

            std::string count_sql = "SELECT COUNT(*) FROM user" + where;
            if (mysql_query(&mysql_, count_sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计用户数失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *cres = mysql_store_result(&mysql_);
            if (cres == nullptr)
                return false;
            MYSQL_ROW crow = mysql_fetch_row(cres);
            *total = (crow && crow[0]) ? std::atoi(crow[0]) : 0;
            mysql_free_result(cres);

            int max_page = (*total + page_size - 1) / page_size;
            if (max_page < 1)
                max_page = 1;
            if (page > max_page)
                page = max_page;

            std::string sql =
                "SELECT id, username, email, role, status, create_time FROM user" + where +
                " ORDER BY id DESC LIMIT " + std::to_string(page_size) +
                " OFFSET " + std::to_string((page - 1) * page_size);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询用户列表失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                UserRow u;
                u.id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                u.username = row[1] ? row[1] : "";
                u.email = row[2] ? row[2] : "";
                u.role = row[3] ? std::atoi(row[3]) : 0;
                u.status = row[4] ? std::atoi(row[4]) : 0;
                u.create_time = row[5] ? row[5] : "";
                out->push_back(u);
            }
            mysql_free_result(res);
            return true;
        }

        bool SetRole(uint64_t id, int role)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE user SET role=" + std::to_string(role ? 1 : 0) +
                              " WHERE id=" + std::to_string(id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "修改用户角色失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return mysql_affected_rows(&mysql_) > 0;
        }

        bool SetStatus(uint64_t id, int status)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE user SET status=" + std::to_string(status ? 1 : 0) +
                              " WHERE id=" + std::to_string(id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "修改用户状态失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return mysql_affected_rows(&mysql_) > 0;
        }

        // 数还有几个可用管理员：降权/封禁前用，防止把最后一个管理员弄没
        int CountActiveAdmins()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "SELECT COUNT(*) FROM user WHERE role=1 AND status=0") != 0)
                return -1;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            int n = (row && row[0]) ? std::atoi(row[0]) : -1;
            mysql_free_result(res);
            return n;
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