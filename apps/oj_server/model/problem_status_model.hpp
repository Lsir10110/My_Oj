#pragma once
// M4-4b / A2 题目状态（通过 / 尝试过）只读查询模型。
//
// 状态统一在 C++ 里计算，前端只负责渲染，避免题库、题单、题目页、首页各自实现一套口径：
//   - 通过（PASS）      ：该用户在这道题上有 state=done 且 verdict=AC 的提交；
//   - 尝试过（ATTEMPTED）：没有 AC，但已有任意一条提交（含在途/未判完，含 CE/SE/WA/TLE/MLE/RE）；
//   - 无记录（NONE）    ：没有任何提交（页面不展示状态；草稿不参与状态判断）。
//
// 草稿只用于恢复代码，不改变做题状态；提交过才标记尝试过。
// 完成度口径只认 AC（题单"已完成 X/Y"与答题页一致），TESTQ 为批量重判临时题，一律排除。
#include <string>
#include <vector>
#include <map>
#include <mysql/mysql.h>
#include "db_conf.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "../../../libs/common/Log.hpp"

namespace ns_problem_status_model
{
    using namespace ns_log;

    enum ProblemStatus
    {
        kStatusNone = 0,
        kStatusPass = 1,
        kStatusAttempted = 2
    };

    inline const char *CssClass(int status)
    {
        switch (status)
        {
        case kStatusPass:
            return "st-pass";
        case kStatusAttempted:
            return "st-attempted";
        default:
            return "";
        }
    }

    inline const char *Text(int status)
    {
        switch (status)
        {
        case kStatusPass:
            return "通过";
        case kStatusAttempted:
            return "尝试过";
        default:
            return "—";
        }
    }

    class ProblemStatusModel
    {
    public:
        ProblemStatusModel()
        {
            mysql_init(&mysql_);
            mysql_options(&mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(problem_status): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            ns_db::ConfigureSession(&mysql_);
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }
        ~ProblemStatusModel() { mysql_close(&mysql_); }
        ProblemStatusModel(const ProblemStatusModel &) = delete;
        ProblemStatusModel &operator=(const ProblemStatusModel &) = delete;

        // 批量计算一组题号的三态；只把非 NONE 的题号写入 out（调用方缺省即"未尝试"）。
        bool BatchStatus(uint64_t user_id, const std::vector<std::string> &numbers,
                         std::map<std::string, int> *out)
        {
            out->clear();
            if (user_id == 0 || numbers.empty())
                return true;

            std::string in = NumbersIn(numbers);
            if (in.empty())
                return true;

            // ac：是否有 AC；subs：总提交数（含在途）——有提交即算"尝试过"
            std::string sql =
                "SELECT question_number, "
                "MAX(CASE WHEN state='done' AND verdict='AC' THEN 1 ELSE 0 END) AS ac, "
                "COUNT(*) AS subs "
                "FROM submission WHERE user_id=" + std::to_string(user_id) +
                " AND question_number IN (" + in + ") AND question_number<>'TESTQ' "
                "GROUP BY question_number";
            std::map<std::string, int> ac, subs;
            if (!QueryAgg(sql, &ac, &subs))
                return false;

            for (size_t i = 0; i < numbers.size(); i++)
            {
                const std::string &num = numbers[i];
                const int a = ac.count(num) ? ac[num] : 0;
                const int n = subs.count(num) ? subs[num] : 0;

                int status = kStatusNone;
                if (a > 0)
                    status = kStatusPass;
                else if (n > 0)
                    status = kStatusAttempted;
                if (status != kStatusNone)
                    (*out)[num] = status;
            }
            return true;
        }

        // 单题三态（未尝试返回 kStatusNone）。
        bool OneStatus(uint64_t user_id, const std::string &number, int *status)
        {
            *status = kStatusNone;
            if (user_id == 0)
                return true;
            std::vector<std::string> one(1, number);
            std::map<std::string, int> out;
            if (!BatchStatus(user_id, one, &out))
                return false;
            std::map<std::string, int>::const_iterator it = out.find(number);
            if (it != out.end())
                *status = it->second;
            return true;
        }

        // 题单列表里的"已完成 X / Y"：每个题单里该用户 AC 的不同题数（只算 AC）。
        bool SolvedCounts(uint64_t user_id, const std::vector<uint64_t> &set_ids,
                          std::map<uint64_t, int> *out)
        {
            out->clear();
            if (user_id == 0 || set_ids.empty())
                return true;
            std::string in;
            for (size_t i = 0; i < set_ids.size(); i++)
            {
                if (!in.empty())
                    in += ",";
                in += std::to_string(set_ids[i]);
            }
            std::string sql =
                "SELECT i.set_id, COUNT(DISTINCT s.question_number) "
                "FROM problem_set_item i "
                "LEFT JOIN submission s ON s.question_number=i.problem_number "
                "  AND s.user_id=" + std::to_string(user_id) +
                "  AND s.state='done' AND s.verdict='AC' "
                "WHERE i.set_id IN (" + in + ") "
                "GROUP BY i.set_id";
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取题单完成数失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                const uint64_t id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                (*out)[id] = row[1] ? std::atoi(row[1]) : 0;
            }
            mysql_free_result(res);
            return true;
        }

        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

    private:
        static std::string NumbersIn(const std::vector<std::string> &numbers)
        {
            std::string in;
            for (size_t i = 0; i < numbers.size(); i++)
            {
                if (!in.empty())
                    in += ",";
                in += "'" + numbers[i] + "'";
            }
            return in;
        }

        // 聚合结果：ac/subs 两张表按题号并列写回
        bool QueryAgg(const std::string &sql, std::map<std::string, int> *ac,
                      std::map<std::string, int> *subs)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "读取题目三态失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                std::string num = row[0] ? row[0] : "";
                if (num.empty())
                    continue;
                (*ac)[num] = row[1] ? std::atoi(row[1]) : 0;
                (*subs)[num] = row[2] ? std::atoi(row[2]) : 0;
            }
            mysql_free_result(res);
            return true;
        }

    private:
        MYSQL mysql_;
        std::mutex mtx_;
    };
} // namespace ns_problem_status_model
