#pragma once
// SQL 字符串转义工具。
//
// 固定大小的 char 缓冲一旦小于 2*len+1，mysql_real_escape_string 会越界写。
// 这里统一按输入长度动态分配，调用方不再需要估算列宽。
#include <string>
#include <mysql/mysql.h>

namespace ns_sql_util
{
    // 返回适合直接放进单引号字符串字面量的转义结果。
    // 连接断开时 mysql_real_escape_string 仍可能写缓冲，但本函数只分配内存，
    // 不会造成栈越界；失败时返回空串，由 SQL 层按普通错误处理。
    inline std::string Escape(MYSQL *conn, const std::string &in)
    {
        if (conn == nullptr)
            return std::string();
        std::string out(in.size() * 2 + 1, '\0');
        const unsigned long n = mysql_real_escape_string(
            conn, &out[0], in.data(), static_cast<unsigned long>(in.size()));
        out.resize(n);
        return out;
    }
}
