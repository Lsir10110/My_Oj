#include "../../../libs/vendor/httplib.h"
#include <iostream>
#include <cstdlib>
#include <thread>
#include <chrono>
#include <signal.h>
#include <cstring>
#include <mysql/mysql.h>
#include <jsoncpp/json/json.h>
#include "db_conf.hpp"
#include "../../../libs/common/DbWatchdog.hpp"
#include "routes/route_common.hpp"
#include "view/common_view.hpp"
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

// SIGQUIT：信号处理器只置位；真正的恢复由恢复线程在普通上下文执行，
// 避免在信号处理器里加锁或写日志（非 async-signal-safe）。
static volatile sig_atomic_t g_force_recovery_requested = 0;

static void RequestForceRecovery(int)
{
    g_force_recovery_requested = 1;
}

static bool TakeForceRecoveryRequest()
{
    if (g_force_recovery_requested == 0)
        return false;
    // 清除标志时短暂屏蔽 SIGQUIT，避免"读到 1 后被新信号置位又立刻清零"丢请求。
    sigset_t mask, old_mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGQUIT);
    if (sigprocmask(SIG_BLOCK, &mask, &old_mask) != 0)
        return false;
    const bool requested = g_force_recovery_requested != 0;
    g_force_recovery_requested = 0;
    sigprocmask(SIG_SETMASK, &old_mask, nullptr);
    return requested;
}

// SIGTERM/SIGINT：只做 async-signal-safe 的事——写一个字节唤醒停机线程。
// 真正的 svr.stop()/worker join 在普通线程里做。
static int g_shutdown_fd = -1;
static void RequestShutdown(int)
{
    if (g_shutdown_fd >= 0)
    {
        const char c = 1;
        ssize_t ignored = ::write(g_shutdown_fd, &c, 1);
        (void)ignored;
    }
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
    struct sigaction force_recovery_action = {};
    force_recovery_action.sa_handler = RequestForceRecovery;
    sigemptyset(&force_recovery_action.sa_mask);
    force_recovery_action.sa_flags = SA_RESTART;
    if (sigaction(SIGQUIT, &force_recovery_action, nullptr) != 0)
        LOG(ERROR) << "安装 SIGQUIT 处理失败: " << strerror(errno) << "\n";

    Server svr;
    Control ctrl;

    // 优雅停机：SIGTERM/SIGINT 唤醒该线程，调 svr.stop() 让 listen 返回；
    // 随后 main 里 ctrl.Stop() join worker，把仍在判的提交判完再退出。
    int shutdown_pipe[2] = {-1, -1};
    std::thread shutdown_thread;
    if (pipe(shutdown_pipe) == 0)
    {
        g_shutdown_fd = shutdown_pipe[1];
        signal(SIGTERM, RequestShutdown);
        signal(SIGINT, RequestShutdown);
        const int read_fd = shutdown_pipe[0];
        shutdown_thread = std::thread([&svr, read_fd]() {
            char c = 0;
            while (::read(read_fd, &c, 1) < 0 && errno == EINTR)
            {
            }
            svr.stop();
            ::close(read_fd);
        });
    }
    else
    {
        LOG(ERROR) << "创建停机管道失败，SIGTERM 将无法优雅停机: " << strerror(errno) << "\n";
    }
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
    ctrl.StartRecoveryLoop(TakeForceRecoveryRequest);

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
        int judge_event_retention_days = 14;
        {
            const char *je_env = getenv("OJ_JUDGE_EVENT_RETENTION_DAYS");
            if (je_env != nullptr && je_env[0] != '\0')
            {
                char *end = nullptr;
                long n = std::strtol(je_env, &end, 10);
                if (end == nullptr || *end != '\0' || n < 0 || n > 3650)
                    LOG(WARNING) << "环境变量 OJ_JUDGE_EVENT_RETENTION_DAYS=" << je_env
                                 << " 无效，使用默认 14 天\n";
                else
                    judge_event_retention_days = static_cast<int>(n);
            }
        }
        if (interval > 0)
        {
            if (interval < 10)
                interval = 10; // 防止误配成 1 秒把库写爆
            std::thread([&admin_ctrl, &ctrl, interval, judge_event_retention_days]()
                        {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                admin_ctrl.CleanupMetricSamples();
                if (judge_event_retention_days > 0)
                    ctrl.CleanupJudgeEvents(judge_event_retention_days);
                auto last_cleanup = std::chrono::steady_clock::now();
                while (true)
                {
                    admin_ctrl.SampleMetrics();
                    const auto now = std::chrono::steady_clock::now();
                    if (now - last_cleanup >= std::chrono::hours(6))
                    {
                        admin_ctrl.CleanupMetricSamples();
                        if (judge_event_retention_days > 0)
                            ctrl.CleanupJudgeEvents(judge_event_retention_days);
                        last_cleanup = now;
                    }
                    std::this_thread::sleep_for(std::chrono::seconds(interval));
                } })
                .detach();
            LOG(INFO) << "运行指标采样已启动：每 " << interval << " 秒一条，清理周期 6 小时"
                      << "，判题事件保留 " << judge_event_retention_days << " 天\n";
        }
        else
        {
            LOG(INFO) << "运行指标采样已关闭（OJ_METRIC_SAMPLE_INTERVAL_SEC=0）\n";
        }
    }

    // 第 4 批：email_token 定期清理。默认保留 7 天，OJ_EMAIL_TOKEN_RETENTION_DAYS=0 关闭。
    // 首次延迟 30 秒，之后每 6 小时清一次；失败只记日志，不影响注册/找回密码。
    {
        const char *ret_env = getenv("OJ_EMAIL_TOKEN_RETENTION_DAYS");
        int retain_days = (ret_env != nullptr && ret_env[0] != '\0') ? std::atoi(ret_env) : 7;
        if (retain_days > 0)
        {
            std::thread([retain_days]()
                        {
                std::this_thread::sleep_for(std::chrono::seconds(30));
                while (true)
                {
                    const int deleted = user_ctrl.CleanupEmailTokens(retain_days);
                    if (deleted > 0)
                        LOG(INFO) << "清理 email_token " << deleted << " 行（保留 "
                                  << retain_days << " 天）\n";
                    std::this_thread::sleep_for(std::chrono::hours(6));
                } })
                .detach();
            LOG(INFO) << "email_token 清理已启动：保留 " << retain_days << " 天，每 6 小时一次\n";
        }
        else
        {
            LOG(INFO) << "email_token 清理已关闭（OJ_EMAIL_TOKEN_RETENTION_DAYS=0）\n";
        }
    }

    // 未认证请求体上限：正常提交/评论远小于 1MB；先由 httplib 直接返回 413，
    // 业务层原有的 64KB 校验继续保留作为第二道闸。
    svr.set_payload_max_length(1024 * 1024);

    // 静态资源（assets/static 下放 index.html / login.html / register.html）。
    // 静态文件的优先级高于普通路由，所以图标预览页要在 file_request_handler 里拦截。
    svr.set_base_dir("./assets/static");
    svr.set_file_request_handler([](const httplib::Request &req, httplib::Response &res)
            {
        static const bool icon_preview = []()
        {
            const char *v = getenv("OJ_ENABLE_ICON_PREVIEW");
            return v != nullptr && strcmp(v, "1") == 0;
        }();
        if ((req.path == "/icons/index.html" || req.path == "/icons/preview.html") && !icon_preview)
        {
            res.status = 404;
            res.body = ns_view::ErrorPageHtml(404, "页面不存在", "这个页面不对外公开。");
            res.set_header("Content-Type", "text/html;charset=utf-8");
        } });
    ns_routes::RegisterPublicRoutes(svr, ctrl, admin_ctrl, user_home_ctrl, user_ctrl, ps_ctrl);
    ns_routes::RegisterUserRoutes(svr);
    ns_routes::RegisterForumRoutes(svr, forum_ctrl);
    ns_routes::RegisterAdminRoutes(svr, admin_ctrl, ctrl, ps_ctrl);
    ns_routes::RegisterJudgeRoutes(svr, ctrl);
    ns_routes::RegisterDraftRoutes(svr, draft_ctrl);

    // 端口可用环境变量覆盖，方便本机临时实例/测试；生产默认 8080 不变。
    int listen_port = 8080;
    {
        const char *p = getenv("OJ_LISTEN_PORT");
        const int v = (p != nullptr && *p != '\0') ? atoi(p) : 0;
        if (v > 0 && v <= 65535)
            listen_port = v;
    }
    const char *listen_addr = getenv("OJ_LISTEN_ADDR");
    if (listen_addr == nullptr || *listen_addr == '\0')
        listen_addr = "0.0.0.0";
    const bool listen_ok = svr.listen(listen_addr, listen_port);
    if (!listen_ok)
        LOG(ERROR) << "HTTP listen 失败（" << listen_addr << ":" << listen_port << " 可能被占用）\n";

    // 唤醒/收尾停机线程；listen 失败时关闭写端让它从 read 返回。
    if (shutdown_pipe[1] >= 0)
    {
        g_shutdown_fd = -1;
        ::close(shutdown_pipe[1]);
        shutdown_pipe[1] = -1;
    }
    if (shutdown_thread.joinable())
        shutdown_thread.join();

    // 服务器不再接收请求后，worker 把手上的那条判完；join 后仍卡在 judging 的
    // 只可能是异常/被杀路径，无条件放回 pending，保证重启后不会永久卡住。
    ctrl.Stop();

    return listen_ok ? 0 : 1;
}
