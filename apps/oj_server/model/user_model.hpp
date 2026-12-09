#pragma once
// 用户数据的 MySQL 访问层（风格对齐 oj_model.hpp）
//
// 第 47 轮（E0）：账号模型改成"用户名 + 注册手段（邮箱，预留手机号）+ 密码"。
//   邮箱是"登录凭据"而不是资料字段，所以存进 user_identity 表：
//     user_identity(user_id, type='email', value, verified, is_primary)
//   本文件里 User::email / User::verified 是"主邮箱"的投影，查询时 LEFT JOIN 出来。
#include <iostream>
#include <string>
#include <cstdlib>
#include <mutex>
#include <vector>
#include <mysql/mysql.h>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "db_conf.hpp"

namespace ns_user_model
{
    using namespace ns_log;

    struct User
    {
        uint64_t id = 0;
        std::string username;
        std::string password_hash;
        std::string email;        // 主邮箱（来自 user_identity，可能为空：老账号还没补）
        int verified = 0;         // 主邮箱是否已验证（0/1）
        int role = 0;
        int status = 0;
        int token_version = 0;    // 改密/重置时 +1，JWT 里的 tv 对不上即失效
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
            LOG(INFO) << "连接MySQL成功\n";
            // DB 自愈：注册本连接的存活探测，mysqld 重启后由 main 的看护线程重启进程
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }
        ~UserModel()
        {
            mysql_close(&mysql_);
        }

        // 供 DB 看护线程探测连接是否仍有效（mysql_ping 失效返回非 0，不自动重连）
        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

        // 注册：user 与主邮箱身份在同一个事务里写。
        // 返回 0 成功 / 1 用户名已存在 / 2 邮箱已被注册 / -1 内部错误
        int Register(const std::string &username, const std::string &password_hash,
                     const std::string &email, uint64_t *out_user_id = nullptr,
                     int email_verified = 0)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "START TRANSACTION") != 0)
            {
                LOG(ERROR) << "开启事务失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }

            char esc_name[256] = {0};
            char esc_email[512] = {0};
            mysql_real_escape_string(&mysql_, esc_name, username.c_str(), (unsigned long)username.size());
            mysql_real_escape_string(&mysql_, esc_email, email.c_str(), (unsigned long)email.size());

            // password_hash 只含 hex 与 '$'，无注入风险
            std::string sql = "INSERT INTO user(username, password_hash) VALUES('" +
                              std::string(esc_name) + "', '" + password_hash + "')";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                int err = mysql_errno(&mysql_);
                mysql_query(&mysql_, "ROLLBACK");
                if (err == 1062) // UNIQUE uk_username
                    return 1;
                LOG(ERROR) << "插入用户失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            uint64_t user_id = (uint64_t)mysql_insert_id(&mysql_);

            std::string sql2 = "INSERT INTO user_identity(user_id, type, value, verified, is_primary) "
                               "VALUES(" + std::to_string(user_id) + ", 'email', '" +
                               std::string(esc_email) + "', " + std::to_string(email_verified ? 1 : 0) + ", 1)";
            if (mysql_query(&mysql_, sql2.c_str()) != 0)
            {
                int err = mysql_errno(&mysql_);
                mysql_query(&mysql_, "ROLLBACK");
                if (err == 1062) // UNIQUE uk_type_value：该邮箱已被别的账号绑定
                    return 2;
                LOG(ERROR) << "插入用户身份失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }

            if (mysql_query(&mysql_, "COMMIT") != 0)
            {
                LOG(ERROR) << "提交事务失败: " << mysql_error(&mysql_) << "\n";
                mysql_query(&mysql_, "ROLLBACK");
                return -1;
            }
            if (out_user_id != nullptr)
                *out_user_id = user_id;
            return 0;
        }

        // 按 id 查询（管理鉴权用：角色必须现查库，不能信 JWT 里的快照）
        bool SelectById(uint64_t id, User *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return FetchOneLocked("u.id=" + std::to_string(id), out);
        }

        // 按用户名查询。
        bool SelectByName(const std::string &username, User *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc[256] = {0};
            mysql_real_escape_string(&mysql_, esc, username.c_str(), (unsigned long)username.size());
            return FetchOneLocked("u.username='" + std::string(esc) + "'", out);
        }

        // 按邮箱（主身份）查询：找回密码用。调用方负责先做 lower+trim 归一化。
        bool SelectByEmail(const std::string &email, User *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc[512] = {0};
            mysql_real_escape_string(&mysql_, esc, email.c_str(), (unsigned long)email.size());
            return FetchOneLocked(
                "i.type='email' AND i.value='" + std::string(esc) + "'", out);
        }

        // 登录用：含 '@' 当邮箱，否则当用户名（用户名规则 [A-Za-z0-9_] 天然不含 '@'，无歧义）
        bool SelectByAccount(const std::string &account, User *out)
        {
            if (account.find('@') != std::string::npos)
                return SelectByEmail(account, out);
            return SelectByName(account, out);
        }

        // 邮箱是否已被占用（注册前置检查，给出"邮箱已被注册"的明确提示）
        bool EmailExists(const std::string &email)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc[512] = {0};
            mysql_real_escape_string(&mysql_, esc, email.c_str(), (unsigned long)email.size());
            std::string sql = "SELECT 1 FROM user_identity WHERE type='email' AND value='" +
                              std::string(esc) + "' LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return false;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            bool exists = (mysql_fetch_row(res) != nullptr);
            mysql_free_result(res);
            return exists;
        }

        // 标记主邮箱已验证（验证链接点开时调用）
        bool SetIdentityVerified(uint64_t user_id)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE user_identity SET verified=1 WHERE user_id=" +
                              std::to_string(user_id) + " AND type='email' AND is_primary=1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "标记邮箱已验证失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return mysql_affected_rows(&mysql_) > 0;
        }

        // 换绑主邮箱（C-2）：把当前主邮箱的值原地替换成新地址，旧地址随即失效。
        // 调用方应先用 EmailExists 检查占用；唯一键冲突会在这里失败。
        bool ReplacePrimaryEmail(uint64_t user_id, const std::string &email, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc[512] = {0};
            mysql_real_escape_string(&mysql_, esc, email.c_str(), (unsigned long)email.size());
            std::string upd = "UPDATE user_identity SET value='" + std::string(esc) +
                              "', verified=1, is_primary=1 WHERE user_id=" + std::to_string(user_id) +
                              " AND type='email' AND is_primary=1";
            if (mysql_query(&mysql_, upd.c_str()) != 0)
            {
                if (err) *err = mysql_error(&mysql_);
                LOG(ERROR) << "换绑主邮箱失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            if (mysql_affected_rows(&mysql_) > 0)
                return true;
            std::string ins = "INSERT INTO user_identity(user_id, type, value, verified, is_primary) VALUES(" +
                              std::to_string(user_id) + ", 'email', '" + std::string(esc) + "', 1, 1)";
            if (mysql_query(&mysql_, ins.c_str()) != 0)
            {
                if (err) *err = mysql_error(&mysql_);
                LOG(ERROR) << "换绑主邮箱(插入)失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 改密/重置：写入新的密码哈希（调用方负责随后 BumpTokenVersion 踢掉旧会话）
        bool SetPassword(uint64_t id, const std::string &password_hash)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_hash[512] = {0};
            mysql_real_escape_string(&mysql_, esc_hash, password_hash.c_str(),
                                     (unsigned long)password_hash.size());
            std::string sql = "UPDATE user SET password_hash='" + std::string(esc_hash) +
                              "' WHERE id=" + std::to_string(id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "更新密码失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return mysql_affected_rows(&mysql_) > 0;
        }

        // 令牌版本 +1：改密/重置后旧 token 立即失效
        bool BumpTokenVersion(uint64_t id)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE user SET token_version=token_version+1 WHERE id=" +
                              std::to_string(id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "递增 token 版本失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return mysql_affected_rows(&mysql_) > 0;
        }

        // ---------- 登出黑名单（持久化，重启/多实例仍有效） ----------
        bool RevokeToken(const std::string &jti, long long expire_at, std::string *err = nullptr)
        {
            if (jti.empty())
                return true;
            std::lock_guard<std::mutex> lock(mtx_);
            char ebuf[sizeof(jti) * 2 + 1];
            unsigned long elen = mysql_real_escape_string(&mysql_, ebuf, jti.c_str(), jti.size());
            std::string sql = "INSERT IGNORE INTO revoked_token(jti,expire_at) VALUES('" +
                              std::string(ebuf, elen) + "',FROM_UNIXTIME(" +
                              std::to_string(expire_at) + "))";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                if (err)
                    *err = mysql_error(&mysql_);
                LOG(ERROR) << "写入登出黑名单失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            // 登出频率很低，顺手清掉过期行，表不会无限增长
            mysql_query(&mysql_, "DELETE FROM revoked_token WHERE expire_at <= NOW()");
            return true;
        }

        bool IsTokenRevoked(const std::string &jti)
        {
            if (jti.empty())
                return false;
            std::lock_guard<std::mutex> lock(mtx_);
            char ebuf[sizeof(jti) * 2 + 1];
            unsigned long elen = mysql_real_escape_string(&mysql_, ebuf, jti.c_str(), jti.size());
            const std::string sql = "SELECT 1 FROM revoked_token WHERE jti='" +
                                    std::string(ebuf, elen) + "' AND expire_at > NOW() LIMIT 1";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询登出黑名单失败: " << mysql_error(&mysql_) << "\n";
                return false; // 数据库故障时不放大成"全部会话失效"
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            const bool revoked = mysql_fetch_row(res) != nullptr;
            mysql_free_result(res);
            return revoked;
        }

        // === P9：用户管理（管理端） ===
        // 按用户名/邮箱模糊搜索 + 状态过滤（status_filter：-1 全部 / 0 正常 / 1 已封禁），分页。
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

            const std::string from =
                " FROM user u LEFT JOIN user_identity i "
                "ON i.user_id=u.id AND i.type='email' AND i.is_primary=1";

            std::string where;
            std::vector<std::string> conds;
            if (!keyword.empty())
            {
                char esc[512] = {0};
                mysql_real_escape_string(&mysql_, esc, keyword.c_str(), (unsigned long)keyword.size());
                conds.push_back("(u.username LIKE '%" + std::string(esc) +
                                "%' OR i.value LIKE '%" + std::string(esc) + "%')");
            }
            if (status_filter == 0 || status_filter == 1)
                conds.push_back("u.status=" + std::to_string(status_filter));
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

            std::string count_sql = "SELECT COUNT(*) " + from + where;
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

            std::string sql = "SELECT u.id, u.username, COALESCE(i.value,''), u.role, u.status, u.create_time" +
                              from + where +
                              " ORDER BY u.id DESC LIMIT " + std::to_string(page_size) +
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

    private:
        // 调用方必须已持 mtx_
        bool FetchOneLocked(const std::string &where, User *out)
        {
            std::string sql =
                "SELECT u.id, u.username, u.password_hash, COALESCE(i.value,''), "
                "COALESCE(i.verified,0), u.role, u.status, u.token_version, u.create_time "
                "FROM user u LEFT JOIN user_identity i "
                "ON i.user_id=u.id AND i.type='email' AND i.is_primary=1 "
                "WHERE " + where + " LIMIT 1";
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
            out->verified = row[4] ? std::atoi(row[4]) : 0;
            out->role = row[5] ? std::atoi(row[5]) : 0;
            out->status = row[6] ? std::atoi(row[6]) : 0;
            out->token_version = row[7] ? std::atoi(row[7]) : 0;
            out->create_time = row[8] ? row[8] : "";
            mysql_free_result(res);
            return true;
        }

        MYSQL mysql_;
        std::mutex mtx_; // 同一条 MySQL 连接不能被多线程并发使用，cpp-httplib 是多线程的，必须加锁
    };
}
