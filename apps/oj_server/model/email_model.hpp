#pragma once
// 邮箱验证 / 重置密码令牌（第 47 轮 E1）
//
// 安全约定：
//   * 库里只存 sha256(令牌)，明文只出现在邮件链接里；
//   * 令牌一次性（used=1），verify 24 小时、reset 30–60 分钟；
//   * 消费用一条 UPDATE 完成"判过期 + 判未用 + 置已用"，避免并发双花。
#include <string>
#include <mutex>
#include <cstdlib>
#include <mysql/mysql.h>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "db_conf.hpp"

namespace ns_email_model
{
    using namespace ns_log;

    class EmailTokenModel
    {
    public:
        EmailTokenModel()
        {
            mysql_init(&mysql_);
            mysql_options(&mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(email_token): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            LOG(INFO) << "连接MySQL成功(email_token)\n";
            // DB 自愈：注册本连接的存活探测，mysqld 重启后由 main 的看护线程重启进程
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }
        ~EmailTokenModel() { mysql_close(&mysql_); }

        // 供 DB 看护线程探测连接是否仍有效（mysql_ping 失效返回非 0，不自动重连）
        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

        bool Insert(uint64_t user_id, const std::string &email, const std::string &token_hash,
                    const std::string &purpose, long long ttl_sec, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc[512] = {0};
            mysql_real_escape_string(&mysql_, esc, email.c_str(), (unsigned long)email.size());
            char esc_hash[128] = {0};
            mysql_real_escape_string(&mysql_, esc_hash, token_hash.c_str(),
                                     (unsigned long)token_hash.size());
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(),
                                     (unsigned long)purpose.size());
            std::string sql =
                "INSERT INTO email_token(user_id, email, token_hash, purpose, expire_time) VALUES(" +
                std::to_string(user_id) + ", '" + std::string(esc) + "', '" +
                std::string(esc_hash) + "', '" + std::string(esc_purpose) +
                "', DATE_ADD(NOW(), INTERVAL " + std::to_string(ttl_sec) + " SECOND))";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                *err = mysql_error(&mysql_);
                LOG(ERROR) << "写入邮箱令牌失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 消费令牌：未用 + 未过期才置 used=1，成功回传 user_id 与邮箱
        bool Consume(const std::string &token_hash, const std::string &purpose,
                     uint64_t *user_id, std::string *email)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_hash[128] = {0};
            mysql_real_escape_string(&mysql_, esc_hash, token_hash.c_str(),
                                     (unsigned long)token_hash.size());
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(),
                                     (unsigned long)purpose.size());
            std::string sql =
                "UPDATE email_token SET used=1 WHERE token_hash='" + std::string(esc_hash) +
                "' AND purpose='" + std::string(esc_purpose) +
                "' AND used=0 AND expire_time > NOW()";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "消费邮箱令牌失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            if (mysql_affected_rows(&mysql_) != 1)
                return false; // 不存在 / 已用 / 已过期

            if (mysql_query(&mysql_, ("SELECT user_id, email FROM email_token WHERE token_hash='" +
                                      std::string(esc_hash) + "' LIMIT 1").c_str()) != 0)
                return false;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                mysql_free_result(res);
                return false;
            }
            *user_id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
            *email = row[1] ? row[1] : "";
            mysql_free_result(res);
            return true;
        }

        // ==================== 验证码（6 位数字，绑定邮箱） ====================
        // 一张票只服务一次注册：码正确 -> used=1；错 5 次 -> 直接作废
        bool InsertCode(const std::string &email, const std::string &code_hash,
                        const std::string &ip, long long ttl_sec, std::string *err,
                        const std::string &purpose = "register")
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_email[512] = {0};
            mysql_real_escape_string(&mysql_, esc_email, email.c_str(), (unsigned long)email.size());
            char esc_hash[128] = {0};
            mysql_real_escape_string(&mysql_, esc_hash, code_hash.c_str(), (unsigned long)code_hash.size());
            char esc_ip[128] = {0};
            mysql_real_escape_string(&mysql_, esc_ip, ip.c_str(), (unsigned long)ip.size());
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(), (unsigned long)purpose.size());
            std::string sql =
                "INSERT INTO email_token(user_id, email, token_hash, purpose, expire_time, ip) VALUES(0, '" +
                std::string(esc_email) + "', '" + std::string(esc_hash) + "', '" + std::string(esc_purpose) +
                "', DATE_ADD(NOW(), INTERVAL " +
                std::to_string(ttl_sec) + " SECOND), '" + std::string(esc_ip) + "')";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                *err = mysql_error(&mysql_);
                LOG(ERROR) << "写入验证码失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 返回 1=通过（票已置 used），0=无效/过期/错误次数用尽
        int VerifyCode(const std::string &email, const std::string &code_hash,
                       const std::string &purpose = "register")
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_email[512] = {0};
            mysql_real_escape_string(&mysql_, esc_email, email.c_str(), (unsigned long)email.size());
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(), (unsigned long)purpose.size());
            std::string sel =
                "SELECT id, token_hash, attempts FROM email_token WHERE email='" + std::string(esc_email) +
                "' AND purpose='" + std::string(esc_purpose) + "' AND used=0 AND expire_time > NOW() ORDER BY id DESC LIMIT 1";
            if (mysql_query(&mysql_, sel.c_str()) != 0)
                return 0;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return 0;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                mysql_free_result(res);
                return 0;
            }
            unsigned long long id = std::strtoull(row[0], nullptr, 10);
            std::string stored = row[1] ? row[1] : "";
            int attempts = row[2] ? std::atoi(row[2]) : 0;
            mysql_free_result(res);

            if (attempts >= kMaxAttempts)
            {
                mysql_query(&mysql_, ("UPDATE email_token SET used=1 WHERE id=" + std::to_string(id)).c_str());
                return 0;
            }
            if (stored == code_hash)
            {
                if (mysql_query(&mysql_, ("UPDATE email_token SET used=1 WHERE id=" + std::to_string(id)).c_str()) != 0)
                    return 0;
                return mysql_affected_rows(&mysql_) == 1 ? 1 : 0;
            }
            // 错一次：计数 +1，凑满 5 次直接作废
            int next = attempts + 1;
            std::string upd = "UPDATE email_token SET attempts=" + std::to_string(next) +
                              (next >= kMaxAttempts ? ", used=1" : "") +
                              " WHERE id=" + std::to_string(id);
            mysql_query(&mysql_, upd.c_str());
            return 0;
        }

        // 按邮箱统计最近 window_sec 秒发了多少码（冷却与日配额）
        // only_unused=true 用于"重发冷却"：发信失败的行会被置 used=1，不该继续占着冷却
        long long CountByEmail(const std::string &email, long long window_sec, bool only_unused = false,
                               const std::string &purpose = "register")
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_email[512] = {0};
            mysql_real_escape_string(&mysql_, esc_email, email.c_str(), (unsigned long)email.size());
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(), (unsigned long)purpose.size());
            std::string sql = "SELECT COUNT(*) FROM email_token WHERE email='" + std::string(esc_email) +
                              "' AND purpose='" + std::string(esc_purpose) + "' AND create_time > DATE_SUB(NOW(), INTERVAL " +
                              std::to_string(window_sec) + " SECOND)" + (only_unused ? " AND used=0" : "");
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return -1;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            long long n = (row && row[0]) ? std::atoll(row[0]) : -1;
            mysql_free_result(res);
            return n;
        }

        // 按 IP 统计最近 window_sec 秒发了多少码（防批量刷）
        long long CountByIp(const std::string &ip, long long window_sec,
                            const std::string &purpose = "register")
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_ip[128] = {0};
            mysql_real_escape_string(&mysql_, esc_ip, ip.c_str(), (unsigned long)ip.size());
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(), (unsigned long)purpose.size());
            std::string sql = "SELECT COUNT(*) FROM email_token WHERE ip='" + std::string(esc_ip) +
                              "' AND purpose='" + std::string(esc_purpose) + "' AND create_time > DATE_SUB(NOW(), INTERVAL " +
                              std::to_string(window_sec) + " SECOND)";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return -1;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            long long n = (row && row[0]) ? std::atoll(row[0]) : -1;
            mysql_free_result(res);
            return n;
        }

        // 发信失败时作废该邮箱所有未用验证码，避免"永远收不到的码"占着冷却
        bool InvalidateEmail(const std::string &email, const std::string &purpose = "register")
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_email[512] = {0};
            mysql_real_escape_string(&mysql_, esc_email, email.c_str(), (unsigned long)email.size());
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(), (unsigned long)purpose.size());
            std::string sql = "UPDATE email_token SET used=1 WHERE email='" + std::string(esc_email) +
                              "' AND purpose='" + std::string(esc_purpose) + "' AND used=0";
            return mysql_query(&mysql_, sql.c_str()) == 0;
        }

        static const int kMaxAttempts = 5;

        // 最近 window_sec 秒内该用户该用途发了多少封（重发冷却）
        long long RecentCount(uint64_t user_id, const std::string &purpose, long long window_sec)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(),
                                     (unsigned long)purpose.size());
            std::string sql =
                "SELECT COUNT(*) FROM email_token WHERE user_id=" + std::to_string(user_id) +
                " AND purpose='" + std::string(esc_purpose) +
                "' AND create_time > DATE_SUB(NOW(), INTERVAL " +
                std::to_string(window_sec) + " SECOND)";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return -1;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            long long n = (row && row[0]) ? std::atoll(row[0]) : -1;
            mysql_free_result(res);
            return n;
        }

        // 作废某用户某用途的所有未用令牌（重置密码成功后调用）
        bool InvalidateUser(uint64_t user_id, const std::string &purpose)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            char esc_purpose[64] = {0};
            mysql_real_escape_string(&mysql_, esc_purpose, purpose.c_str(),
                                     (unsigned long)purpose.size());
            std::string sql = "UPDATE email_token SET used=1 WHERE user_id=" +
                              std::to_string(user_id) + " AND purpose='" +
                              std::string(esc_purpose) + "' AND used=0";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
                return false;
            return true;
        }

    private:
        MYSQL mysql_;
        std::mutex mtx_;
    };
}
