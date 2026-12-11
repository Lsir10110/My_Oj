#pragma once
// 数据库连接配置：所有 model 共用一份。
//
// 凭据不写死在源码里：优先读环境变量（生产由 systemd 的
// EnvironmentFile=/etc/my-oj/db.env 注入），未设置时回退到本机开发默认值。
// 支持的变量：OJ_DB_HOST / OJ_DB_PORT / OJ_DB_USER / OJ_DB_PASS / OJ_DB_NAME。
#include <cstdlib>
#include <string>
#include <mysql/mysql.h>

namespace ns_db
{
    inline std::string db_env(const char *key, const std::string &fallback)
    {
        const char *v = std::getenv(key);
        return (v != nullptr && *v != '\0') ? std::string(v) : fallback;
    }

    inline int db_env_int(const char *key, int fallback)
    {
        const char *v = std::getenv(key);
        if (v == nullptr || *v == '\0')
            return fallback;
        int n = std::atoi(v);
        return n > 0 ? n : fallback;
    }

    // 连接建立后的统一会话设置：字符集 + 东八区。
    // 每个 model 连接都要调用；MySQL 的 session time_zone 不随连接池/重连自动继承。
    inline bool ConfigureSession(MYSQL *conn)
    {
        if (conn == nullptr)
            return false;
        if (mysql_set_character_set(conn, "utf8mb4") != 0)
            return false;
        return mysql_query(conn, "SET time_zone='+08:00'") == 0;
    }

    // 开发默认值只用于本机起步；生产请在 db.env 中改成强口令与最小权限账号。
    const std::string db_host = db_env("OJ_DB_HOST", "127.0.0.1");
    const int db_port = db_env_int("OJ_DB_PORT", 3306);
    const std::string db_user = db_env("OJ_DB_USER", "oj");
    const std::string db_passwd = db_env("OJ_DB_PASS", "oj123456");
    const std::string db_name = db_env("OJ_DB_NAME", "l_oj"); // 本项目独立库，见 db/migrations/001_create_l_oj.sql
}
