#pragma once
// MySQL 长连接看护注册表（2026-12-09 故障修复）
//
// 背景：unattended-upgrades 升级 mysql-server 时会重启 mysqld，oj_server 进程内各
// model 持有的长连接随即失效（日志表现为 Lost connection to MySQL server during query），
// 而进程不会自己重建连接，只能人工重启 oj_server。
//
// 机制：每个 model 在构造成功后注册一个"连接是否还活着"的探测回调；main 启动看护
// 线程定期检查。发现连接断开后，等 MySQL 恢复可达，主动 exit(1)，由 systemd
// Restart=on-failure 拉起进程，重建所有长连接。
//
// 注意：不能只探测"能否新连上 MySQL"——mysqld 重启后新建连接是通的，失效的是进程里
// 已有的旧连接，必须先由本注册表判定旧连接断开。
//
// 生命周期：model 都是进程级长生命周期对象（main/control 的成员），看护线程仅在进程
// 启动阶段读取注册表，不存在销毁后回调悬空的问题。新增 model 请在 StartDbWatchdog()
// 之前构造完成。
#include <functional>
#include <mutex>
#include <vector>

namespace ns_db_guard
{
    class Registry
    {
    public:
        Registry() = delete;

        // 注册一条长连接探测回调。回调应在 model 自己的连接锁内执行 mysql_ping。
        static void Add(std::function<bool()> ping)
        {
            std::lock_guard<std::mutex> lock(Mutex());
            Checks().push_back(std::move(ping));
        }

        static size_t Count()
        {
            std::lock_guard<std::mutex> lock(Mutex());
            return Checks().size();
        }

        // 返回失效连接数；未注册任何连接返回 -1（视为配置异常，不触发自愈）。
        static int CheckAll()
        {
            std::vector<std::function<bool()>> snapshot;
            {
                std::lock_guard<std::mutex> lock(Mutex());
                snapshot = Checks();
            }
            if (snapshot.empty())
                return -1;
            int broken = 0;
            for (auto &check : snapshot)
            {
                if (!check())
                    ++broken;
            }
            return broken;
        }

    private:
        static std::mutex &Mutex()
        {
            static std::mutex m;
            return m;
        }
        static std::vector<std::function<bool()>> &Checks()
        {
            static std::vector<std::function<bool()>> v;
            return v;
        }
    };
} // namespace ns_db_guard
