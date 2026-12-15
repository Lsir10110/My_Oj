#pragma once
// M2-1a：运行指标采样表的访问层。
//
// 只用一条独立连接，和提交/审计等模型一样注册到 DbWatchdog。采样是后台线程，
// 任何一次失败都只记日志，不影响请求链路；表由 019_create_metrics.sql 创建。
#include <mysql/mysql.h>
#include <mutex>
#include <string>
#include <vector>
#include <cstdlib>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "db_conf.hpp"

namespace ns_metric_model
{
    using namespace ns_log;

    struct MetricSample
    {
        long long id = 0;
        std::string sample_time; // YYYY-MM-DD HH:MM，展示用
        int pending = 0;
        int judging = 0;
        int done = 0;
        int total = 0;
        int online_machines = 0;
        int total_machines = 0;
        int recent_done = 0;
        int recent_failed = 0;
        int avg_time_ms = 0;
        int max_time_ms = 0;
        // D3-b：等待/编译/墙钟与重排、后端失败、机器资源聚合
        int avg_wait_ms = 0;
        int max_wait_ms = 0;
        int avg_compile_ms = 0;
        int max_compile_ms = 0;
        int avg_run_wall_ms = 0;
        int max_run_wall_ms = 0;
        int recent_requeues = 0;
        int recent_backend_failures = 0;
        int min_disk_free_mb = 0;
        long long sum_temp_bytes = 0;
    };

    class MetricModel
    {
    public:
        MetricModel()
        {
            mysql_init(&mysql_);
            if (mysql_real_connect(&mysql_, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                   ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                   ns_db::db_port, nullptr, 0) == nullptr)
            {
                LOG(FATAL) << "连接MySQL失败(metric): " << mysql_error(&mysql_) << "\n";
                exit(1);
            }
            mysql_set_character_set(&mysql_, "utf8mb4");
            LOG(INFO) << "连接MySQL成功(metric)\n";
            ns_db::ConfigureSession(&mysql_);
            ns_db_guard::Registry::Add([this]() { return Ping(); });
        }

        bool Ping()
        {
            std::lock_guard<std::mutex> lock(mtx_);
            return mysql_ping(&mysql_) == 0;
        }

        bool Insert(const MetricSample &s)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "INSERT INTO metric_sample(pending,judging,done,total,online_machines,total_machines,"
                "recent_done,recent_failed,avg_time_ms,max_time_ms,"
                "avg_wait_ms,max_wait_ms,avg_compile_ms,max_compile_ms,"
                "avg_run_wall_ms,max_run_wall_ms,recent_requeues,recent_backend_failures,"
                "min_disk_free_mb,sum_temp_bytes) VALUES(" +
                std::to_string(NonNegative(s.pending)) + "," + std::to_string(NonNegative(s.judging)) + "," +
                std::to_string(NonNegative(s.done)) + "," + std::to_string(NonNegative(s.total)) + "," +
                std::to_string(NonNegative(s.online_machines)) + "," +
                std::to_string(NonNegative(s.total_machines)) + "," +
                std::to_string(NonNegative(s.recent_done)) + "," +
                std::to_string(NonNegative(s.recent_failed)) + "," +
                std::to_string(NonNegative(s.avg_time_ms)) + "," +
                std::to_string(NonNegative(s.max_time_ms)) + "," +
                std::to_string(NonNegative(s.avg_wait_ms)) + "," +
                std::to_string(NonNegative(s.max_wait_ms)) + "," +
                std::to_string(NonNegative(s.avg_compile_ms)) + "," +
                std::to_string(NonNegative(s.max_compile_ms)) + "," +
                std::to_string(NonNegative(s.avg_run_wall_ms)) + "," +
                std::to_string(NonNegative(s.max_run_wall_ms)) + "," +
                std::to_string(NonNegative(s.recent_requeues)) + "," +
                std::to_string(NonNegative(s.recent_backend_failures)) + "," +
                std::to_string(NonNegative(s.min_disk_free_mb)) + "," +
                std::to_string(NonNegativeLong(s.sum_temp_bytes)) + ")";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "写入指标采样失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            return true;
        }

        // 最近 limit 条（按时间正序返回，方便页面画趋势）。
        bool Recent(int limit, std::vector<MetricSample> *out)
        {
            if (limit < 1)
                limit = 1;
            if (limit > 1440)
                limit = 1440;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql =
                "SELECT id,DATE_FORMAT(sample_time,'%m-%d %H:%i'),pending,judging,done,total,"
                "online_machines,total_machines,recent_done,recent_failed,avg_time_ms,max_time_ms,"
                "avg_wait_ms,max_wait_ms,avg_compile_ms,max_compile_ms,"
                "avg_run_wall_ms,max_run_wall_ms,recent_requeues,recent_backend_failures,"
                "min_disk_free_mb,sum_temp_bytes "
                "FROM metric_sample ORDER BY id DESC LIMIT " +
                std::to_string(limit);
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "查询指标采样失败: " << mysql_error(&mysql_) << "\n";
                return false;
            }
            MYSQL_RES *res = mysql_store_result(&mysql_);
            if (res == nullptr)
                return false;
            std::vector<MetricSample> rows;
            MYSQL_ROW row;
            while ((row = mysql_fetch_row(res)) != nullptr)
            {
                MetricSample s;
                s.id = row[0] ? strtoll(row[0], nullptr, 10) : 0;
                s.sample_time = row[1] ? row[1] : "";
                s.pending = row[2] ? atoi(row[2]) : 0;
                s.judging = row[3] ? atoi(row[3]) : 0;
                s.done = row[4] ? atoi(row[4]) : 0;
                s.total = row[5] ? atoi(row[5]) : 0;
                s.online_machines = row[6] ? atoi(row[6]) : 0;
                s.total_machines = row[7] ? atoi(row[7]) : 0;
                s.recent_done = row[8] ? atoi(row[8]) : 0;
                s.recent_failed = row[9] ? atoi(row[9]) : 0;
                s.avg_time_ms = row[10] ? atoi(row[10]) : 0;
                s.max_time_ms = row[11] ? atoi(row[11]) : 0;
                s.avg_wait_ms = row[12] ? atoi(row[12]) : 0;
                s.max_wait_ms = row[13] ? atoi(row[13]) : 0;
                s.avg_compile_ms = row[14] ? atoi(row[14]) : 0;
                s.max_compile_ms = row[15] ? atoi(row[15]) : 0;
                s.avg_run_wall_ms = row[16] ? atoi(row[16]) : 0;
                s.max_run_wall_ms = row[17] ? atoi(row[17]) : 0;
                s.recent_requeues = row[18] ? atoi(row[18]) : 0;
                s.recent_backend_failures = row[19] ? atoi(row[19]) : 0;
                s.min_disk_free_mb = row[20] ? atoi(row[20]) : 0;
                s.sum_temp_bytes = row[21] ? (long long)strtoull(row[21], nullptr, 10) : 0;
                rows.push_back(s);
            }
            mysql_free_result(res);
            for (std::vector<MetricSample>::reverse_iterator it = rows.rbegin(); it != rows.rend(); ++it)
                out->push_back(*it);
            return true;
        }

        // 返回删除条数；days<=0 不清理，返回 0。失败返回 -1。
        int DeleteBefore(int days)
        {
            if (days <= 0)
                return 0;
            std::lock_guard<std::mutex> lock(mtx_);
            std::string sql = "DELETE FROM metric_sample WHERE sample_time < NOW() - INTERVAL " +
                              std::to_string(days) + " DAY";
            if (mysql_query(&mysql_, sql.c_str()) != 0)
            {
                LOG(ERROR) << "清理指标采样失败: " << mysql_error(&mysql_) << "\n";
                return -1;
            }
            return static_cast<int>(mysql_affected_rows(&mysql_));
        }

    private:
        static int NonNegative(int v) { return v < 0 ? 0 : v; }
        static long long NonNegativeLong(long long v) { return v < 0 ? 0 : v; }

        MYSQL mysql_;
        std::mutex mtx_;
    };
} // namespace ns_metric_model
