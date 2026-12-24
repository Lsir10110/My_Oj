#pragma once
// 提交记录的 MySQL 访问层（S3 只做写入，列表/详情页在 S4/S5 再加读取）
#include <string>
#include <sstream>
#include <cstdlib>
#include <vector>
#include <mutex>
#include <mysql/mysql.h>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "db_conf.hpp"

namespace ns_submission_model
{
    using namespace ns_log;

    struct Submission
    {
        uint64_t id = 0;
        uint64_t user_id = 0;
        std::string question_number;
        std::string language = "cpp"; // cpp / python3
        std::string mode;             // D3：func / acm 快照
        std::string verdict; // AC/CE/TLE/MLE/RE/SE
        int status = 0;
        std::string reason;     // 结论说明（"答案错误：第 N 组未通过"这类），详情页展示
        bool truncated = false; // 输出是否被截断（判题机 1MB 回传上限或落库 16KB 上限）
        int cpu_limit = 0;
        int mem_limit = 0;
        int time_ms = 0;   // S9：用户程序真正吃掉的 CPU 时间（不是墙钟）
        int memory_kb = 0; // S9：峰值内存，来自 ru_maxrss
        int queue_wait_ms = 0;   // D3：累计排队等待（pending 时间）
        int compile_time_ms = 0; // D3：编译耗时（含超时）
        int run_wall_ms = 0;     // D3：墙钟运行耗时
        int requeue_count = 0;   // D3：重排/重置次数（不含重判）
        std::string username; // 详情页展示用，由 LEFT JOIN user 得到
        std::string code;
        std::string stdout_text;
        std::string stderr_text;
        std::string create_time;
        std::string enqueued_at; // D3：当前这轮排队起点
        std::string state = "done"; // S11：pending / judging / done
        std::string judge_time;
        int judge_attempt = 0; // 本次认领的令牌：回填时必须匹配，防止旧 worker 覆盖新结果
    };

    // 列表页要展示的一行（只有读页面需要的字段，不含 code/stdout/stderr 这些大字段）
    struct SubmissionRow
    {
        uint64_t id = 0;
        std::string username; // LEFT JOIN user 得到，用户被删时为"已注销用户"
        std::string question_number;
        std::string title; // 题目标题；题目被下线/不存在时为空
        std::string language = "cpp"; // cpp / python3
        std::string verdict;
        int cpu_limit = 0;
        int mem_limit = 0;
        std::string create_time;
    };

    // M4-1：用户主页的统计（一次查询取回四个数，口径见设计文档 §4）。
    struct UserHomeStats
    {
        uint64_t total = 0;     // 提交次数（含 pending/judging）
        uint64_t solved = 0;    // 已解决（done 且 AC 的去重题数）
        uint64_t attempted = 0; // 尝试过的题数（done 的去重题数）
        uint64_t ac = 0;        // AC 提交次数
        int active_days = 0;    // 热力图窗口内有提交的天数（由 control 用按日数据算出）
    };

    // M4-1：热力图用的"某天提交数"（只返回窗口内有提交的日期，行数 ≤ 365）。
    struct DailyCount
    {
        std::string date; // YYYY-MM-DD
        int count = 0;
    };

    // M4-1：用户主页"最近提交"一行。
    struct UserRecentRow
    {
        uint64_t id = 0;
        std::string question_number;
        std::string title; // 题目被下线/不存在时为空
        std::string verdict;
        std::string state = "done";
        int time_ms = 0;
        int memory_kb = 0;
        std::string create_time;
    };

    // D3-b：近窗口的等待/编译/墙钟统计（毫秒）。
    struct WindowTimingStats
    {
        int count = 0;
        int avg_wait_ms = 0;
        int max_wait_ms = 0;
        int avg_compile_ms = 0;
        int max_compile_ms = 0;
        int avg_run_wall_ms = 0;
        int max_run_wall_ms = 0;
        long long requeues = 0;
    };

    // D3-b：近窗口提交的原始分组行；由 Control 聚合成四类分布。
    struct DistributionRow
    {
        std::string language;
        std::string mode;
        std::string verdict;
        int status = 0;
        int count = 0;
    };

    // 落库前的大小上限：防止一份疯狂刷屏的提交把表撑爆。
    // 真正的输出上限应该在 compile_server 做（S10），这里只是兜底。
    const size_t kMaxCodeBytes = 64 * 1024;
    const size_t kMaxTextBytes = 16 * 1024;

    class SubmissionModel
    {
    public:
        SubmissionModel()
        {
            mysql_init(&mysql_);
            mysql_options(&mysql_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(submission): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            // DB 自愈：注册本连接的存活探测，mysqld 重启后由 main 的看护线程重启进程
            ns_db::ConfigureSession(&mysql_);
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }
        ~SubmissionModel()
        {
            mysql_close(&mysql_);
        }

        // 供 DB 看护线程探测连接是否仍有效（mysql_ping 失效返回非 0，不自动重连）
        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

        // 写入一条提交记录。成功返回新记录的自增 id，失败返回 -1
        long long Insert(const Submission &s)
        {
            std::lock_guard<std::mutex> lock(mtx_); // 同一条连接不能被多线程并发使用
            std::string sql =
                "INSERT INTO submission(user_id, question_number, language, mode, verdict, status, reason, cpu_limit, mem_limit, time_ms, memory_kb, state, code, stdout, stderr, truncated, enqueued_at, queue_wait_ms, compile_time_ms, run_wall_ms, requeue_count, finish_time) VALUES(" +
                std::to_string(s.user_id) + ", '" + Escape(s.question_number) + "', '" +
                Escape(s.language) + "', '" +
                Escape(TruncateUtf8(s.mode, 8)) + "', '" +
                Escape(s.verdict) + "', " + std::to_string(s.status) + ", '" + Escape(TruncateUtf8(s.reason, 240)) + "', " +
                std::to_string(s.cpu_limit) + ", " + std::to_string(s.mem_limit) + ", " +
                std::to_string(s.time_ms) + ", " + std::to_string(s.memory_kb) + ", '" +
                Escape(s.state) + "', '" +
                Escape(TruncateUtf8(s.code, kMaxCodeBytes)) + "', '" +
                Escape(TruncateUtf8(s.stdout_text, kMaxTextBytes)) + "', '" +
                Escape(TruncateUtf8(s.stderr_text, kMaxTextBytes)) + "', " +
                (s.truncated ? "1" : "0") + ", " +
                (s.state == "pending" ? "NOW()" : "NULL") + ", " +
                std::to_string(s.queue_wait_ms) + ", " + std::to_string(s.compile_time_ms) + ", " +
                std::to_string(s.run_wall_ms) + ", " + std::to_string(s.requeue_count) + ", " +
                (s.state == "done" ? "NOW()" : "NULL") + ")";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "插入提交记录失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            return static_cast<long long>(mysql_insert_id(&mysql_));
        }

        // 单条提交记录（详情页用）。比列表多取 code/stdout/stderr 三个大字段。
        // 记录不存在时返回 false（查询出错也返回 false，调用方一律当 404 处理）
        bool GetById(uint64_t id, Submission *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return FetchByIdLocked(id, out);
        }

        // 只取判题进度（S11c 轮询用）：不碰 code/stdout/stderr 这些大字段。
        bool GetState(uint64_t id, std::string *verdict, int *status, std::string *state)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "SELECT verdict, status, state FROM submission WHERE id = " + std::to_string(id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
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
            *verdict = (row[0] && row[0][0]) ? row[0] : "";
            *status = row[1] ? std::atoi(row[1]) : 0;
            *state = (row[2] && row[2][0]) ? row[2] : "done";
            mysql_free_result(res);
            return true;
        }

        // 认领一条待判记录（S11a）。没有待判的返回 false。
        // 做法是"先查一条 → 再带 state='pending' 条件更新"，affected_rows==1 才算抢到；
        // 以后即使起多个 worker，也不会同一条被判两次。
        bool ClaimPending(Submission *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "SELECT id FROM submission WHERE state='pending' ORDER BY id LIMIT 1") != 0)
            {
                LOG(ERROR) << "查询待判记录失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr) // 队列空，这是常态，不打日志
            {
                mysql_free_result(res);
                return false;
            }
            uint64_t id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
            mysql_free_result(res);

            // judge_attempt 每次认领自增；回填时带上这个值，超时重置后旧 worker 就写不进来。
            std::string upd = "UPDATE submission SET state='judging', judge_time=NOW(), "
                              "judge_attempt=judge_attempt+1, "
                              "queue_wait_ms=LEAST(2147483647, queue_wait_ms + LEAST(2147483647, "
                              "GREATEST(0, TIMESTAMPDIFF(MICROSECOND, COALESCE(enqueued_at, create_time), NOW()) DIV 1000))), "
                              "enqueued_at=NULL WHERE id=" +
                              std::to_string(id) + " AND state='pending'";
            if (mysql_query(&mysql_, upd.c_str()) != 0)
            {
                LOG(ERROR) << "认领待判记录失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            if (mysql_affected_rows(&mysql_) != 1) // 被别的 worker 抢走了
                return false;
            return FetchByIdLocked(id, out);
        }

        // 判完回填（S11a）。verdict/status/输出/耗时内存一次性写回，并把 state 置 done。
        bool Finish(uint64_t id, const std::string &verdict, int status, const std::string &reason,
                    const std::string &stdout_s, const std::string &stderr_s,
                    int time_ms, int memory_kb, bool truncated, int judge_attempt = -1,
                    int compile_time_ms = 0, int run_wall_ms = 0, const std::string &mode = "")
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "UPDATE submission SET verdict='" + Escape(verdict) + "', status=" + std::to_string(status) +
                ", reason='" + Escape(TruncateUtf8(reason, 240)) +
                "', stdout='" + Escape(TruncateUtf8(stdout_s, kMaxTextBytes)) + "', stderr='" +
                Escape(TruncateUtf8(stderr_s, kMaxTextBytes)) + "', time_ms=" + std::to_string(time_ms) +
                ", memory_kb=" + std::to_string(memory_kb) + ", truncated=" + (truncated ? "1" : "0") +
                ", compile_time_ms=" + std::to_string(compile_time_ms) +
                ", run_wall_ms=" + std::to_string(run_wall_ms) +
                ", state='done', finish_time=NOW(), enqueued_at=NULL";
            if (!mode.empty())
                sql += ", mode='" + Escape(TruncateUtf8(mode, 8)) + "'";
            sql += " WHERE id=" + std::to_string(id) + " AND state='judging'";
            if (judge_attempt >= 0)
                sql += " AND judge_attempt=" + std::to_string(judge_attempt);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "回填判题结果失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            if (mysql_affected_rows(&mysql_) != 1)
            {
                LOG(WARNING) << "回填被拒绝（提交 #" << id << " 已不是本次认领的 judging 状态）\n";
                return false;
            }
            return true;
        }

        // 把卡在 judging 太久的记录放回 pending（worker 崩溃/重启留下的）。
        // 返回重置了几条；没有就返回 0。
        int ResetStale(int timeout_sec)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "UPDATE submission SET state='pending', judge_time=NULL, enqueued_at=NOW(), "
                "requeue_count=requeue_count+1 WHERE state='judging' AND judge_time < NOW() - INTERVAL " +
                std::to_string(timeout_sec) + " SECOND";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "重置卡住的判题记录失败: " << mysql_error(&mysql_) << "\n";
                return 0;
            }
            return static_cast<int>(mysql_affected_rows(&mysql_));
        }

        // 判题机繁忙/暂时不可用：把本次认领放回 pending，等下一轮再试。
        // 必须带 judge_attempt，避免把已经被别的 worker 重新认领的记录踩回去。
        bool Requeue(uint64_t id, int judge_attempt, std::string *why)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "UPDATE submission SET state='pending', judge_time=NULL, enqueued_at=NOW(), "
                              "requeue_count=requeue_count+1 WHERE id=" +
                              std::to_string(id) + " AND state='judging' AND judge_attempt=" +
                              std::to_string(judge_attempt);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                if (why) *why = mysql_error(&mysql_);
                return false;
            }
            return mysql_affected_rows(&mysql_) == 1;
        }

        // 优雅停机用：worker 已 join，所有还写着 judging 的记录都不可能再有结果，
        // 无条件放回 pending，保证重启后不会永久卡住。
        int ResetAllJudging()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "UPDATE submission SET state='pending', judge_time=NULL, enqueued_at=NOW(), "
                                     "requeue_count=requeue_count+1 WHERE state='judging'") != 0)
            {
                LOG(ERROR) << "停机重置 judging 失败: " << mysql_error(&mysql_) << "\n";
                return 0;
            }
            return static_cast<int>(mysql_affected_rows(&mysql_));
        }

        // M3-1：重判一条已判完的提交，把它放回 pending 队列。
        // 返回值：1 成功；0 状态不允许（原因写入 why）；-1 查询/更新失败。
        // 旧的 verdict 不删——审计里会记一份；行内字段保留到 worker 回填时覆盖，
        // 详情页在 state != done 时显示"判题中"，不会把它当成新结论。
        int RejudgeOne(uint64_t id, std::string *old_verdict, std::string *why)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sel = "SELECT state, verdict FROM submission WHERE id=" + std::to_string(id);
            if (mysql_query(&mysql_, sel.c_str()) != 0)
            {
                LOG(ERROR) << "查询重判目标失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr)
            {
                mysql_free_result(res);
                *why = "提交不存在";
                return 0;
            }
            std::string state = (row[0] && row[0][0]) ? row[0] : "done";
            std::string verdict = (row[1] && row[1][0]) ? row[1] : "";
            mysql_free_result(res);
            if (state == "pending")
            {
                *why = "这条提交已经在判题队列中";
                return 0;
            }
            if (state == "judging")
            {
                *why = "这条提交正在判题，等它出结果后再重判";
                return 0;
            }
            std::string upd = "UPDATE submission SET state='pending', judge_time=NULL, finish_time=NULL, "
                              "enqueued_at=NOW(), queue_wait_ms=0, compile_time_ms=0, run_wall_ms=0, requeue_count=0 "
                              "WHERE id=" + std::to_string(id) + " AND state='done'";
            if (mysql_query(&mysql_, upd.c_str()) != 0)
            {
                LOG(ERROR) << "重判重置失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            if (mysql_affected_rows(&mysql_) != 1)
            {
                *why = "提交状态已变化，请刷新后重试";
                return 0;
            }
            if (old_verdict)
                *old_verdict = verdict;
            return 1;
        }

        // M3-1：重判某题全部已判完的提交。一次最多 500 条，避免一次点击灌爆队列。
        // 返回值：重置条数；0 表示没有可重判的提交（why 说明）；-1 失败。
        // detail 回填原结论分布（例如 "AC×3，WA×1"），供审计日志使用。
        int RejudgeByProblem(const std::string &question_number, std::string *detail, std::string *why)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            const std::string q = Escape(question_number);
            std::string stat =
                "SELECT verdict, COUNT(*) FROM submission WHERE question_number='" + q +
                "' AND state='done' GROUP BY verdict ORDER BY COUNT(*) DESC";
            if (mysql_query(&mysql_, stat.c_str()) != 0)
            {
                LOG(ERROR) << "统计重判目标失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            int total_done = 0;
            std::ostringstream dist;
            MYSQL_ROW row;
            bool first = true;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                std::string v = (row[0] && row[0][0]) ? row[0] : "SE";
                int c = row[1] ? std::atoi(row[1]) : 0;
                total_done += c;
                if (!first)
                    dist << "，";
                first = false;
                dist << v << "×" << c;
            }
            mysql_free_result(res);
            if (total_done == 0)
            {
                *why = "这道题还没有已判完的提交";
                return 0;
            }
            std::string upd = "UPDATE submission SET state='pending', judge_time=NULL, finish_time=NULL, "
                              "enqueued_at=NOW(), queue_wait_ms=0, compile_time_ms=0, run_wall_ms=0, requeue_count=0 "
                              "WHERE question_number='" + q + "' AND state='done' LIMIT 500";
            if (mysql_query(&mysql_, upd.c_str()) != 0)
            {
                LOG(ERROR) << "批量重判失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            int n = static_cast<int>(mysql_affected_rows(&mysql_));
            std::ostringstream d;
            d << "原结论 " << dist.str();
            if (total_done > n)
                d << "；本次入队 " << n << " 条（单次上限 500，剩余 " << (total_done - n) << " 条可再点一次）";
            if (detail)
                *detail = d.str();
            return n;
        }

    private:
        // GetById 的无锁版本：调用方自己持锁（ClaimPending 已经在锁里，不能重复加锁）
        bool FetchByIdLocked(uint64_t id, Submission *out)
        {
            // id 是路由里 (\d+) 捕获的，已经过正则校验，拼进 SQL 是安全的
            std::string sql =
                "SELECT s.id, u.username, s.question_number, s.language, s.verdict, s.status, s.reason, "
                "s.cpu_limit, s.mem_limit, s.time_ms, s.memory_kb, s.code, s.stdout, s.stderr, s.truncated, "
                "s.create_time, s.state, s.judge_time, s.judge_attempt, "
                "s.mode, s.enqueued_at, s.queue_wait_ms, s.compile_time_ms, s.run_wall_ms, s.requeue_count "
                "FROM submission s LEFT JOIN user u ON u.id = s.user_id WHERE s.id = " +
                std::to_string(id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询提交详情失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
            {
                LOG(ERROR) << "取提交详情结果集失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row == nullptr) // 没有这条记录
            {
                mysql_free_result(res);
                return false;
            }
            out->id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
            // MEDIUMTEXT 里可能有 '\0'（用户往 stdout 写二进制），不能拿 row[i] 直接构造 std::string，
            // 否则会在第一个 0 字节处截断；这里统一按 mysql_fetch_lengths 给的字节数来取。
            unsigned long *lens = mysql_fetch_lengths(res);
            auto field = [&](int i) -> std::string
            {
                if (row[i] == nullptr)
                    return "";
                size_t n = lens ? static_cast<size_t>(lens[i]) : std::strlen(row[i]);
                return std::string(row[i], n);
            };
            std::string uname = field(1);
            out->username = uname.empty() ? "已注销用户" : uname;
            out->question_number = field(2);
            out->language = field(3);
            if (out->language.empty())
                out->language = "cpp";
            std::string verdict = field(4);
            out->verdict = verdict.empty() ? "SE" : verdict;
            out->status = row[5] ? std::atoi(row[5]) : 0;
            out->reason = field(6);
            out->cpu_limit = row[7] ? std::atoi(row[7]) : 0;
            out->mem_limit = row[8] ? std::atoi(row[8]) : 0;
            out->time_ms = row[9] ? std::atoi(row[9]) : 0;
            out->memory_kb = row[10] ? std::atoi(row[10]) : 0;
            out->code = field(11);
            out->stdout_text = field(12);
            out->stderr_text = field(13);
            out->truncated = row[14] ? (std::atoi(row[14]) != 0) : false;
            out->create_time = field(15);
            std::string state = field(16);
            out->state = state.empty() ? "done" : state;
            out->judge_time = field(17);
            out->judge_attempt = row[18] ? std::atoi(row[18]) : 0;
            out->mode = field(19);
            out->enqueued_at = field(20);
            out->queue_wait_ms = row[21] ? std::atoi(row[21]) : 0;
            out->compile_time_ms = row[22] ? std::atoi(row[22]) : 0;
            out->run_wall_ms = row[23] ? std::atoi(row[23]) : 0;
            out->requeue_count = row[24] ? std::atoi(row[24]) : 0;
            mysql_free_result(res);
            return true;
        }

    public:
        // 最近的提交记录（列表页用）。limit 夹到 [1,200]，避免一次拉爆。
        bool ListRecent(int limit, std::vector<SubmissionRow> *out)
        {
            if (limit < 1)
                limit = 1;
            if (limit > 200)
                limit = 200;

            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT s.id, u.username, s.question_number, s.language, s.verdict, s.cpu_limit, s.mem_limit, s.create_time, p.title "
                "FROM submission s LEFT JOIN user u ON u.id = s.user_id "
                "LEFT JOIN problem p ON p.number = CAST(s.question_number AS UNSIGNED) "
                "ORDER BY s.id DESC LIMIT " +
                std::to_string(limit);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询提交记录失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
            {
                LOG(ERROR) << "取提交记录结果集失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                SubmissionRow r;
                r.id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                r.username = row[1] ? row[1] : "已注销用户";
                r.question_number = row[2] ? row[2] : "";
                r.language = (row[3] && row[3][0]) ? row[3] : "cpp";
                r.verdict = row[4] ? row[4] : "SE";
                r.cpu_limit = row[5] ? std::atoi(row[5]) : 0;
                r.mem_limit = row[6] ? std::atoi(row[6]) : 0;
                r.create_time = row[7] ? row[7] : "";
                r.title = row[8] ? row[8] : "";
                out->push_back(r);
            }
            mysql_free_result(res);
            return true;
        }

    public:
        // 列表页分页查询：verdict 为空表示全部；keyword 匹配提交号、题号、用户名或题目标题。
        // total 返回过滤后的总条数（用来算页数），out 只装当前页。
        bool ListPage(int page, int page_size, const std::string &verdict,
                      const std::string &keyword,
                      std::vector<SubmissionRow> *out, int *total)
        {
            if (page < 1)
                page = 1;
            if (page_size < 1)
                page_size = 20;
            if (page_size > 100)
                page_size = 100;
            if (total)
                *total = 0;

            std::lock_guard<std::mutex> lock(mtx_);

            std::string joins =
                " FROM submission s "
                "LEFT JOIN user u ON u.id = s.user_id "
                "LEFT JOIN problem p ON p.number = CAST(s.question_number AS UNSIGNED)";
            std::string where = " WHERE 1=1";
            if (!verdict.empty())
                where += " AND s.verdict = '" + Escape(verdict) + "'";
            if (!keyword.empty())
            {
                const std::string kw = Escape(keyword);
                where += " AND (CAST(s.id AS CHAR) LIKE '%" + kw + "%'"
                         " OR s.question_number LIKE '%" + kw + "%'"
                         " OR u.username LIKE '%" + kw + "%'"
                         " OR p.title LIKE '%" + kw + "%')";
            }

            // 先数总数：分页器要它，顺便可以把越界页码夹回最后一页
            if (mysql_query(&mysql_, ("SELECT COUNT(*)" + joins + where).c_str()) != 0)
            {
                LOG(ERROR) << "统计提交记录失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *cnt_res = mysql_store_result(&mysql_);
            if (cnt_res == nullptr)
            {
                LOG(ERROR) << "取提交记录计数失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            int n = 0;
            MYSQL_ROW cnt_row = mysql_fetch_row(cnt_res);
            if (cnt_row && cnt_row[0])
                n = std::atoi(cnt_row[0]);
            mysql_free_result(cnt_res);
            if (total)
                *total = n;

            const int max_page = (n + page_size - 1) / page_size;
            if (max_page > 0 && page > max_page)
                page = max_page;
            const long offset = static_cast<long>(page - 1) * page_size;

            std::string sql =
                "SELECT s.id, u.username, s.question_number, s.language, s.verdict, s.cpu_limit, s.mem_limit, s.create_time, p.title" +
                joins + where + " ORDER BY s.id DESC LIMIT " + std::to_string(page_size) +
                " OFFSET " + std::to_string(offset);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询提交记录失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
            {
                LOG(ERROR) << "取提交记录结果集失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                SubmissionRow r;
                r.id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                r.username = row[1] ? row[1] : "已注销用户";
                r.question_number = row[2] ? row[2] : "";
                r.language = (row[3] && row[3][0]) ? row[3] : "cpp";
                r.verdict = row[4] ? row[4] : "SE";
                r.cpu_limit = row[5] ? std::atoi(row[5]) : 0;
                r.mem_limit = row[6] ? std::atoi(row[6]) : 0;
                r.create_time = row[7] ? row[7] : "";
                r.title = row[8] ? row[8] : "";
                out->push_back(r);
            }
            mysql_free_result(res);
            return true;
        }

        // === N4 指标页用的只读统计 ===
        // 某个队列状态有多少条（pending/judging/done）；出错返回 -1，
        // 页面据此显示"—"而不是把 0 当成"队列空了"。
        int CountByState(const std::string &state)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "SELECT COUNT(*) FROM submission WHERE state = '" + Escape(state) + "'";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计提交状态失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            int n = (row && row[0]) ? std::atoi(row[0]) : -1;
            mysql_free_result(res);
            return n;
        }

        // 每用户 pending 上限用：只数还没被 worker 认领的，不把正在判的算进去。
        int CountPendingByUser(uint64_t user_id)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            const std::string sql = "SELECT COUNT(*) FROM submission WHERE state='pending' AND user_id=" +
                                    std::to_string(user_id);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计用户待判提交失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            const int n = (row && row[0]) ? std::atoi(row[0]) : -1;
            mysql_free_result(res);
            return n;
        }

        int Total()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (mysql_query(&mysql_, "SELECT COUNT(*) FROM submission") != 0)
                return -1;
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return -1;
            MYSQL_ROW row = mysql_fetch_row(res);
            int n = (row && row[0]) ? std::atoi(row[0]) : -1;
            mysql_free_result(res);
            return n;
        }

        // 最近 window_sec 秒内"判完"的提交：条数、平均 CPU 时间、平均内存、最大耗时。
        // 时间口径与 S9 一致：time_ms 是 CPU 时间（ru_utime+ru_stime），不是墙钟。
        bool Stats(int window_sec, int *count, int *avg_ms, int *avg_mem_kb, int *max_ms)
        {
            if (window_sec <= 0)
                window_sec = 3600;
            std::lock_guard<std::mutex> lock(mtx_);
            std::ostringstream sql;
            sql << "SELECT COUNT(*), IFNULL(AVG(time_ms),0), IFNULL(AVG(memory_kb),0), IFNULL(MAX(time_ms),0)"
                << " FROM submission WHERE state='done'"
                << " AND finish_time IS NOT NULL"
                << " AND finish_time >= NOW() - INTERVAL " << window_sec << " SECOND";
            if (mysql_query(&mysql_, sql.str().c_str()) != 0)
            {
                LOG(ERROR) << "统计判题耗时失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row != nullptr)
            {
                if (count)
                    *count = std::atoi(row[0]);
                if (avg_ms)
                    *avg_ms = static_cast<int>(std::atof(row[1]));
                if (avg_mem_kb)
                    *avg_mem_kb = static_cast<int>(std::atof(row[2]));
                if (max_ms)
                    *max_ms = std::atoi(row[3]);
            }
            mysql_free_result(res);
            return true;
        }

        // M2-1：近 window_sec 秒判完的条数，以及其中判题内部错误（SE）的条数。
        // 失败率不用非 AC（WA/CE 是用户行为），只统计系统错误，避免告警被正常错题淹没。
        bool FailureStats(int window_sec, int *done, int *failed)
        {
            if (window_sec <= 0)
                window_sec = 3600;
            std::lock_guard<std::mutex> lock(mtx_);
            std::ostringstream sql;
            sql << "SELECT COUNT(*), IFNULL(SUM(verdict='SE'),0)"
                << " FROM submission WHERE state='done'"
                << " AND finish_time IS NOT NULL"
                << " AND finish_time >= NOW() - INTERVAL " << window_sec << " SECOND";
            if (mysql_query(&mysql_, sql.str().c_str()) != 0)
            {
                LOG(ERROR) << "统计判题失败率失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row != nullptr)
            {
                if (done)
                    *done = std::atoi(row[0]);
                if (failed)
                    *failed = std::atoi(row[1]);
            }
            mysql_free_result(res);
            return true;
        }

        // D3-b：近 window_sec 秒已判完提交的等待/编译/墙钟统计。
        // 等待只算 judge_attempt>0；编译/墙钟用 NULLIF 排除旧数据的 0 值。
        bool TimingStats(int window_sec, WindowTimingStats *out)
        {
            if (out == nullptr)
                return false;
            if (window_sec <= 0)
                window_sec = 3600;
            std::lock_guard<std::mutex> lock(mtx_);
            std::ostringstream sql;
            sql << "SELECT COUNT(*),"
                << " IFNULL(AVG(CASE WHEN judge_attempt>0 THEN queue_wait_ms END),0),"
                << " IFNULL(MAX(CASE WHEN judge_attempt>0 THEN queue_wait_ms END),0),"
                << " IFNULL(AVG(NULLIF(compile_time_ms,0)),0),"
                << " IFNULL(MAX(compile_time_ms),0),"
                << " IFNULL(AVG(NULLIF(run_wall_ms,0)),0),"
                << " IFNULL(MAX(run_wall_ms),0),"
                << " IFNULL(SUM(requeue_count),0)"
                << " FROM submission WHERE state='done'"
                << " AND finish_time IS NOT NULL"
                << " AND finish_time >= NOW() - INTERVAL " << window_sec << " SECOND";
            if (mysql_query(&mysql_, sql.str().c_str()) != 0)
            {
                LOG(ERROR) << "统计判题耗时扩展失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row != nullptr)
            {
                out->count = row[0] ? std::atoi(row[0]) : 0;
                out->avg_wait_ms = row[1] ? static_cast<int>(std::atof(row[1])) : 0;
                out->max_wait_ms = row[2] ? std::atoi(row[2]) : 0;
                out->avg_compile_ms = row[3] ? static_cast<int>(std::atof(row[3])) : 0;
                out->max_compile_ms = row[4] ? std::atoi(row[4]) : 0;
                out->avg_run_wall_ms = row[5] ? static_cast<int>(std::atof(row[5])) : 0;
                out->max_run_wall_ms = row[6] ? std::atoi(row[6]) : 0;
                out->requeues = row[7] ? std::strtoll(row[7], nullptr, 10) : 0;
            }
            mysql_free_result(res);
            return true;
        }

        // D3-b：一次 GROUP BY 取回近窗口的提交分布。
        bool Distribution(int window_sec, std::vector<DistributionRow> *out)
        {
            if (out == nullptr)
                return false;
            if (window_sec <= 0)
                window_sec = 3600;
            std::lock_guard<std::mutex> lock(mtx_);
            std::ostringstream sql;
            sql << "SELECT language, mode, verdict, status, COUNT(*)"
                << " FROM submission WHERE state='done'"
                << " AND finish_time IS NOT NULL"
                << " AND finish_time >= NOW() - INTERVAL " << window_sec << " SECOND"
                << " GROUP BY language, mode, verdict, status"
                << " ORDER BY COUNT(*) DESC";
            if (mysql_query(&mysql_, sql.str().c_str()) != 0)
            {
                LOG(ERROR) << "统计提交分布失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                DistributionRow r;
                r.language = row[0] ? row[0] : "";
                r.mode = row[1] ? row[1] : "";
                r.verdict = row[2] ? row[2] : "";
                r.status = row[3] ? std::atoi(row[3]) : 0;
                r.count = row[4] ? std::atoi(row[4]) : 0;
                out->push_back(r);
            }
            mysql_free_result(res);
            return true;
        }

        // === M4-1 用户主页的只读查询 ===
        // 四项统计一次取回；TESTQ 是管理端临时验证题，所有统计一律排除。
        bool HomeStats(uint64_t user_id, UserHomeStats *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT COUNT(*), "
                "COUNT(DISTINCT CASE WHEN state='done' AND verdict='AC' THEN question_number END), "
                "COUNT(DISTINCT CASE WHEN state='done' THEN question_number END), "
                "COUNT(CASE WHEN state='done' AND verdict='AC' THEN 1 END) "
                "FROM submission WHERE user_id=" + std::to_string(user_id) +
                " AND question_number <> 'TESTQ'";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "统计用户主页失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            MYSQL_ROW row = mysql_fetch_row(res);
            if (row != nullptr)
            {
                out->total = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                out->solved = row[1] ? std::strtoull(row[1], nullptr, 10) : 0;
                out->attempted = row[2] ? std::strtoull(row[2], nullptr, 10) : 0;
                out->ac = row[3] ? std::strtoull(row[3], nullptr, 10) : 0;
            }
            mysql_free_result(res);
            return true;
        }

        // 用户最近提交（主页用）：LEFT JOIN 取题目标题，题目下线时 title 为空。
        bool ListRecentByUser(uint64_t user_id, int limit, std::vector<UserRecentRow> *out)
        {
            if (limit < 1)
                limit = 1;
            if (limit > 20)
                limit = 20;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT s.id, s.question_number, COALESCE(p.title, ''), s.verdict, s.state, "
                "s.time_ms, s.memory_kb, s.create_time "
                "FROM submission s LEFT JOIN problem p ON p.number = CAST(s.question_number AS UNSIGNED) "
                "WHERE s.user_id=" + std::to_string(user_id) + " AND s.question_number <> 'TESTQ' "
                "ORDER BY s.id DESC LIMIT " + std::to_string(limit);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询用户最近提交失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                UserRecentRow r;
                r.id = row[0] ? std::strtoull(row[0], nullptr, 10) : 0;
                r.question_number = row[1] ? row[1] : "";
                r.title = row[2] ? row[2] : "";
                r.verdict = row[3] ? row[3] : "";
                r.state = (row[4] && row[4][0]) ? row[4] : "done";
                r.time_ms = row[5] ? std::atoi(row[5]) : 0;
                r.memory_kb = row[6] ? std::atoi(row[6]) : 0;
                r.create_time = row[7] ? row[7] : "";
                out->push_back(r);
            }
            mysql_free_result(res);
            return true;
        }

        // 热力图：窗口内按日聚合的提交数，只返回有提交的日期（行数 ≤ 365）。
        // start_time 由 control 按本地时区生成，格式 "YYYY-MM-DD 00:00:00"。
        bool ListDailyCounts(uint64_t user_id, const std::string &start_time,
                             std::vector<DailyCount> *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT DATE(create_time), COUNT(*) "
                "FROM submission WHERE user_id=" + std::to_string(user_id) +
                " AND question_number <> 'TESTQ' "
                "AND create_time >= '" + Escape(start_time) + "' "
                "GROUP BY DATE(create_time) ORDER BY DATE(create_time)";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询用户热力图失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            out->clear();
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                DailyCount d;
                d.date = row[0] ? row[0] : "";
                d.count = row[1] ? std::atoi(row[1]) : 0;
                out->push_back(d);
            }
            mysql_free_result(res);
            return true;
        }

    private:
        // 按字节截断，但不把一个 UTF-8 多字节字符切成两半。
        // 0x80~0xBF 是续字节，落到续字节上就往前退，直到退到字符首字节之后。
        static std::string TruncateUtf8(const std::string &s, size_t limit)
        {
            if (s.size() <= limit)
                return s;
            size_t n = limit;
            while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
                --n;
            return s.substr(0, n);
        }

        // 转义：最坏情况每个字节变成 2 个字节（如 ' -> \'），所以开 2n+1 的缓冲
        std::string Escape(const std::string &in)
        {
            std::string out(in.size() * 2 + 1, '\0');
            unsigned long n = mysql_real_escape_string(&mysql_, &out[0], in.data(),
                                                       static_cast<unsigned long>(in.size()));
            if (n == static_cast<unsigned long>(-1))
                return std::string();
            out.resize(n);
            return out;
        }

        MYSQL mysql_;
        std::mutex mtx_;
    };
}
