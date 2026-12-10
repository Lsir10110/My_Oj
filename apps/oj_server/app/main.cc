#include "../../../libs/vendor/httplib.h"
#include <iostream>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <signal.h>
#include <mysql/mysql.h>
#include <jsoncpp/json/json.h>
#include "db_conf.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "routes/route_common.hpp"
#include "routes/public_routes.hpp"
#include "routes/user_routes.hpp"
#include "routes/forum_routes.hpp"
#include "routes/admin_routes.hpp"
#include "routes/judge_routes.hpp"
#include "routes/draft_routes.hpp"
#include "oj_control.hpp"
#include "user_control.hpp"
#include "problem_set_control.hpp"
#include "draft_control.hpp"
#include "admin_control.hpp"
#include "forum_control.hpp"
#include "user_home_control.hpp"

using namespace httplib;
using namespace ns_control;
using namespace ns_user_control;

Control *ctrl_ptr = nullptr;

void Recovery(int signal)
{
    ctrl_ptr->Recovery();
}

// 用户系统全局对象（内部有互斥锁，多线程安全）
UserControl user_ctrl;

// ---------------------------------------------------------------------------
// MySQL 连接自愈（2026-12-09）
// 起因：unattended-upgrades 升级 mysql-server 会重启 mysqld；oj_server 各 model 的
// 长连接随即失效（Lost connection ... during query），进程不会自己重连，导致题库/
// 论坛/提交记录 500，直到人工重启。这里定期 mysql_ping 已注册的连接：发现断链后，
// 等数据库恢复可达，主动退出，由 systemd（Restart=on-failure）拉起并重建全部连接。
// ---------------------------------------------------------------------------

// 用一条全新连接探测 MySQL 服务是否已恢复。不能只依赖它判断故障：mysqld 重启后
// 新建连接是通的，失效的是进程里已有的旧连接（由 Registry 判定）。
static bool DbServerReachable()
{
    MYSQL *conn = mysql_init(nullptr);
    if (conn == nullptr)
        return false;
    unsigned int timeout_sec = 3;
    mysql_options(conn, MYSQL_OPT_CONNECT_TIMEOUT, &timeout_sec);
    const bool ok = mysql_real_connect(conn, ns_db::db_host.c_str(), ns_db::db_user.c_str(),
                                       ns_db::db_passwd.c_str(), ns_db::db_name.c_str(),
                                       ns_db::db_port, nullptr, 0) != nullptr;
    mysql_close(conn);
    return ok;
}

static void StartDbWatchdog()
{
    std::thread([]() {
        // 等 main 完成全部 model 构造；本函数在控制对象构造完后调用，这里再稳一拍。
        std::this_thread::sleep_for(std::chrono::seconds(5));
        const size_t tracked = ns_db_guard::Registry::Count();
        if (tracked == 0)
        {
            LOG(WARNING) << "MySQL 连接看护未找到可跟踪的连接，自愈未启用\n";
            return;
        }
        LOG(INFO) << "MySQL 连接看护已启动，跟踪 " << tracked << " 条长连接\n";
        bool broken = false;
        while (true)
        {
            const int bad = ns_db_guard::Registry::CheckAll();
            if (bad <= 0)
            {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                continue;
            }
            if (!broken)
            {
                broken = true;
                LOG(WARNING) << "检测到 " << bad
                             << " 条 MySQL 长连接失效（mysqld 重启或空闲超时），等待数据库恢复后重启进程\n";
            }
            if (DbServerReachable())
            {
                LOG(WARNING) << "MySQL 已恢复可达，退出进程重建连接（systemd 会自动拉起）\n";
                ::exit(1);
            }
            std::this_thread::sleep_for(std::chrono::seconds(3));
        }
    })
        .detach();
}

int main()
{
    signal(SIGQUIT, Recovery);
    Server svr;
    Control ctrl;
    ctrl_ptr = &ctrl;
    // 管理端：共用同一个 user_ctrl（注销黑名单/限流状态都在里面），不能自己 new 一个
    ns_admin_control::AdminControl admin_ctrl(
        &user_ctrl,
        [&ctrl]() { return ctrl.ReloadQuestions(); },
        [&ctrl]() { return ctrl.MetricsJson(); },
        // M3-1：重判入口，交给 Control 执行；scope = submission | problem
        [&ctrl](const std::string &scope, const std::string &key,
                std::string *detail, std::string *err) -> int
        {
            if (scope == "submission")
                return ctrl.RejudgeSubmission(std::strtoull(key.c_str(), nullptr, 10), detail, err);
            if (scope == "problem")
                return ctrl.RejudgeProblem(key, detail, err);
            if (err)
                *err = "未知的重判范围";
            return -1;
        });
    // 论坛：独立的 MySQL 连接，进程内随 main 生命周期存在；复用 user_ctrl 解析登录态
    ns_forum_control::ForumControl forum_ctrl(&user_ctrl);
    // M4-1：用户主页（独立 model 连接，构造后注册到 DB 看护）
    ns_user_home_control::UserHomeControl user_home_ctrl;
    // M4-2：题单/每日一题（独立 model 连接，构造后注册到 DB 看护）
    ns_problem_set_control::ProblemSetControl ps_ctrl;
    // M4-4：用户草稿（独立 model 连接，构造后注册到 DB 看护）
    ns_draft_control::DraftControl draft_ctrl(&user_ctrl);

    // 异步判题默认开启（S12）：提交入队立刻返回，后台 worker 判完回填。
    // 需要排查判题链路时可以 OJ_ASYNC_JUDGE=0 退回同步模式（行为和 S11 之前一致）。
    const char *async_env = getenv("OJ_ASYNC_JUDGE");
    const bool async_off = (async_env != nullptr && std::string(async_env) == "0");
    ctrl.StartRecoveryLoop();

    if (!async_off)
    {
        ctrl.EnableAsyncJudge();
        ctrl.StartWorker();
        LOG(INFO) << "异步判题已开启（默认），后台 worker 已启动\n";
    }
    else
    {
        LOG(INFO) << "异步判题已关闭（OJ_ASYNC_JUDGE=0），走同步判题\n";
    }

    // C-2：审计日志留存。默认保留 90 天，OJ_LOG_RETENTION_DAYS=0 关闭。
    {
        const char *ret_env = getenv("OJ_LOG_RETENTION_DAYS");
        int retain_days = (ret_env != nullptr && ret_env[0] != '\0') ? std::atoi(ret_env) : 90;
        if (retain_days > 0)
        {
            std::thread([&admin_ctrl, retain_days]()
                        {
                int deleted = 0;
                admin_ctrl.CleanupLogs(retain_days, &deleted);
                while (true)
                {
                    std::this_thread::sleep_for(std::chrono::hours(24));
                    admin_ctrl.CleanupLogs(retain_days, &deleted);
                } })
                .detach();
            LOG(INFO) << "审计日志留存策略：保留 " << retain_days << " 天\n";
        }
    }

    // MySQL 连接自愈看护：必须在所有 model 构造完成后启动（见 StartDbWatchdog 注释）。
    StartDbWatchdog();

    // M2-1a：运行指标采样。默认每 60 秒一条；OJ_METRIC_SAMPLE_INTERVAL_SEC=0 关闭。
    // 首次延迟 5 秒，等判题机探活/连接就绪；采样/清理失败只记日志，不影响判题。
    {
        const char *interval_env = getenv("OJ_METRIC_SAMPLE_INTERVAL_SEC");
        int interval = 60;
        if (interval_env != nullptr && interval_env[0] != '\0')
        {
            char *end = nullptr;
            long n = std::strtol(interval_env, &end, 10);
            if (end == nullptr || *end != '\0' || n < 0 || n > 86400)
            {
                LOG(WARNING) << "环境变量 OJ_METRIC_SAMPLE_INTERVAL_SEC=" << interval_env
                             << " 无效，使用默认 60 秒\n";
            }
            else
            {
                interval = static_cast<int>(n);
            }
        }
        if (interval > 0)
        {
            if (interval < 10)
                interval = 10; // 防止误配成 1 秒把库写爆
            std::thread([&admin_ctrl, interval]()
                        {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                admin_ctrl.CleanupMetricSamples();
                auto last_cleanup = std::chrono::steady_clock::now();
                while (true)
                {
                    admin_ctrl.SampleMetrics();
                    const auto now = std::chrono::steady_clock::now();
                    if (now - last_cleanup >= std::chrono::hours(6))
                    {
                        admin_ctrl.CleanupMetricSamples();
                        last_cleanup = now;
                    }
                    std::this_thread::sleep_for(std::chrono::seconds(interval));
                } })
                .detach();
            LOG(INFO) << "运行指标采样已启动：每 " << interval << " 秒一条，清理周期 6 小时\n";
        }
        else
        {
            LOG(INFO) << "运行指标采样已关闭（OJ_METRIC_SAMPLE_INTERVAL_SEC=0）\n";
        }
    }

    // 静态资源（assets/static 下放 index.html / login.html / register.html）
    svr.set_base_dir("./assets/static");
    ns_routes::RegisterPublicRoutes(svr, ctrl, admin_ctrl, user_home_ctrl, user_ctrl, ps_ctrl);
    ns_routes::RegisterUserRoutes(svr);
    ns_routes::RegisterForumRoutes(svr, forum_ctrl);
    ns_routes::RegisterAdminRoutes(svr, admin_ctrl, ctrl, ps_ctrl);
    ns_routes::RegisterJudgeRoutes(svr, ctrl);
    ns_routes::RegisterDraftRoutes(svr, draft_ctrl);

    svr.listen("0.0.0.0", 8080);
    return 0;
}
