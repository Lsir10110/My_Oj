#pragma once
// 题目元数据的数据访问层（P2，D1 拍板方案 B）
//
// 边界很清楚：
//   - 这张表（problem）管"有哪些题、什么参数、是否下线"
//   - 文件 still 管"题面长什么样"（questions/N/desc.txt、header.cpp、tail.cpp、cases/）
// 判题路径里只有"取元数据"从读 questions.list 变成查库，正文照旧读文件。

#include <string>
#include <vector>
#include <cstdlib>
#include <mutex>
#include <mysql/mysql.h>
#include "../comm/Log.hpp"
#include "db_conf.hpp"

namespace ns_problem_model
{
    using namespace ns_log;
    using namespace ns_db;

    struct Problem
    {
        long long id = 0;
        std::string number; // 题号按字符串保存，和 Question / submission.question_number 对齐
        std::string title;
        std::string star;
        int cpu_limit = 1;
        int mem_limit = 30000;
        std::string mode = "func";
        int status = 0; // 0 正常 / 1 已下线（软删）
        std::string tags;
    };

    class ProblemModel
    {
    public:
        ProblemModel()
        {
            mysql_init(&mysql_);
            if (mysql_real_connect(&mysql_, db_host.c_str(), db_user.c_str(), db_passwd.c_str(),
                                   db_name.c_str(), db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(problem): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            ns_db::ApplySessionTz(&mysql_);
            // 中文标题/难度要正确往返，连接字符集必须明确设成 utf8mb4
            mysql_set_character_set(&mysql_, "utf8mb4");
            LOG(INFO) << "连接MySQL成功(problem)\n";
        }

        ~ProblemModel()
        {
            mysql_close(&mysql_);
        }

        // 列出题目。include_offline=false 只返回 status=0（前台题库/判题用）
        bool List(std::vector<Problem> *out, bool include_offline = false)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT id, number, title, star, cpu_limit, mem_limit, mode, status, "
                "IFNULL(tags,'') FROM problem ";
            if (!include_offline)
                sql += "WHERE status = 0 ";
            sql += "ORDER BY number";
            return QueryLocked(sql, out);
        }

        // 按题号取一道题（只取在线的；已下线的题对判题/前台来说等于不存在）
        bool GetByNumber(const std::string &number, Problem *out)
        {
            for (char c : number)
                if (c < '0' || c > '9')
                    return false; // 只接受纯数字，挡住奇怪输入进 SQL
            std::lock_guard<std::mutex> lock(mtx_);
            std::vector<Problem> rows;
            std::string sql =
                "SELECT id, number, title, star, cpu_limit, mem_limit, mode, status, "
                "IFNULL(tags,'') FROM problem WHERE number = " + number + " AND status = 0";
            if (!QueryLocked(sql, &rows) || rows.empty())
                return false;
            *out = rows[0];
            return true;
        }

        // 下一个可用题号 = max(number)+1（通常从 1 开始）
        bool MaxNumber(int *max_number)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "SELECT IFNULL(MAX(number),0) FROM problem") != 0)
            {
                LOG(ERROR) << "查询最大题号失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            *max_number = (row && row[0]) ? std::atoi(row[0]) : 0;
            mysql_free_result(res);
            return true;
        }

        // 新增题目元数据。number 上有唯一索引，重复插入会失败——由调用方决定怎么收拾磁盘
        bool Insert(const Problem &p, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string title = Escape(p.title);
            std::string star = Escape(p.star);
            std::string mode = Escape(p.mode);
            std::string tags = Escape(p.tags);
            std::string sql =
                "INSERT INTO problem(number,title,star,cpu_limit,mem_limit,mode,status,tags) VALUES(" +
                p.number + ",'" + title + "','" + star + "'," + std::to_string(p.cpu_limit) + "," +
                std::to_string(p.mem_limit) + ",'" + mode + "',0,'" + tags + "')";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                if (err)
                    *err = mysql_error(&mysql_);
                LOG(ERROR) << "新增题目失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 置位/清除下线标记（P6）。题目文件由 admin_model 负责搬移，这里只管表。
        bool SetStatus(const std::string &number, int status, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE problem SET status=" + std::to_string(status) +
                              ",update_time=NOW() WHERE number=" + number;
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                if (err)
                    *err = mysql_error(&mysql_);
                LOG(ERROR) << "更新题目状态失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 更新题目元数据（P5 编辑）。题号是主键/唯一键，**不参与更新**：
        // submission.question_number 引用的就是它，改了会让历史提交指错题。
        bool Update(const std::string &number, const Problem &p, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "UPDATE problem SET title='" + Escape(p.title) + "',star='" + Escape(p.star) +
                "',cpu_limit=" + std::to_string(p.cpu_limit) +
                ",mem_limit=" + std::to_string(p.mem_limit) +
                ",mode='" + Escape(p.mode) + "',update_time=NOW() WHERE number=" + number;
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                if (err)
                    *err = mysql_error(&mysql_);
                LOG(ERROR) << "更新题目失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

    private:
        std::string Escape(const std::string &in)
        {
            std::vector<char> buf(in.size() * 2 + 1);
            unsigned long n = mysql_real_escape_string(&mysql_, buf.data(), in.c_str(), in.size());
            return std::string(buf.data(), n);
        }

        bool QueryLocked(const std::string &sql, std::vector<Problem> *out)
        {
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询题目失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
            {
                LOG(ERROR) << "读取题目结果集失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                Problem p;
                p.id = row[0] ? std::strtoll(row[0], nullptr, 10) : 0;
                p.number = row[1] ? row[1] : "";
                p.title = row[2] ? row[2] : "";
                p.star = row[3] ? row[3] : "";
                p.cpu_limit = row[4] ? std::atoi(row[4]) : 1;
                p.mem_limit = row[5] ? std::atoi(row[5]) : 30000;
                p.mode = (row[6] && row[6][0]) ? row[6] : "func";
                p.status = row[7] ? std::atoi(row[7]) : 0;
                p.tags = row[8] ? row[8] : "";
                out->push_back(p);
            }
            mysql_free_result(res);
            return true;
        }

        MYSQL mysql_;
        std::mutex mtx_; // 同一条连接不能被 httplib 的多个工作线程并发使用
    };
}
