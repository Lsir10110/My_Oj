#pragma once
#include <assert.h>
#include <iostream>
#include <vector>
#include <fstream>
#include <algorithm>
#include <mutex>
#include <signal.h>
#include <dirent.h>
#include <sstream>
#include <thread>
#include <chrono>
#include <ctime>
#include <atomic>
#include <random>
#include <map>
#include <utility>
#include <jsoncpp/json/json.h>
#include "../../../libs/vendor/httplib.h"
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/Util.hpp"
#include "oj_model.hpp"
#include "oj_view.hpp"
#include "submission_model.hpp"
#include "judge_event_model.hpp"
#include "problem_status_model.hpp"
#include "../../../libs/common/JudgeToken.hpp"

namespace ns_control
{
    using namespace ns_view;
    using namespace ns_model;
    using namespace ns_log;
    Model model_;
    View view_;
    struct MachineStats
    {
        bool has_stats = false;
        uint64_t temp_bytes = 0;
        uint64_t disk_free_mb = 0;
        int running = 0;
        int max_concurrent = 0;
    };
    class Machine
    {
    public:
        Machine() : ip(""), port(0), load(0), mtx(nullptr), fail_streak(0) {}
        ~Machine() {}

    public:
        void IncLoad()
        {
            if (mtx)
                mtx->lock();
            load++;
            if (mtx)
                mtx->unlock();
        }
        void ResetLoad()
        {
            if (mtx)
                mtx->lock();
            load = 0;
            if (mtx)
                mtx->unlock();
        }
        void DecLoad()
        {
            if (mtx)
                mtx->lock();
            load--;
            if (mtx)
                mtx->unlock();
        }
        uint64_t Load()
        {
            uint64_t _load = 0;
            if (mtx)
                mtx->lock();
            _load = load;
            if (mtx)
                mtx->unlock();
            return _load;
        }

        // 连续探活失败次数：一台活着的机器偶尔丢一次 /hello 不该立刻摘除，
        // 连续 kFailThreshold 次失败才认为它真死了（N4：把"被动摘除"变成"主动发现"）。
        void NoteProbe(bool ok)
        {
            if (mtx)
                mtx->lock();
            fail_streak = ok ? 0 : (fail_streak + 1);
            if (mtx)
                mtx->unlock();
        }
        int FailStreak()
        {
            int n = 0;
            if (mtx)
                mtx->lock();
            n = fail_streak;
            if (mtx)
                mtx->unlock();
            return n;
        }
        void SetStats(const MachineStats &s)
        {
            if (mtx)
                mtx->lock();
            has_stats = s.has_stats;
            temp_bytes = s.temp_bytes;
            disk_free_mb = s.disk_free_mb;
            running = s.running;
            max_concurrent = s.max_concurrent;
            if (mtx)
                mtx->unlock();
        }
        MachineStats Stats()
        {
            MachineStats s;
            if (mtx)
                mtx->lock();
            s.has_stats = has_stats;
            s.temp_bytes = temp_bytes;
            s.disk_free_mb = disk_free_mb;
            s.running = running;
            s.max_concurrent = max_concurrent;
            if (mtx)
                mtx->unlock();
            return s;
        }

    public:
        std::string ip;
        int port;
        uint64_t load;
        std::mutex *mtx;
        int fail_streak;
        bool has_stats = false;
        uint64_t temp_bytes = 0;
        uint64_t disk_free_mb = 0;
        int running = 0;
        int max_concurrent = 0;
    };
    const std::string service_machine = "./conf/service_machine.conf";
    class LoadBlance
    {
    public:
        LoadBlance()
        {
            LOG(DEBUG) << "加载机器...\n";
            assert(LoadConf(service_machine));
            LOG(INFO) << "加载" << service_machine << "成功" << "\n";
        }
        ~LoadBlance() {}

    public:
        bool LoadConf(const std::string &machine_list)
        {
            std::ifstream in(machine_list);
            if (!in.is_open())
            {
                LOG(FATAL) << "加载" << machine_list << "失败" << "\n";
                return false;
            }
            std::string line;
            std::vector<std::string> tokens;
            while (getline(in, line))
            {
                StringUtil::SplitString(line, &tokens, ":");
                Machine m;
                m.ip = tokens[0];
                m.port = std::atoi(tokens[1].c_str());
                m.load = 0;
                m.fail_streak = 0;
                m.mtx = new std::mutex();

                online_machines.push_back(machines.size());
                machines.push_back(m);
            }
            in.close();
            return true;
        }
        bool SmartChoice(int *id, Machine **m)
        {
            // 采用轮询方式进行主机调度
            mtx.lock();
            if (online_machines.size() == 0)
            {
                mtx.unlock();
                // 全离线不再是致命的：恢复线程会周期探测，RequestBackend 也会立刻再探一次。
                // 这里做节流，避免 worker 每 500ms 轮询时刷屏。
                static std::atomic<time_t> last_warn(0);
                time_t now = time(nullptr);
                time_t prev = last_warn.load();
                if (now - prev >= 10 && last_warn.compare_exchange_strong(prev, now))
                    LOG(ERROR) << "后端主机已经全部离线，等待自动恢复\n";
                return false;
            }
            // 先找最小负载，再在"同样最小"的机器里轮转。
            // 以前总是取列表第一台，空闲时所有请求都压到 8081，8082 只是后备：
            // 一台机器死掉而没人选中它时，状态页还会一直显示它在线。
            size_t start = rr_.fetch_add(1) % online_machines.size();
            int best = online_machines[start];
            uint64_t min_load = machines[best].Load();
            for (size_t k = 1; k < online_machines.size(); k++)
            {
                int idx = online_machines[(start + k) % online_machines.size()];
                uint64_t tem_load = machines[idx].Load();
                if (tem_load < min_load)
                {
                    min_load = tem_load;
                    best = idx;
                }
            }
            *id = best;
            *m = &machines[best];
            mtx.unlock();
            return true;
        }
        void OfflineMachine(int id)
        {
            mtx.lock();
            for (auto iter = online_machines.begin(); iter != online_machines.end(); iter++)
            {
                if (*iter == id)
                {
                    machines[*iter].ResetLoad();
                    machines[*iter].SetStats(MachineStats());
                    offline_machines.push_back(*iter);
                    online_machines.erase(iter);
                    break;
                }
            }
            mtx.unlock();
        }
        // 判题机 token 配错：这不是"临时抖动"，探活恢复不能把它反复捞回来。
        // 标记后一直离线，直到改对 token 并重启 oj_server。
        void MarkAuthFailed(int id)
        {
            std::lock_guard<std::mutex> lock(mtx);
            if (std::find(auth_failed_.begin(), auth_failed_.end(), id) == auth_failed_.end())
            {
                auth_failed_.push_back(id);
                LOG(ERROR) << "判题机 " << machines[id].ip << ":" << machines[id].port
                           << " 鉴权失败（401），已摘除；请检查两边 conf/judge_token\n";
            }
            auto iter = std::find(online_machines.begin(), online_machines.end(), id);
            if (iter != online_machines.end())
            {
                machines[id].ResetLoad();
                machines[id].SetStats(MachineStats());
                offline_machines.push_back(id);
                online_machines.erase(iter);
            }
        }

        void OnlineMachine()
        {
            mtx.lock();
            for (int id : offline_machines)
            {
                if (std::find(auth_failed_.begin(), auth_failed_.end(), id) == auth_failed_.end())
                    online_machines.push_back(id);
            }
            offline_machines.erase(offline_machines.begin(), offline_machines.end());
            mtx.unlock();
            LOG(INFO) << "全部主机重新上线！\n";
        }
        // === 判题机自动恢复 ===
        // 单台探活：GET /hello 返回 200 即认为存活（/hello 本来就不校验 token，恢复流程不能用业务接口探活）
        static bool ProbeOne(const Machine &m, MachineStats *out = nullptr)
        {
            if (out != nullptr)
                *out = MachineStats();
            httplib::Client cli(m.ip, m.port);
            cli.set_connection_timeout(1, 0);
            cli.set_read_timeout(2, 0);
            auto res = cli.Get("/hello");
            if (!(res && res->status == 200))
                return false;
            // 第 46 轮：/hello 不校验 token，"机器活着但 token 配错"要等真判题才炸。
            // D3-b：/ping 同时带回机器资源；缺字段/旧版本按 has_stats=false，仍保持在线。
            httplib::Headers headers;
            if (!ns_judge_token::Get().empty())
                headers.emplace(ns_judge_token::HeaderName(), ns_judge_token::Get());
            auto ping = cli.Get("/ping", headers);
            if (ping && ping->status == 401)
            {
                static std::atomic<time_t> last_warn(0);
                time_t now = time(nullptr);
                time_t prev = last_warn.load();
                if (now - prev >= 300 && last_warn.compare_exchange_strong(prev, now))
                    LOG(WARNING) << "判题机 " << m.ip << ":" << m.port
                                 << " 在线，但 X-Judge-Token 不匹配（检查两边的 conf/judge_token）\n";
                return true;
            }
            if (!(ping && ping->status == 200))
                return true; // 存活但资源不可用（不因 /ping 失败摘除机器）
            Json::Value root;
            Json::Reader reader;
            if (!reader.parse(ping->body, root) || !root.isObject())
                return true;
            if (root.isMember("status") && root["status"].asInt() != 0)
                return true;
            if (root.isMember("temp_bytes") && root.isMember("disk_free_mb") &&
                root.isMember("running") && root.isMember("max_concurrent") && out != nullptr)
            {
                out->has_stats = true;
                out->temp_bytes = root["temp_bytes"].asUInt64();
                out->disk_free_mb = root["disk_free_mb"].asUInt64();
                out->running = root["running"].asInt();
                out->max_concurrent = root["max_concurrent"].asInt();
            }
            return true;
        }

        // 探测所有离线机器，把活着的捞回在线列表，返回本次恢复的台数。
        // 注意：网络探测不能持 mtx（会把 SmartChoice 一起堵死），所以"取名单 -> 探测 -> 回写"分三段。
        int RecoverOffline()
        {
            std::lock_guard<std::mutex> probe_lock(probe_mtx); // 串行化：避免恢复线程与手动恢复同时探
            std::vector<int> candidates;
            {
                std::lock_guard<std::mutex> lock(mtx);
                for (int id : offline_machines)
                    if (std::find(auth_failed_.begin(), auth_failed_.end(), id) == auth_failed_.end())
                        candidates.push_back(id);
            }
            if (candidates.empty())
                return 0;

            std::vector<std::pair<int, MachineStats>> alive;
            for (size_t i = 0; i < candidates.size(); i++)
            {
                MachineStats st;
                if (ProbeOne(machines[candidates[i]], &st))
                    alive.push_back(std::make_pair(candidates[i], st));
            }
            if (alive.empty())
                return 0;

            std::lock_guard<std::mutex> lock(mtx);
            int recovered = 0;
            for (size_t i = 0; i < alive.size(); i++)
            {
                const int id = alive[i].first;
                auto iter = std::find(offline_machines.begin(), offline_machines.end(), id);
                if (iter == offline_machines.end())
                    continue; // 探测期间被别的路径改过
                offline_machines.erase(iter);
                machines[id].ResetLoad();
                machines[id].SetStats(alive[i].second);
                online_machines.push_back(id);
                recovered++;
                LOG(INFO) << "判题机 " << machines[id].ip << ":" << machines[id].port << " 探测存活，已重新上线\n";
            }
            return recovered;
        }

        // 周期健康检查（N4）：在线机器也探，而不是等"被选中且失败"才被动摘除。
        //   - 在线 + 连续 kFailThreshold 次失败 -> 摘除（避免单次抖动就下线）
        //   - 离线 + 探测成功            -> 立即恢复
        // 返回状态发生变化的台数；newly_offline 回填本次被摘除的机器 id。
        int ProbeAll(std::vector<int> *newly_offline = nullptr)
        {
            std::lock_guard<std::mutex> probe_lock(probe_mtx);

            struct Item
            {
                int id;
                std::string ip;
                int port;
                bool online;
            };
            std::vector<Item> items;
            {
                std::lock_guard<std::mutex> lock(mtx);
                for (size_t i = 0; i < machines.size(); i++)
                {
                    const bool on = std::find(online_machines.begin(), online_machines.end(), (int)i) != online_machines.end();
                    Item it;
                    it.id = (int)i;
                    it.ip = machines[i].ip;
                    it.port = machines[i].port;
                    it.online = on;
                    items.push_back(it);
                }
            }

            // 探测阶段不持 mtx：这里可能要卡 2 秒，不能让 SmartChoice 陪着等
            struct ProbeResult
            {
                bool ok;
                MachineStats stats;
            };
            std::vector<ProbeResult> results;
            for (size_t i = 0; i < items.size(); i++)
            {
                Machine probe;
                probe.ip = items[i].ip;
                probe.port = items[i].port;
                ProbeResult r;
                r.ok = ProbeOne(probe, &r.stats);
                results.push_back(r);
            }

            int changed = 0;
            std::lock_guard<std::mutex> lock(mtx);
            for (size_t i = 0; i < items.size(); i++)
            {
                const int id = items[i].id;
                const bool ok = results[i].ok;
                machines[id].NoteProbe(ok);
                machines[id].SetStats(ok ? results[i].stats : MachineStats());

                if (items[i].online && !ok)
                {
                    if (machines[id].FailStreak() >= kFailThreshold)
                    {
                        auto iter = std::find(online_machines.begin(), online_machines.end(), id);
                        if (iter != online_machines.end())
                        {
                            machines[id].ResetLoad();
                            online_machines.erase(iter);
                            offline_machines.push_back(id);
                            changed++;
                            if (newly_offline)
                                newly_offline->push_back(id);
                            LOG(ERROR) << "判题机 " << machines[id].ip << ":" << machines[id].port
                                       << " 连续 " << machines[id].FailStreak() << " 次探活失败，已摘除\n";
                        }
                    }
                }
                else if (!items[i].online && ok &&
                         std::find(auth_failed_.begin(), auth_failed_.end(), id) == auth_failed_.end())
                {
                    auto iter = std::find(offline_machines.begin(), offline_machines.end(), id);
                    if (iter != offline_machines.end())
                    {
                        offline_machines.erase(iter);
                        machines[id].ResetLoad();
                        online_machines.push_back(id);
                        changed++;
                        LOG(INFO) << "判题机 " << machines[id].ip << ":" << machines[id].port << " 探测存活，已重新上线\n";
                    }
                }
            }
            return changed;
        }

        // 给管理端看的状态快照
        Json::Value Snapshot()
        {
            Json::Value arr(Json::arrayValue);
            std::lock_guard<std::mutex> lock(mtx);
            for (size_t i = 0; i < machines.size(); i++)
            {
                Json::Value m;
                m["id"] = (int)i;
                m["addr"] = machines[i].ip + ":" + std::to_string(machines[i].port);
                m["online"] = std::find(online_machines.begin(), online_machines.end(), (int)i) != online_machines.end();
                m["load"] = (Json::UInt64)machines[i].Load();
                m["fail_streak"] = machines[i].FailStreak();
                const MachineStats st = machines[i].Stats();
                m["has_stats"] = st.has_stats;
                m["disk_free_mb"] = (Json::UInt64)st.disk_free_mb;
                m["temp_bytes"] = (Json::UInt64)st.temp_bytes;
                m["running"] = st.running;
                m["max_concurrent"] = st.max_concurrent;
                m["auth_failed"] = std::find(auth_failed_.begin(), auth_failed_.end(), (int)i) != auth_failed_.end();
                arr.append(m);
            }
            return arr;
        }

        // for test
        void ShowMachines()
        {
            mtx.lock();
            std::cout << "当前在线主机：";
            for (auto iter : online_machines)
            {
                std::cout << iter << " ";
            }
            std::cout << std::endl;
            std::cout << "当前离线主机：";
            for (auto iter : offline_machines)
            {
                std::cout << iter << " ";
            }
            std::cout << std::endl;
            mtx.unlock();
        }

    private:
        std::vector<Machine> machines;

        std::vector<int> online_machines;

        std::vector<int> offline_machines;
        std::vector<int> auth_failed_;

        std::mutex mtx;

        std::mutex probe_mtx; // 串行化探活，避免多个恢复入口同时敲同一台机器

        std::atomic<size_t> rr_{0}; // 负载并列时的轮转游标

        static const int kFailThreshold = 2; // 连续失败几次才摘除
    };
    // 单次同步请求或无法关联到具体提交的请求，用毫秒时间戳 + 进程内序号生成 req trace。
    static std::string MakeJudgeRequestTrace()
    {
        static std::atomic<unsigned long long> seq(0);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
        return "req=" + std::to_string(ms) + "-" + std::to_string(++seq);
    }

    class Control
    {
    public:
        // M3-1：重判时队列积压上限（pending+judging）
        static const int kRejudgeQueueLimit = 200;
        static const int kUserPendingLimit = 5;
        static const int kGlobalQueueLimit = 200;

        Control()
        {
        }
        ~Control()
        {
            Stop();
        }
        // 手动静默恢复（SIGQUIT）：不探测，直接把全部离线机器标回在线。
        // 保留它是因为线上出问题时需要一个"我说了算"的开关；探测式的恢复见 RecoverJudgeMachines。
        void Recovery()
        {
            loadblance_.OnlineMachine();
        }

        // 探测式恢复：只把真正活着的机器捞回来，返回恢复台数
        int RecoverJudgeMachines()
        {
            return loadblance_.RecoverOffline();
        }

        // N4：观测性数据（队列长度 / 近 1 小时耗时 / 判题机状态）。
        // 只读快照：不写库、不改调度状态，所以随便刷也不会影响判题。
        ns_view::MetricsData Metrics()
        {
            ns_view::MetricsData d;
            d.pending = submission_model_.CountByState("pending");
            d.judging = submission_model_.CountByState("judging");
            d.done = submission_model_.CountByState("done");
            d.total = submission_model_.Total();

            int cnt = 0, avg_ms = 0, avg_mem = 0, max_ms = 0;
            if (!submission_model_.Stats(3600, &cnt, &avg_ms, &avg_mem, &max_ms))
                cnt = -1;
            d.recent_count = cnt;
            d.avg_ms = avg_ms;
            d.avg_mem_kb = avg_mem;
            d.max_ms = max_ms;

            int done_recent = 0, failed = 0;
            if (!submission_model_.FailureStats(3600, &done_recent, &failed))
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
            if (submission_model_.TimingStats(3600, &ts))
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
            if (judge_event_model_.CountSince(3600, "backend_fail", &backend_failures))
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
            if (judge_event_model_.RecentFailures(5, &events))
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
            if (submission_model_.Distribution(3600, &rows))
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

            Json::Value arr = loadblance_.Snapshot();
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
            int n = judge_event_model_.DeleteBefore(days);
            if (n > 0)
                LOG(INFO) << "清理判题事件 " << n << " 条（保留 " << days << " 天）\n";
            return n;
        }

        std::string JudgeMachineSnapshot()
        {
            Json::StreamWriterBuilder wb;
            wb["emitUTF8"] = true;
            wb["indentation"] = "";
            return Json::writeString(wb, loadblance_.Snapshot());
        }

        // 后台恢复线程：每 5 秒扫一次离线机器，探活成功就拉回在线列表。
        // 之前全离线后只能 kill -QUIT oj_server 才能恢复，判题会一直报"暂时不可用"。
        void StartRecoveryLoop()
        {
            if (recovery_running_)
                return;
            recovery_running_ = true;
            recovery_ = std::thread([this]() {
                std::this_thread::sleep_for(std::chrono::seconds(5)); // 启动时先让判题机就位
                while (recovery_running_)
                {
                    // 在线机器也一起探：一台机器悄悄死了、又恰好没被调度选中，
                    // 以前的"只探离线"永远发现不了它（N1 遗留的"死机仍显示 online"）。
                    int changed = loadblance_.ProbeAll();
                    if (changed > 0)
                        LOG(INFO) << "健康检查：判题机在线状态变化 " << changed << " 台\n";
                    // 拆成 100ms 小睡，SIGTERM 时不用等满 5 秒。
                    for (int i = 0; i < 50 && recovery_running_; ++i)
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
            });
        }
        // 管理端改完题库后调用：把题目缓存整张换新（P4 新增题目、后续编辑/下线都要用）
        bool ReloadQuestions()
        {
            return model_.Reload();
        }
        // N5：题库页服务端筛选 + 分页。参数都来自查询串，非法值一律当"不过滤"，
        // 不要让用户随手改 URL 就 500。
        bool AllQuestions(const std::string &keyword, const std::string &star,
                          const std::string &tag, int page, uint64_t user_id, std::string *html)
        {
            std::vector<Question> rows;
            std::vector<std::string> tags;
            int total = 0;
            if (!model_.ListPageQuestions(keyword, star, tag, page, kAllPageSize, &rows, &total))
                return false;
            if (!model_.DistinctTags(&tags))
                tags.clear(); // 标签下拉取不到不影响列表本身

            // M4-4b：登录用户按题号批量取三态，匿名保持空 map（页面显示"—"）
            std::map<std::string, int> statuses;
            if (user_id != 0)
            {
                std::vector<std::string> numbers;
                for (size_t i = 0; i < rows.size(); i++)
                    numbers.push_back(rows[i].number);
                if (!status_model_.BatchStatus(user_id, numbers, &statuses))
                    return false;
            }

            const int max_page = total == 0 ? 1 : (total + kAllPageSize - 1) / kAllPageSize;
            int cur = page;
            if (cur < 1)
                cur = 1;
            if (cur > max_page)
                cur = max_page;
            view_.AllExpandHtml(rows, keyword, star, tag, cur, max_page, total, tags,
                                user_id != 0, statuses, html);
            return true;
        }
        // M4-4b：给首页推荐/每日一题等 JSON 接口批量取三态（匿名返回空 map）。
        bool QuestionStatuses(uint64_t user_id, const std::vector<std::string> &numbers,
                              std::map<std::string, int> *out)
        {
            out->clear();
            if (user_id == 0)
                return true;
            return status_model_.BatchStatus(user_id, numbers, out);
        }
        // 首页"热门标签"：题库内存快照里每道题的 tags 是逗号分隔串，
        // 这里聚合计数（不查库）。按出现次数降序，次数相同按标签名升序，取前 limit 个。
        bool HotTags(int limit, std::vector<std::pair<std::string, int>> *out)
        {
            out->clear();
            std::vector<Question> all;
            if (!model_.GeyAllQuestions(&all))
                return false;
            std::map<std::string, int> counts;
            for (size_t i = 0; i < all.size(); i++)
            {
                const std::string &tags = all[i].tags;
                size_t begin = 0;
                while (begin <= tags.size())
                {
                    size_t end = tags.find(',', begin);
                    std::string name = tags.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
                    // 去掉首尾空白，空标签直接丢弃（历史数据里出现过 ",,数组" 这种脏值）
                    size_t l = name.find_first_not_of(" \t");
                    size_t r = name.find_last_not_of(" \t");
                    if (l != std::string::npos)
                        counts[name.substr(l, r - l + 1)]++;
                    if (end == std::string::npos)
                        break;
                    begin = end + 1;
                }
            }
            for (std::map<std::string, int>::const_iterator it = counts.begin(); it != counts.end(); ++it)
                out->push_back(*it);
            std::sort(out->begin(), out->end(), [](const std::pair<std::string, int> &a,
                                                   const std::pair<std::string, int> &b) {
                if (a.second != b.second)
                    return a.second > b.second;
                return a.first < b.first;
            });
            if (limit > 0 && static_cast<int>(out->size()) > limit)
                out->resize(limit);
            return true;
        }
        // 首页"练习推荐"：随机挑几道题，尽量覆盖不同难度。
        // 每次请求都重新洗牌，所以首页会"换一批"；难度均衡是为了别一上来全是困难题。
        bool Recommend(int count, std::vector<Question> *out)
        {
            std::vector<Question> all;
            if (!model_.GeyAllQuestions(&all) || all.empty())
                return false;
            sort(all.begin(), all.end(), [](const Question &a, const Question &b)
                 { return std::atoi(a.number.c_str()) < std::atoi(b.number.c_str()); });

            static std::mt19937 rng(static_cast<unsigned>(
                std::chrono::steady_clock::now().time_since_epoch().count()));
            std::shuffle(all.begin(), all.end(), rng);

            // 先按难度轮转取：简单 -> 中等 -> 困难 -> 简单 ...，凑不满再按打乱后的顺序补齐
            const char *levels[] = {"简单", "中等", "困难"};
            for (int li = 0; li < 3 && static_cast<int>(out->size()) < count; li++)
            {
                for (size_t i = 0; i < all.size(); i++)
                {
                    if (all[i].star != levels[li])
                        continue;
                    bool dup = false;
                    for (size_t j = 0; j < out->size(); j++)
                        if (out->at(j).number == all[i].number)
                            dup = true;
                    if (!dup)
                    {
                        out->push_back(all[i]);
                        break;
                    }
                }
            }
            for (size_t i = 0; i < all.size() && static_cast<int>(out->size()) < count; i++)
            {
                bool dup = false;
                for (size_t j = 0; j < out->size(); j++)
                    if (out->at(j).number == all[i].number)
                        dup = true;
                if (!dup)
                    out->push_back(all[i]);
            }
            std::shuffle(out->begin(), out->end(), rng); // 难度顺序也打散，别固定成"简单中等困难"
            return !out->empty();
        }
        // 提交记录列表页（公开榜单语义：不要求登录，未登录也能看）
        // 服务端分页 + 结论/关键词过滤：数据量涨起来以后不能再靠前端筛一屏
        bool AllSubmissions(int page, const std::string &verdict, const std::string &keyword, std::string *html)
        {
            static const int kPageSize = 20;
            std::vector<ns_submission_model::SubmissionRow> rows;
            int total = 0;
            if (!submission_model_.ListPage(page, kPageSize, verdict, keyword, &rows, &total))
                return false;
            const int max_page = (total + kPageSize - 1) / kPageSize;
            const int cur_page = (max_page > 0 && page > max_page) ? max_page : (page < 1 ? 1 : page);
            return view_.SubmissionsExpandHtml(rows, verdict, keyword, cur_page, max_page, total, html);
        }
        // 单次提交详情页（公开，不要求登录）。M3-1：is_admin 决定是否渲染"重判"按钮，
        // 权限校验在路由层做，这里只负责展示。
        bool OneSubmission(const std::string &id_str, bool is_admin, std::string *html)
        {
            uint64_t id = std::strtoull(id_str.c_str(), nullptr, 10);
            ns_submission_model::Submission s;
            if (!submission_model_.GetById(id, &s))
                return false; // 没有这条记录
            return view_.SubmissionExpandHtml(s, is_admin, html);
        }

        // M3-1：重判。同步判题模式下没有后台 worker 消费 pending，直接拒绝并说明原因，
        // 避免把提交置成 pending 后永远没人判。
        // 返回重置条数；0 表示状态不允许/没有目标（why 说明）；-1 表示内部错误。
        int RejudgeSubmission(uint64_t id, std::string *detail, std::string *why)
        {
            if (!async_)
            {
                *why = "当前是同步判题模式（OJ_ASYNC_JUDGE=0），重判需要异步队列；请在异步模式下操作";
                return 0;
            }
            if (RejudgeQueueBusy())
            {
                *why = RejudgeQueueBusyReason();
                return 0;
            }
            std::string old_verdict;
            int n = submission_model_.RejudgeOne(id, &old_verdict, why);
            if (n == 1)
            {
                std::ostringstream d;
                d << "原结论 " << (old_verdict.empty() ? "—" : old_verdict);
                if (detail)
                    *detail = d.str();
            }
            return n;
        }

        // M3-1：按题批量重判（只处理已判完的记录，单次上限 500 条）。
        int RejudgeProblem(const std::string &question_number, std::string *detail, std::string *why)
        {
            if (!async_)
            {
                *why = "当前是同步判题模式（OJ_ASYNC_JUDGE=0），重判需要异步队列；请在异步模式下操作";
                return 0;
            }
            if (RejudgeQueueBusy())
            {
                *why = RejudgeQueueBusyReason();
                return 0;
            }
            return submission_model_.RejudgeByProblem(question_number, detail, why);
        }

        // 队列积压保护：pending + judging 超过上限时拒绝批量重判，避免把判题机压垮。
        bool RejudgeQueueBusy()
        {
            return submission_model_.CountByState("pending") + submission_model_.CountByState("judging") >
                   kRejudgeQueueLimit;
        }
        std::string RejudgeQueueBusyReason()
        {
            std::ostringstream oss;
            oss << "判题队列积压（pending+judging="
                << (submission_model_.CountByState("pending") + submission_model_.CountByState("judging"))
                << "）超过上限 " << kRejudgeQueueLimit << "，请等队列消化后再重判";
            return oss.str();
        }
        bool OneQuestion(std::string &number, uint64_t user_id, std::string *html)
        {
            bool ret = true;
            Question q;
            if (model_.GetOneQuestion(number, &q))
            {
                int status = ns_problem_status_model::kStatusNone;
                if (user_id != 0 && !status_model_.OneStatus(user_id, number, &status))
                    return false;
                view_.OneExpandHtml(q, user_id != 0, status, html);
            }
            else
            {
                ret = false;
            }
            return ret;
        }
        /*
        status 约定（compile_server 与 oj_server 共用）：
          0    程序正常结束
         -1    请求侧错误（提交代码为空 / 题目不存在 / 请求格式不对）
         -2    内部错误（判题机不可用 / 返回体无法解析）
         -3    编译错误
         >0    进程被信号终止，数值即信号编号（如 24 = SIGXCPU）
        */
        /*
        判题结论（verdict）取值：
          AC  通过        WA  答案错误（有测试用例没过）
          CE  编译错误    TLE 运行超时
          MLE 内存超限    RE  运行错误（崩溃 / 除零 / 段错误）
          SE  系统内部错误（题目不存在 / 判题机不可用）

        status 与 verdict 的对应（compile_server 用 shell 约定上报状态）：
          0        -> AC    程序自己 return 0
          1        -> WA    tail.cpp 的约定：有测试用例没过就 return 1
          2~127    -> RE    程序自己返回了其它非 0 退出码
          128+n    -> TLE/MLE/RE  被信号 n 杀死（152=SIGXCPU，134=SIGABRT）
        */
        // 把 status 翻译成统一的判题结论，后续提交记录、前端都只认这个字段
        static std::string ToVerdict(int status)
        {
            if (status == 0)
                return "AC";
            if (status == -3 || status == -4)
                return "CE"; // -4 是"代码过长"，本质上也是一份不会被编译的提交
            if (status < 0)
                return "SE";
            if (status == 1)
                return "WA"; // tail.cpp 约定：有测试用例未通过就以 1 退出
            if (status == 128 + SIGXCPU)
                return "TLE";
            if (status == 128 + SIGABRT)
                return "MLE"; // RLIMIT_AS 触顶后 new 抛 bad_alloc，进程以 abort 结束
            return "RE";
        }
        // 构造一条判题结果，字段与 compile_server 的正常返回保持一致（前端只需要认得这 5 个字段）
        static std::string MakeResult(int status, const std::string &verdict, const std::string &reason,
                                      const std::string &stdout_s, const std::string &stderr_s,
                                      int time_ms = 0, int memory_kb = 0,
                                      int compile_time_ms = 0, int wall_time_ms = 0)
        {
            Json::Value value;
            value["status"] = status;
            value["reason"] = reason;
            value["stdout"] = stdout_s;
            value["stderr"] = stderr_s;
            value["verdict"] = verdict;
            // S9：只有真的跑过才有值；编译错误、判题机不可用这类一律是 0
            value["time"] = time_ms;
            value["memory"] = memory_kb;
            value["compile_time_ms"] = compile_time_ms;
            value["wall_time_ms"] = wall_time_ms;
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            return Json::writeString(builder, value);
        }
        // 构造一条"判题失败"的结果
        static std::string MakeJudgeError(int status, const std::string &reason)
        {
            return MakeResult(status, ToVerdict(status), reason, "", "");
        }
        // compile_server 的返回体里没有 verdict，这里补上（只加字段，不动已有字段）
        static std::string AddVerdict(const std::string &raw)
        {
            Json::Value value;
            Json::Reader reader;
            if (!reader.parse(raw, value))
            {
                LOG(ERROR) << "判题机返回体无法解析\n";
                return MakeJudgeError(-2, "判题机返回了无法解析的结果");
            }
            value["verdict"] = ToVerdict(value.get("status", -2).asInt());
            if (!value.isMember("time"))
                value["time"] = 0;
            if (!value.isMember("memory"))
                value["memory"] = 0;
            if (!value.isMember("compile_time_ms"))
                value["compile_time_ms"] = 0;
            if (!value.isMember("wall_time_ms"))
                value["wall_time_ms"] = 0;
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            return Json::writeString(builder, value);
        }
        // existing_id >= 0 时表示"这条记录已经在库里了"（S11b 的 worker 认领来的），
        // 判完只 UPDATE 不 INSERT；默认 -1 保持原来的同步语义。
        // 同步/异步两条路共用的请求校验（S12 去重）：
        //   题目存在 -> 有 code 字段 -> 代码不超过 64KB
        // 返回值：0 通过；-1 / -4 失败，错误 JSON 已经写进 err_json。
        // q/code 在通过时带出题目和用户代码，失败时也可能部分有效（-4 时 q 和 code 是好的），
        // 调用方要用它们记录"代码过长"那条 CE。
        int ValidateJudgeRequest(const std::string &number, const std::string &in_json,
                                 Question *q, std::string *code, std::string *input,
                                 std::string *language, std::string *err_json)
        {
            if (!model_.GetOneQuestion(number, q))
            {
                *err_json = MakeJudgeError(-1, "题目 " + number + " 不存在");
                return -1;
            }
            Json::Reader reader;
            Json::Value in_value;
            if (!reader.parse(in_json, in_value) || !in_value.isMember("code"))
            {
                *err_json = MakeJudgeError(-1, "请求格式错误：缺少 code 字段");
                return -1;
            }
            *code = in_value["code"].asString();
            *input = in_value["input"].asString();
            *language = "cpp";
            if (in_value.isMember("language") && in_value["language"].isString())
                *language = in_value["language"].asString();
            if (*language != "cpp" && *language != "python3")
            {
                *err_json = MakeJudgeError(-1, "不支持的语言：" + *language);
                return -1;
            }
            // 支持性由题目模板决定：ACM 恒支持 Python；函数式要求 header.py 与 tail.py 成对存在。
            if (*language == "python3" && !q->supports_python)
            {
                *err_json = MakeResult(-4, "CE", "本题暂不支持 Python 提交", "", "");
                return -4;
            }
            if (code->size() > kMaxCodeBytes)
            {
                *err_json = MakeResult(-4, "CE", "提交的代码过长（上限 64KB）", "", "");
                return -4;
            }
            return 0;
        }

        void Judge(uint64_t user_id, const std::string &number, const std::string in_json, std::string *out_json,
                   long long existing_id = -1, int judge_attempt = -1)
        {
            // worker 已经带上 sid 上下文；同步请求没有上下文，生成 req=... 串起本次判题日志。
            std::string trace_value = ns_log::CurrentTrace();
            if (trace_value.empty())
                trace_value = MakeJudgeRequestTrace();
            ns_log::ScopedContext trace_scope(trace_value);

            // 0~1. 题目存在 / 请求合法 / 代码不超限（与异步路径共用同一份校验）
            Question q;
            std::string code, input, language, err;
            int rc = ValidateJudgeRequest(number, in_json, &q, &code, &input, &language, &err);
            if (rc != 0)
            {
                *out_json = err;
                if (rc == -4) // 代码过长也要留一条记录，用户在提交记录里能看到为什么被拒
                    RecordSubmission(user_id, number, code, q, *out_json, existing_id, judge_attempt, language);
                LOG(WARNING) << "判题失败：" << err << "\n";
                return;
            }

            // 2. ACM 模式：输入由题目自带的用例提供，输出要跟标准答案比，跟函数式完全分开走
            if (q.mode == "acm")
            {
                JudgeAcm(user_id, number, q, code, out_json, existing_id, judge_attempt, language);
                return;
            }

            // 3. 函数式：尾部拼上对应语言的测试（C++ 用 tail.cpp，Python 用 tail.py），交给后端跑一次
            const std::string &tail = (language == "python3") ? q.tail_py : q.tail;
            Json::Value compile_value;
            compile_value["code"] = code + "\n" + tail;
            compile_value["language"] = language;
            compile_value["input"] = input;
            compile_value["cpu_limit"] = q.cpu_limit;
            compile_value["mem_limit"] = q.mem_limit;

            Json::FastWriter writer;
            std::string body;
            const uint64_t submission_id = existing_id >= 0 ? static_cast<uint64_t>(existing_id) : 0;
            const int attempt = judge_attempt >= 0 ? judge_attempt : 0;
            if (RequestBackend(writer.write(compile_value), &body, "/compile_and_run", submission_id, attempt))
            {
                *out_json = AddVerdict(body);
                RecordSubmission(user_id, number, code, q, *out_json, existing_id, judge_attempt, language);
                LOG(INFO) << "请求编译和运行服务成功...\n";
            }
            else
            {
                *out_json = MakeJudgeError(-2, "判题服务暂时不可用，请稍后重试");
                LOG(ERROR) << "判题失败：重试 " << kMaxRetry << " 次后仍无可用结果\n";
            }
        }

        // ---------------- S11b 异步判题 ----------------
        // 开关：app/main.cc 里读 OJ_ASYNC_JUDGE 决定要不要打开。
        // 关掉时完全走原来的同步路径，行为一字不变。
        bool AsyncJudgeEnabled() const { return async_; }
        void EnableAsyncJudge() { async_ = true; }

        // 入队：只插一条 state='pending' 就返回，真正的判题交给后台 worker。
        // 注意这里也要挡题目不存在/缺 code/代码过长——不然用户要等到 worker 才能看到错误。
        // 返回 0 表示入队/已直接返回；返回 1 表示队列满，路由层应回 429。
        int JudgeAsync(uint64_t user_id, const std::string &number,
                       const std::string in_json, std::string *out_json)
        {
            std::string trace_value = ns_log::CurrentTrace();
            if (trace_value.empty())
                trace_value = MakeJudgeRequestTrace();
            ns_log::ScopedContext trace_scope(trace_value);

            Question q;
            std::string code, input, language, err;
            int rc = ValidateJudgeRequest(number, in_json, &q, &code, &input, &language, &err);
            if (rc != 0)
            {
                *out_json = err;
                if (rc == -4) // 代码过长不排队，直接记一条 CE 返回
                    RecordSubmission(user_id, number, code, q, *out_json, -1, -1, language);
                LOG(WARNING) << "提交入队失败：" << err << "\n";
                return 0;
            }

            // 队列保护：每用户最多 5 条未认领，全局最多 200 条（pending+judging）。
            // 在 Insert 之前挡，避免先写库再拒绝留下垃圾记录。
            const int user_pending = submission_model_.CountPendingByUser(user_id);
            if (user_pending >= kUserPendingLimit)
            {
                *out_json = MakeJudgeError(-2, "你的待判提交过多（上限 5 条），请等前面的判完再提交");
                return 1;
            }
            const int pending_all = submission_model_.CountByState("pending");
            const int judging_all = submission_model_.CountByState("judging");
            if (pending_all >= 0 && judging_all >= 0 &&
                pending_all + judging_all >= kGlobalQueueLimit)
            {
                *out_json = MakeJudgeError(-2, "判题队列已满，请稍后重试");
                return 1;
            }

            ns_submission_model::Submission s;
            s.user_id = user_id;
            s.question_number = number;
            s.language = language;
            s.mode = q.mode;
            s.verdict = "";       // 还没判，先留空
            s.status = 0;
            s.cpu_limit = q.cpu_limit;
            s.mem_limit = q.mem_limit;
            s.code = code;
            s.state = "pending";
            long long id = submission_model_.Insert(s);
            if (id <= 0)
            {
                *out_json = MakeJudgeError(-2, "提交入队失败，请稍后重试");
                return 0;
            }
            Json::Value v;
            v["status"] = 0;
            v["verdict"] = "PENDING";
            v["state"] = "pending";
            v["submission_id"] = Json::UInt64(static_cast<Json::UInt64>(id));
            v["reason"] = "已进入判题队列";
            v["stdout"] = "";
            v["stderr"] = "";
            v["time"] = 0;
            v["memory"] = 0;
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            *out_json = Json::writeString(builder, v);
            LOG(INFO) << "提交已入队，id=" << id << "\n";
            return 0;
        }

        // S11c：给前端轮询用的轻量接口。只回"判到哪了"，不带代码和输出。
        // state=done 时顺手把 stdout/stderr 一起带回去，前端拿到就能直接渲染结果，
        // 不用再请求一次详情页。
        bool SubmissionStatus(const std::string &id_str, std::string *json, bool *found)
        {
            *found = false;
            char *end = nullptr;
            unsigned long long id = std::strtoull(id_str.c_str(), &end, 10);
            if (end == id_str.c_str() || id == 0)
            {
                *json = "{\"error\":\"bad id\"}";
                return false;
            }
            std::string verdict, state;
            int status = 0;
            if (!submission_model_.GetState(static_cast<uint64_t>(id), &verdict, &status, &state))
            {
                *json = "{\"error\":\"not found\"}";
                return false;
            }
            *found = true;
            Json::Value v;
            v["submission_id"] = Json::UInt64(id);
            v["state"] = state;
            v["verdict"] = verdict;
            v["status"] = status;
            v["stdout"] = "";
            v["stderr"] = "";
            v["time"] = 0;
            v["memory"] = 0;
            if (state == "done")
            {
                // 判完了才去取大字段：pending 阶段每秒钟拉一次 MEDIUMTEXT 太浪费
                ns_submission_model::Submission s;
                if (submission_model_.GetById(static_cast<uint64_t>(id), &s))
                {
                    v["stdout"] = s.stdout_text;
                    v["stderr"] = s.stderr_text;
                    v["time"] = s.time_ms;
                    v["memory"] = s.memory_kb;
                }
                v["reason"] = VerdictReason(verdict);
            }
            else
            {
                v["reason"] = "判题中，请稍候…";
            }
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            *json = Json::writeString(builder, v);
            return true;
        }

        // 结果 JSON 里不存 reason（历史设计），轮询接口用它把结论翻译回一句话
        static std::string VerdictReason(const std::string &verdict)
        {
            if (verdict == "AC") return "答案正确";
            if (verdict == "WA") return "答案错误：部分测试用例未通过";
            if (verdict == "CE") return "编译错误";
            if (verdict == "TLE") return "超出时间限制";
            if (verdict == "MLE") return "超出内存限制";
            if (verdict == "RE") return "运行错误";
            return "判题服务内部错误";
        }

        // 后台线程入口（不返回，直到进程退出）
        void StartWorker()
        {
            if (worker_running_)
                return;
            worker_running_ = true;
            // 不再等 worker 连续空闲 4 分钟才扫：启动时无条件把上次遗留的 judging 放回 pending。
            const int n = submission_model_.ResetStale(120);
            if (n > 0)
                LOG(WARNING) << "启动时把 " << n << " 条卡住的 judging 记录放回 pending\n";
            worker_ = std::thread(&Control::WorkerLoop, this);
        }

        // 优雅停机：停止探活/认领，join worker（正在判的那条会判完再退出），
        // 最后把仍处于 judging 的记录放回 pending。调用方应在 HTTP listen 返回后调用。
        void Stop()
        {
            recovery_running_ = false;
            if (recovery_.joinable())
                recovery_.join();

            worker_running_ = false;
            if (worker_.joinable())
                worker_.join();

            const int n = submission_model_.ResetAllJudging();
            if (n > 0)
                LOG(WARNING) << "停机时把 " << n << " 条 judging 记录放回 pending\n";
        }

    private:
        // worker 主循环：认领 -> 判 -> 回填。没活干就睡 500ms。
        // 顺便每 4 分钟左右清一次卡在 judging 太久的记录（worker 崩过/机器重启过）。
        void WorkerLoop()
        {
            auto last_reset = std::chrono::steady_clock::now();
            while (worker_running_)
            {
                // 时间驱动：每 60 秒扫一次，不管队列忙不忙；不再依赖"连续空闲 480 个 tick"。
                const auto now = std::chrono::steady_clock::now();
                if (now - last_reset >= std::chrono::seconds(60))
                {
                    last_reset = now;
                    int n = submission_model_.ResetStale(120);
                    if (n > 0)
                        LOG(WARNING) << "worker：把 " << n << " 条卡住的 judging 记录放回 pending\n";
                }
                ns_submission_model::Submission s;
                if (!submission_model_.ClaimPending(&s))
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                    continue;
                }
                ns_log::ScopedContext trace_scope(
                    "sid=" + std::to_string(s.id) + ";attempt=" + std::to_string(s.judge_attempt));
                LOG(INFO) << "worker 认领提交 #" << s.id << "，题目 " << s.question_number << "\n";

                // worker 只存了代码，没存 input：函数式题目的用例在 tail.cpp 里，用不到输入；
                // ACM 题目的输入来自 cases/*.in，JudgeAcm 自己会读。所以这里传空 input。
                Json::Value in;
                in["code"] = s.code;
                in["language"] = s.language;
                Json::FastWriter writer;
                std::string out_json;
                Judge(s.user_id, s.question_number, writer.write(in), &out_json,
                      static_cast<long long>(s.id), s.judge_attempt);

                // 兜底：Judge 在"题目被删了""判题机全挂了"这类分支上不落库，
                // 记录会一直卡在 judging。这里发现还卡着就补一条 SE，别让用户永远等。
                ns_submission_model::Submission chk;
                if (submission_model_.GetById(s.id, &chk) && chk.state == "judging")
                {
                    std::string reason = "判题服务内部错误：结果未回填";
                    Json::Value v;
                    Json::Reader r;
                    if (r.parse(out_json, v) && v.isMember("reason"))
                        reason = v["reason"].asString();

                    // 忙/暂时不可用不是最终结论：最多重排 3 次，避免把"换台机器就好"写成 SE。
                    const bool retryable = reason.find("繁忙") != std::string::npos ||
                                           reason.find("暂时不可用") != std::string::npos;
                    if (retryable && s.judge_attempt < 3)
                    {
                        std::string why;
                        if (submission_model_.Requeue(s.id, s.judge_attempt, &why))
                        {
                            LOG(WARNING) << "worker：提交 #" << s.id << " 判题机繁忙，放回队列重试"
                                         << "（attempt=" << s.judge_attempt << "）\n";
                            std::this_thread::sleep_for(std::chrono::seconds(1));
                            continue;
                        }
                        LOG(WARNING) << "worker：提交 #" << s.id << " 重排失败：" << why << "\n";
                    }
                    submission_model_.Finish(s.id, "SE", -2, reason, "", "", 0, 0, false, s.judge_attempt);
                    LOG(ERROR) << "worker：提交 #" << s.id << " 没能回填，补记为 SE：" << reason << "\n";
                }
            }
        }

        static const int kMaxRetry = 3;
        static const int kAllPageSize = 20;
        // 与 compile_server 的 kMaxCodeBytes 保持一致
        static const size_t kMaxCodeBytes = 64 * 1024;

        // 向后端要一次判题结果。成功返回 true，body 是后端原始 JSON（还没有 verdict 字段）。
        // 机器连不上就立刻摘除；返回非 200 只记日志、换一台再试，最多 kMaxRetry 次。
        bool RequestBackend(const std::string &compile_json, std::string *body,
                            const std::string &path = "/compile_and_run",
                            uint64_t submission_id = 0, int judge_attempt = 0)
        {
            auto record_failure = [&](const std::string &machine, const std::string &code,
                                      const std::string &detail) {
                judge_event_model_.Insert(submission_id, judge_attempt, "backend_fail", machine, code, detail);
            };
            for (int retry = 1; retry <= kMaxRetry; retry++)
            {
                int id = 0;
                Machine *m = nullptr;
                if (!loadblance_.SmartChoice(&id, &m))
                {
                    // 可能是"刚临时抖动、探测线程还没跑到"：立刻手动探一轮再重试。
                    if (loadblance_.RecoverOffline() > 0)
                    {
                        LOG(INFO) << "提交时发现离线判题机已恢复，重试\n";
                        continue;
                    }
                    LOG(ERROR) << "没有在线的判题机\n";
                    record_failure("", "no_online", "没有在线的判题机");
                    return false;
                }
                LOG(INFO) << "选择主机成功，主机Id：" << id << "，详情：" << m->ip << ":" << m->port
                          << "（第 " << retry << " 次尝试）\n";

                httplib::Client cli(m->ip, m->port);
                cli.set_connection_timeout(2, 0); // 连不上就别傻等
                cli.set_read_timeout(60, 0);      // 判题含编译和批量用例，给 60s

                m->IncLoad();
                LOG(INFO) << "判题请求 -> " << m->ip << ":" << m->port << "（当前负载 " << m->Load() << "）\n";
                // S10d：和判题机约定同一个 token，没配置就不带头（单机开发）
                httplib::Headers headers;
                if (!ns_judge_token::Get().empty())
                    headers.emplace(ns_judge_token::HeaderName(), ns_judge_token::Get());
                // trace 只用于日志串联；请求头是普通字段，不参与鉴权。
                if (!ns_log::CurrentTrace().empty())
                    headers.emplace(ns_log::TraceHeaderName(), ns_log::CurrentTrace());
                auto res = cli.Post(path.c_str(), headers, compile_json, "application/json;charset=utf-8");
                if (res)
                {
                    if (res->status == 200)
                    {
                        // 判题机并发满了会返回 200 + status=-2；这不是这条提交的最终结果。
                        // 换一台/退避重试，不能把"繁忙"写成 SE 让用户以为代码/判题机坏了。
                        Json::Value busy;
                        Json::Reader reader;
                        if (reader.parse(res->body, busy) && busy["status"].asInt() == -2 &&
                            busy["reason"].asString().find("繁忙") != std::string::npos)
                        {
                            m->DecLoad();
                            record_failure(m->ip + ":" + std::to_string(m->port), "busy",
                                           busy["reason"].asString());
                            LOG(WARNING) << "主机 " << m->ip << ":" << m->port << " 繁忙，换机/退避重试\n";
                            std::this_thread::sleep_for(std::chrono::milliseconds(100 * retry));
                            continue;
                        }
                        *body = res->body;
                        m->DecLoad();
                        return true;
                    }
                    if (res->status == 401 || res->status == 403)
                    {
                        m->DecLoad();
                        record_failure(m->ip + ":" + std::to_string(m->port), "auth",
                                       "判题机鉴权失败（HTTP " + std::to_string(res->status) + "）");
                        loadblance_.MarkAuthFailed(id);
                        continue;
                    }
                    LOG(ERROR) << "主机 " << m->ip << ":" << m->port << " 返回 HTTP " << res->status << "\n";
                    record_failure(m->ip + ":" + std::to_string(m->port), "http",
                                   "HTTP " + std::to_string(res->status));
                    m->DecLoad();
                }
                else
                {
                    LOG(ERROR) << "请求主机：" << m->ip << ":" << m->port
                               << " 失败，底层错误码(Error Code): " << static_cast<int>(res.error()) << "\n";
                    record_failure(m->ip + ":" + std::to_string(m->port), "connect",
                                   "请求判题机失败，错误码 " + std::to_string(static_cast<int>(res.error())));
                    m->DecLoad();
                    loadblance_.OfflineMachine(id); // 连接不上 -> 立即摘除，交给 Recovery 恢复
                    loadblance_.ShowMachines();
                }
            }
            return false;
        }

        // 把输出"抹平"：去掉每行行尾空白、去掉末尾空行。
        // 否则"多一个空格""少一个换行"这种差异会被判成 WA，跟主流 OJ 的行为不一致。
        static std::string NormalizeOutput(const std::string &s)
        {
            std::vector<std::string> lines;
            std::string line;
            std::istringstream in(s);
            while (std::getline(in, line))
            {
                while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r'))
                    line.pop_back();
                lines.push_back(line);
            }
            while (!lines.empty() && lines.back().empty())
                lines.pop_back();
            std::string out;
            for (size_t i = 0; i < lines.size(); i++)
            {
                if (i != 0)
                    out += "\n";
                out += lines[i];
            }
            return out;
        }

        // 找出题目目录下所有 N.in，按 N 的数字大小排序（1.in、2.in、10.in 才是对的顺序）
        static bool LoadCases(const std::string &number, std::vector<std::string> *stems)
        {
            std::string dir = questions_path + number + "/cases";
            DIR *dp = opendir(dir.c_str());
            if (dp == nullptr)
            {
                LOG(ERROR) << "打开用例目录失败：" << dir << "\n";
                return false;
            }
            struct dirent *ent = nullptr;
            while ((ent = readdir(dp)) != nullptr)
            {
                std::string name = ent->d_name;
                if (name.size() > 3 && name.compare(name.size() - 3, 3, ".in") == 0)
                    stems->push_back(name.substr(0, name.size() - 3));
            }
            closedir(dp);
            std::sort(stems->begin(), stems->end(), [](const std::string &a, const std::string &b) {
                return atoi(a.c_str()) < atoi(b.c_str());
            });
            return !stems->empty();
        }

        // ACM 模式：整份代码编译一次，然后把所有用例的输入一起发给后端跑。
        // 后端返回每组一条结果，这里逐组比答案；任意一组不过立刻返回。
        void JudgeAcm(uint64_t user_id, const std::string &number, const Question &q,
                      const std::string &code, std::string *out_json, long long existing_id = -1,
                      int judge_attempt = -1, const std::string &language = "cpp")
        {
            std::vector<std::string> stems;
            if (!LoadCases(number, &stems))
            {
                *out_json = MakeJudgeError(-2, "题目数据缺失：没有找到测试用例");
                return;
            }
            const std::string base = questions_path + number + "/cases/";
            const std::string total = std::to_string(stems.size());

            // 1. 把所有用例读出来，一次性带上：编译只做一次，省掉 N-1 次 g++
            Json::Value inputs(Json::arrayValue);
            std::vector<std::string> expects;
            for (size_t i = 0; i < stems.size(); i++)
            {
                std::string input, expected;
                if (!FileUtil::ReadFile(base + stems[i] + ".in", &input, true) ||
                    !FileUtil::ReadFile(base + stems[i] + ".out", &expected, true))
                {
                    *out_json = MakeJudgeError(-2, "题目数据缺失：第 " + std::to_string(i + 1) + " 组用例不完整");
                    return;
                }
                inputs.append(input);
                expects.push_back(expected);
            }

            Json::Value compile_value;
            compile_value["code"] = code;
            compile_value["language"] = language;
            compile_value["inputs"] = inputs;
            compile_value["cpu_limit"] = q.cpu_limit;
            compile_value["mem_limit"] = q.mem_limit;

            Json::FastWriter writer;
            std::string body;
            const uint64_t submission_id = existing_id >= 0 ? static_cast<uint64_t>(existing_id) : 0;
            const int attempt = judge_attempt >= 0 ? judge_attempt : 0;
            if (!RequestBackend(writer.write(compile_value), &body, "/compile_and_run_batch",
                                submission_id, attempt))
            {
                *out_json = MakeJudgeError(-2, "判题服务暂时不可用，请稍后重试");
                return;
            }

            Json::Value value;
            Json::Reader reader;
            if (!reader.parse(body, value))
            {
                *out_json = MakeJudgeError(-2, "判题机返回了无法解析的结果");
                return;
            }

            // 2. 顶层的 status 是"编译"的结果：编译挂了，N 组用例都是同一份错误
            const int build_status = value.get("status", -2).asInt();
            const int compile_time_ms = value.get("compile_time_ms", 0).asInt();
            if (build_status == -3)
            {
                *out_json = MakeResult(-3, "CE", value.get("reason", "编译错误").asString(), "", "",
                                       0, 0, compile_time_ms);
                RecordSubmission(user_id, number, code, q, *out_json, existing_id, judge_attempt, language);
                return;
            }
            if (build_status != 0)
            {
                *out_json = MakeJudgeError(build_status < 0 ? build_status : -2,
                                           value.get("reason", "判题失败").asString());
                return;
            }

            const Json::Value &results = value["results"];
            if (!results.isArray() || results.size() != stems.size())
            {
                *out_json = MakeJudgeError(-2, "判题机返回的结果条数与用例数不一致");
                return;
            }

            // 3. 逐组看结果、比答案。
            // 耗时/内存取"所有用例里最大的那个"：既是这题的真实开销，也是离超限最近的一组
            int max_time = 0;
            int max_mem = 0;
            int max_wall = 0;
            for (Json::ArrayIndex i = 0; i < results.size(); i++)
            {
                const Json::Value &r = results[i];
                const int status = r.get("status", -2).asInt();
                const std::string got = r.get("stdout", "").asString();
                const std::string err = r.get("stderr", "").asString();
                const int case_time = r.get("time", 0).asInt();
                const int case_mem = r.get("memory", 0).asInt();
                const int case_wall = r.get("wall_time_ms", 0).asInt();
                if (case_time > max_time)
                    max_time = case_time;
                if (case_mem > max_mem)
                    max_mem = case_mem;
                if (case_wall > max_wall)
                    max_wall = case_wall;

                if (status < 0)
                {
                    *out_json = MakeJudgeError(status, r.get("reason", "判题失败").asString());
                    return;
                }
                // 1~127 是程序自己 return 的退出码。ACM 模式没有"退出码 1 = WA"的约定，一律算 RE
                if (status >= 1 && status < 128)
                {
                    *out_json = MakeResult(status, "RE",
                                           "第 " + std::to_string(i + 1) + " 组：程序异常退出（退出码 " +
                                               std::to_string(status) + "）",
                                           got, err, case_time, case_mem, compile_time_ms, case_wall);
                    RecordSubmission(user_id, number, code, q, *out_json, existing_id, judge_attempt, language);
                    return;
                }
                // 被信号杀死：128+n，TLE / MLE / RE 由 ToVerdict 判断
                if (status >= 128)
                {
                    *out_json = MakeResult(status, ToVerdict(status),
                                           "第 " + std::to_string(i + 1) + " 组：" +
                                               r.get("reason", "程序异常退出").asString(),
                                           got, err, case_time, case_mem, compile_time_ms, case_wall);
                    RecordSubmission(user_id, number, code, q, *out_json, existing_id, judge_attempt, language);
                    return;
                }

                // status == 0：正常跑完，比答案
                if (NormalizeOutput(got) != NormalizeOutput(expects[i]))
                {
                    const std::string diff = "第 " + std::to_string(i + 1) + " 组（共 " + total + " 组）\n" +
                                             "--- 你的输出 ---\n" + NormalizeOutput(got) + "\n" +
                                             "--- 期望输出 ---\n" + NormalizeOutput(expects[i]) + "\n";
                    *out_json = MakeResult(1, "WA",
                                           "答案错误：第 " + std::to_string(i + 1) + " 组测试用例未通过",
                                           diff, err, case_time, case_mem, compile_time_ms, case_wall);
                    RecordSubmission(user_id, number, code, q, *out_json, existing_id, judge_attempt, language);
                    return;
                }
            }

            *out_json = MakeResult(0, "AC", "答案正确：" + total + " 组测试用例全部通过", "", "",
                                   max_time, max_mem, compile_time_ms, max_wall);
            RecordSubmission(user_id, number, code, q, *out_json, existing_id, judge_attempt, language);
        }

        // 把一次判题结果写进 submission 表。失败只记日志，不影响本次返回给用户的结果。
        void RecordSubmission(uint64_t user_id, const std::string &number,
                              const std::string &code, const Question &q,
                              const std::string &result_json, long long existing_id = -1,
                              int judge_attempt = -1, const std::string &language = "cpp")
        {
            Json::Value value;
            Json::Reader reader;
            if (!reader.parse(result_json, value))
            {
                LOG(ERROR) << "提交记录落库失败：判题结果无法解析\n";
                return;
            }
            ns_submission_model::Submission s;
            s.user_id = user_id;
            s.question_number = number;
            s.language = language;
            s.mode = q.mode;
            s.verdict = value.get("verdict", "SE").asString();
            s.status = value.get("status", -2).asInt();
            s.cpu_limit = q.cpu_limit;
            s.mem_limit = q.mem_limit;
            s.code = code;
            s.stdout_text = value.get("stdout", "").asString();
            s.stderr_text = value.get("stderr", "").asString();
            s.time_ms = value.get("time", 0).asInt();
            s.memory_kb = value.get("memory", 0).asInt();
            s.compile_time_ms = value.get("compile_time_ms", 0).asInt();
            s.run_wall_ms = value.get("wall_time_ms", 0).asInt();
            s.reason = value.get("reason", "").asString();
            // 两种截断都算：判题机回传时截到 1MB（它自己打的 truncated），落库时我们再截到 16KB
            s.truncated = value.get("truncated", false).asBool() ||
                          s.stdout_text.size() > ns_submission_model::kMaxTextBytes ||
                          s.stderr_text.size() > ns_submission_model::kMaxTextBytes;
            if (existing_id >= 0) // S11b：认领来的记录，回填而不是新插
            {
                if (submission_model_.Finish(static_cast<uint64_t>(existing_id), s.verdict, s.status, s.reason,
                                             s.stdout_text, s.stderr_text, s.time_ms, s.memory_kb, s.truncated,
                                             judge_attempt, s.compile_time_ms, s.run_wall_ms, s.mode))
                    LOG(INFO) << "提交记录已回填，id=" << existing_id << "，verdict=" << s.verdict << "\n";
                return;
            }
            long long id = submission_model_.Insert(s);
            if (id > 0)
                LOG(INFO) << "提交记录已落库，id=" << id << "，verdict=" << s.verdict << "\n";
        }

        LoadBlance loadblance_;
        ns_submission_model::SubmissionModel submission_model_;
        ns_judge_event_model::JudgeEventModel judge_event_model_;
        ns_problem_status_model::ProblemStatusModel status_model_;
        bool async_ = false;
        std::atomic<bool> worker_running_{false};
        std::thread worker_;
        std::atomic<bool> recovery_running_{false};
        std::thread recovery_;
    };
}