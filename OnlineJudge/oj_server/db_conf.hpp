#pragma once
// 数据库连接配置：所有 model 共用一份，换库/换密码只改这里
#include <string>
#include <mysql/mysql.h>

namespace ns_db
{
    const std::string db_host = "127.0.0.1";
    const int db_port = 3306;
    const std::string db_user = "oj";
    const std::string db_passwd = "oj123456";
    const std::string db_name = "l_oj"; // 本项目独立库，见 dp/001_create_l_oj.sql

    // 主机与数据库默认都跑在 UTC，而用户在东八区。连接建立后统一把会话时区设成 +08:00，
    // 这样 NOW() / CURRENT_TIMESTAMP 写进库的就是北京时间，页面直接显示即可，不用在前端换算。
    inline void ApplySessionTz(MYSQL *conn)
    {
        mysql_query(conn, "SET time_zone = '+08:00'");
    }
}
