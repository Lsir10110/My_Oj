#pragma once
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <ctime>
#include <jsoncpp/json/json.h>
#include "../../../libs/common/Log.hpp"
#include "oj_view.hpp"
#include "submission_model.hpp"
#include "judge_event_model.hpp"
#include "judge_machine_pool.hpp"

namespace ns_control
{
    using namespace ns_log;
    // 指标聚合/序列化与短期判题事件的只读查询、清理。
    class MetricsControl
    {
    public:
        MetricsControl(ns_judge_pool::JudgeMachinePool *machine_pool,
                       ns_submission_model::SubmissionModel *submission_model,
                       ns_judge_event_model::JudgeEventModel *judge_event_model)
            : machine_pool_(machine_pool), submission_model_(submission_model),
              judge_event_model_(judge_event_model) {}
        // N4：观测性数据（队列长度 / 近 1 小时耗时 / 判题机状态）。
        // 只读快照：不写库、不改调度状态，所以随便刷也不会影响判题。
        ns_view::MetricsData Metrics()
        {
            ns_view::MetricsData d;
            d.pending = submission_model_->CountByState("pending");
            d.judging = submission_model_->CountByState("judging");
            d.done = submission_model_->CountByState("done");
            d.total = submission_model_->Total();

            int cnt = 0, avg_ms = 0, avg_mem = 0, max_ms = 0;
            if (!submission_model_->Stats(3600, &cnt, &avg_ms, &avg_mem, &max_ms))
                cnt = -1;
            d.recent_count = cnt;
            d.avg_ms = avg_ms;
            d.avg_mem_kb = avg_mem;
            d.max_ms = max_ms;

            int done_recent = 0, failed = 0;
            if (!submission_model_->FailureStats(3600, &done_recent, &failed))
            {
                done_recent = -1;
                failed = -1;
            }
            d.recent_failed = failed;
            d.recent_fail_pct = (done_recent > 0 && failed >= 0)
                                    ? (failed * 100 / done_recent)
                                    : -1;

            // D3-b：等待/编译/墙钟、重排与后端失败的近 1 小时统计。
            ns_submission_model::WindowTimingStats ts;
            if (submission_model_->TimingStats(3600, &ts))
            {
                d.avg_wait_ms = ts.avg_wait_ms;
                d.max_wait_ms = ts.max_wait_ms;
                d.avg_compile_ms = ts.avg_compile_ms;
                d.max_compile_ms = ts.max_compile_ms;
                d.avg_run_wall_ms = ts.avg_run_wall_ms;
                d.max_run_wall_ms = ts.max_run_wall_ms;
                d.recent_requeues = static_cast<int>(ts.requeues > 2147483647LL ? 2147483647LL : ts.requeues);
            }
            else
            {
                d.avg_wait_ms = d.max_wait_ms = -1;
                d.avg_compile_ms = d.max_compile_ms = -1;
                d.avg_run_wall_ms = d.max_run_wall_ms = -1;
                d.recent_requeues = -1;
            }
            int backend_failures = 0;
            if (judge_event_model_->CountSince(3600, "backend_fail", &backend_failures))
            {
                d.recent_backend_failures = backend_failures;
                d.failures_total = backend_failures;
            }
            else
            {
                d.recent_backend_failures = -1;
                d.failures_total = -1;
            }
            std::vector<ns_judge_event_model::JudgeEvent> events;
            if (judge_event_model_->RecentFailures(5, &events))
            {
                for (size_t i = 0; i < events.size(); i++)
                {
                    ns_view::MetricsFailure f;
                    f.time = events[i].create_time;
                    f.submission_id = events[i].submission_id;
                    f.attempt = events[i].judge_attempt;
                    f.machine = events[i].machine;
                    f.code = events[i].code;
                    f.detail = events[i].detail;
                    d.failures.push_back(f);
                }
            }

            // D3-b：语言/模式/结论/终止原因分布。
            std::vector<ns_submission_model::DistributionRow> rows;
            if (submission_model_->Distribution(3600, &rows))
            {
                auto pct_of = [](int count, int total) -> int {
                    if (total <= 0 || count <= 0)
                        return 0;
                    return (count * 100 + total / 2) / total;
                };
                auto add_item = [](ns_view::MetricsDistItem *item, const std::string &key,
                                   const std::string &label, int count) {
                    item->key = key;
                    item->label = label;
                    item->count = count;
                };
                std::map<std::string, int> lang_counts, mode_counts, verdict_counts;
                std::map<std::string, ns_view::MetricsDistItem> term;
                int term_total = 0;
                for (size_t i = 0; i < rows.size(); i++)
                {
                    const std::string lang = rows[i].language.empty() ? "未知" : rows[i].language;
                    const std::string mode = rows[i].mode.empty() ? "未知" : rows[i].mode;
                    const std::string verdict = rows[i].verdict.empty() ? "未知" : rows[i].verdict;
                    lang_counts[lang] += rows[i].count;
                    mode_counts[mode] += rows[i].count;
                    verdict_counts[verdict] += rows[i].count;
                    if (rows[i].verdict == "TLE" || rows[i].verdict == "MLE" || rows[i].verdict == "RE")
                    {
                        const int st = rows[i].status;
                        auto signal_name = [](int sig) -> std::string {
                            switch (sig)
                            {
                            case 4: return "SIGILL";
                            case 6: return "SIGABRT";
                            case 7: return "SIGBUS";
                            case 8: return "SIGFPE";
                            case 9: return "SIGKILL";
                            case 11: return "SIGSEGV";
                            case 24: return "SIGXCPU";
                            case 25: return "SIGXFSZ";
                            case 31: return "SIGSYS";
                            default: return "SIG" + std::to_string(sig);
                            }
                        };
                        std::string prefix = rows[i].verdict == "TLE" ? "超时"
                                             : rows[i].verdict == "MLE" ? "内存超限"
                                                                        : "运行错误";
                        std::string key, label;
                        if (st >= 128)
                        {
                            const std::string sn = signal_name(st - 128);
                            key = sn;
                            label = prefix + "(" + sn + ", " + std::to_string(st) + ")";
                        }
                        else
                        {
                            key = "exit(" + std::to_string(st) + ")";
                            label = prefix + "(" + key + ")";
                        }
                        auto it = term.find(key);
                        if (it == term.end())
                        {
                            ns_view::MetricsDistItem item;
                            item.key = key;
                            item.label = label;
                            term[key] = item;
                        }
                        term[key].count += rows[i].count;
                        term_total += rows[i].count;
                    }
                }
                auto build = [&](const std::map<std::string, int> &counts,
                                 std::vector<ns_view::MetricsDistItem> *out) {
                    int total = 0;
                    for (std::map<std::string, int>::const_iterator it = counts.begin(); it != counts.end(); ++it)
                        total += it->second;
                    for (std::map<std::string, int>::const_iterator it = counts.begin(); it != counts.end(); ++it)
                    {
                        ns_view::MetricsDistItem item;
                        add_item(&item, it->first, it->first, it->second);
                        item.pct = pct_of(it->second, total);
                        out->push_back(item);
                    }
                    std::sort(out->begin(), out->end(),
                              [](const ns_view::MetricsDistItem &a, const ns_view::MetricsDistItem &b) {
                                  if (a.count != b.count)
                                      return a.count > b.count;
                                  return a.key < b.key;
                              });
                };
                build(lang_counts, &d.dist_language);
                build(mode_counts, &d.dist_mode);
                build(verdict_counts, &d.dist_verdict);
                std::vector<ns_view::MetricsDistItem> term_items;
                for (std::map<std::string, ns_view::MetricsDistItem>::const_iterator it = term.begin();
                     it != term.end(); ++it)
                {
                    ns_view::MetricsDistItem item = it->second;
                    item.pct = pct_of(item.count, term_total);
                    term_items.push_back(item);
                }
                std::sort(term_items.begin(), term_items.end(),
                          [](const ns_view::MetricsDistItem &a, const ns_view::MetricsDistItem &b) {
                              if (a.count != b.count)
                                  return a.count > b.count;
                              return a.key < b.key;
                          });
                if (term_items.size() > 8)
                {
                    int rest = 0;
                    for (size_t i = 8; i < term_items.size(); i++)
                        rest += term_items[i].count;
                    term_items.resize(8);
                    ns_view::MetricsDistItem other;
                    other.key = "其他";
                    other.label = "其他";
                    other.count = rest;
                    other.pct = pct_of(rest, term_total);
                    term_items.push_back(other);
                }
                d.dist_termination = term_items;
            }

            char buf[32];
            time_t now = time(nullptr);
            struct tm tm_now;
            localtime_r(&now, &tm_now);
            strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_now);
            d.server_time = buf;

            Json::Value arr = machine_pool_->Snapshot();
            bool any_stats = false;
            long long min_disk = 0;
            long long sum_temp = 0;
            for (Json::ArrayIndex i = 0; i < arr.size(); i++)
            {
                ns_view::MetricsMachine m;
                m.addr = arr[i]["addr"].asString();
                m.online = arr[i]["online"].asBool();
                m.load = arr[i]["load"].asUInt64();
                m.fail_streak = arr[i]["fail_streak"].asInt();
                m.has_stats = arr[i]["has_stats"].asBool();
                m.disk_free_mb = (long long)arr[i]["disk_free_mb"].asUInt64();
                m.temp_bytes = (long long)arr[i]["temp_bytes"].asUInt64();
                m.running = arr[i]["running"].asInt();
                m.max_concurrent = arr[i]["max_concurrent"].asInt();
                if (m.online && m.has_stats)
                {
                    if (!any_stats || m.disk_free_mb < min_disk)
                        min_disk = m.disk_free_mb;
                    any_stats = true;
                    sum_temp += m.temp_bytes;
                }
                if (m.online)
                    d.online_machines++;
                d.machines.push_back(m);
            }
            d.total_machines = static_cast<int>(d.machines.size());
            d.min_disk_free_mb = any_stats ? min_disk : 0;
            d.sum_temp_bytes = sum_temp;
            return d;
        }

        // 给脚本/监控用的 JSON 版本（页面用 Metrics()）
        std::string MetricsJson()
        {
            ns_view::MetricsData d = Metrics();
            Json::Value root;
            root["queue"]["pending"] = d.pending;
            root["queue"]["judging"] = d.judging;
            root["queue"]["done"] = d.done;
            root["queue"]["total"] = d.total;
            root["recent"]["window_sec"] = 3600;
            root["recent"]["count"] = d.recent_count;
            root["recent"]["avg_time_ms"] = d.avg_ms;
            root["recent"]["avg_memory_kb"] = d.avg_mem_kb;
            root["recent"]["max_time_ms"] = d.max_ms;
            root["recent"]["failed"] = d.recent_failed;
            root["recent"]["fail_pct"] = d.recent_fail_pct;
            root["recent"]["avg_wait_ms"] = d.avg_wait_ms;
            root["recent"]["max_wait_ms"] = d.max_wait_ms;
            root["recent"]["avg_compile_ms"] = d.avg_compile_ms;
            root["recent"]["max_compile_ms"] = d.max_compile_ms;
            root["recent"]["avg_run_wall_ms"] = d.avg_run_wall_ms;
            root["recent"]["max_run_wall_ms"] = d.max_run_wall_ms;
            root["recent"]["requeues"] = d.recent_requeues;
            root["recent"]["backend_failures"] = d.recent_backend_failures;
            root["machines_online"] = d.online_machines;
            root["machines_total"] = d.total_machines;
            root["server_time"] = d.server_time;

            auto dist_json = [](const std::vector<ns_view::MetricsDistItem> &items, bool with_label) {
                Json::Value arr(Json::arrayValue);
                for (size_t i = 0; i < items.size(); i++)
                {
                    Json::Value it;
                    it["key"] = items[i].key;
                    if (with_label)
                        it["label"] = items[i].label;
                    it["count"] = items[i].count;
                    it["pct"] = items[i].pct;
                    arr.append(it);
                }
                return arr;
            };
            root["distributions"]["language"] = dist_json(d.dist_language, false);
            root["distributions"]["mode"] = dist_json(d.dist_mode, false);
            root["distributions"]["verdict"] = dist_json(d.dist_verdict, false);
            root["distributions"]["termination"] = dist_json(d.dist_termination, true);

            root["failures"]["total"] = d.failures_total;
            Json::Value fail_events(Json::arrayValue);
            for (size_t i = 0; i < d.failures.size(); i++)
            {
                Json::Value e;
                e["time"] = d.failures[i].time;
                e["submission_id"] = (Json::UInt64)d.failures[i].submission_id;
                e["attempt"] = d.failures[i].attempt;
                e["machine"] = d.failures[i].machine;
                e["code"] = d.failures[i].code;
                e["detail"] = d.failures[i].detail;
                fail_events.append(e);
            }
            root["failures"]["events"] = fail_events;

            Json::Value ms(Json::arrayValue);
            for (size_t i = 0; i < d.machines.size(); i++)
            {
                Json::Value m;
                m["addr"] = d.machines[i].addr;
                m["online"] = d.machines[i].online;
                m["load"] = (Json::UInt64)d.machines[i].load;
                m["fail_streak"] = d.machines[i].fail_streak;
                m["has_stats"] = d.machines[i].has_stats;
                m["disk_free_mb"] = (Json::UInt64)d.machines[i].disk_free_mb;
                m["temp_bytes"] = (Json::UInt64)d.machines[i].temp_bytes;
                m["running"] = d.machines[i].running;
                m["max_concurrent"] = d.machines[i].max_concurrent;
                ms.append(m);
            }
            root["machines"] = ms;
            Json::StreamWriterBuilder wb;
            wb["emitUTF8"] = true;
            wb["indentation"] = "";
            return Json::writeString(wb, root);
        }

        // D3-b：清理短期判题事件；与 metric_sample 使用同一后台清理节拍。
        int CleanupJudgeEvents(int days)
        {
            if (days <= 0)
                return 0;
            int n = judge_event_model_->DeleteBefore(days);
            if (n > 0)
                LOG(INFO) << "清理判题事件 " << n << " 条（保留 " << days << " 天）\n";
            return n;
        }
    private:
        ns_judge_pool::JudgeMachinePool *machine_pool_;
        ns_submission_model::SubmissionModel *submission_model_;
        ns_judge_event_model::JudgeEventModel *judge_event_model_;
    };
}
