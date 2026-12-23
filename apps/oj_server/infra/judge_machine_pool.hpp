#pragma once
#include <cassert>
#include <iostream>
#include <vector>
#include <fstream>
#include <algorithm>
#include <mutex>
#include <ctime>
#include <atomic>
#include <string>
#include <utility>
#include <jsoncpp/json/json.h>
#include "../../../libs/vendor/httplib.h"
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/Util.hpp"
#include "../../../libs/common/JudgeToken.hpp"

namespace ns_judge_pool
{
    using namespace ns_log;
    using namespace ns_util;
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
    class JudgeMachinePool
    {
    public:
        JudgeMachinePool()
        {
            LOG(DEBUG) << "加载机器...\n";
            assert(LoadConf(service_machine));
            LOG(INFO) << "加载" << service_machine << "成功" << "\n";
        }
        ~JudgeMachinePool() {}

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
}
