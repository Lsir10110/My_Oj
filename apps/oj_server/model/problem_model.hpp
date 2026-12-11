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
#include <algorithm>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "../../../libs/common/Util.hpp"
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
            // 中文标题/难度要正确往返，连接字符集必须明确设成 utf8mb4
            mysql_set_character_set(&mysql_, "utf8mb4");
            LOG(INFO) << "连接MySQL成功(problem)\n";
            // DB 自愈：注册本连接的存活探测，mysqld 重启后由 main 的看护线程重启进程
            ns_db::ConfigureSession(&mysql_);
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }

        // 供 DB 看护线程探测连接是否仍有效（mysql_ping 失效返回非 0，不自动重连）
        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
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
        // N5：题库页的服务端筛选 + 分页。
        // 关键词同时匹配题名和题号（题号要求整体相等，避免 "1" 命中 "10"）；
        // 标签用 FIND_IN_SET，所以 tags 必须存成"逗号分隔、无空格"的规范形式（由管理端写入时归一化）。
        bool ListPage(const std::string &keyword, const std::string &star, const std::string &tag,
                      int page, int page_size, std::vector<Problem> *out, int *total)
        {
            std::lock_guard<std::mutex> lock(mtx_);

            std::string where = "WHERE status = 0";
            if (!keyword.empty())
            {
                std::string kw = Escape(keyword);
                where += " AND (title LIKE '%" + kw + "%'";
                // 纯数字才按题号精确匹配；LIKE '1%' 会让搜 1 出现 10、11、12、13
                bool digits = !keyword.empty() &&
                              keyword.find_first_not_of("0123456789") == std::string::npos;
                if (digits)
                    where += " OR number = " + keyword;
                where += ")";
            }
            if (!star.empty())
                where += " AND star = '" + Escape(star) + "'";
            if (!tag.empty())
                where += " AND FIND_IN_SET('" + Escape(tag) + "', REPLACE(tags,' ',''))";

            std::string count_sql = "SELECT COUNT(*) FROM problem " + where;
            if (mysql_query(&mysql_, count_sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计题目数量失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *cres = mysql_store_result(&mysql_);
            if (!cres)
                return false;
            MYSQL_ROW crow = mysql_fetch_row(cres);
            int n = (crow && crow[0]) ? std::atoi(crow[0]) : 0;
            mysql_free_result(cres);
            if (total)
                *total = n;

            if (page_size < 1)
                page_size = 20;
            if (page_size > 100)
                page_size = 100;
            int max_page = n == 0 ? 1 : (n + page_size - 1) / page_size;
            if (page < 1)
                page = 1;
            if (page > max_page)
                page = max_page;

            std::string sql =
                "SELECT id, number, title, star, cpu_limit, mem_limit, mode, status, "
                "IFNULL(tags,'') FROM problem " + where +
                " ORDER BY number LIMIT " + std::to_string(page_size) +
                " OFFSET " + std::to_string((page - 1) * page_size);
            return QueryLocked(sql, out);
        }

        // 题库页的标签下拉：只收在线题目的标签，去重后按字典序
        bool DistinctTags(std::vector<std::string> *out)
        {
            std::vector<Problem> all;
            {
                std::lock_guard<std::mutex> lock(mtx_);
                if (!QueryLocked("SELECT id, number, title, star, cpu_limit, mem_limit, mode, status, "
                                 "IFNULL(tags,'') FROM problem WHERE status = 0 AND tags <> ''",
                                 &all))
                    return false;
            }
            std::vector<std::string> tags;
            for (size_t i = 0; i < all.size(); i++)
            {
                std::vector<std::string> parts;
                StringUtil::SplitString(all[i].tags, &parts, ",");
                for (size_t j = 0; j < parts.size(); j++)
                {
                    std::string t = parts[j];
                    // 兼容手工写库留下的空格
                    while (!t.empty() && (t[0] == ' ' || t[0] == '\t'))
                        t.erase(t.begin());
                    while (!t.empty() && (t[t.size() - 1] == ' ' || t[t.size() - 1] == '\t'))
                        t.erase(t.size() - 1);
                    if (!t.empty())
                        tags.push_back(t);
                }
            }
            std::sort(tags.begin(), tags.end());
            tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
            if (out)
                *out = tags;
            return true;
        }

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
                ",mode='" + Escape(p.mode) + "',tags='" + Escape(p.tags) + "',update_time=NOW() WHERE number=" + number;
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
