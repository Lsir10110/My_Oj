#pragma once
// 数据库连接配置：所有 model 共用一份，换库/换密码只改这里
#include <string>

namespace ns_db
{
    const std::string db_host = "127.0.0.1";
    const int db_port = 3306;
    const std::string db_user = "oj";
    const std::string db_passwd = "oj123456";
    const std::string db_name = "l_oj"; // 本项目独立库，见 dp/001_create_l_oj.sql
}
