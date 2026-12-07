#include "../../../libs/vendor/httplib.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <signal.h>
#include <jsoncpp/json/json.h>
#include "routes/route_common.hpp"
#include "routes/public_routes.hpp"
#include "routes/user_routes.hpp"
#include "routes/forum_routes.hpp"
#include "routes/admin_routes.hpp"
#include "routes/judge_routes.hpp"
#include "oj_control.hpp"
#include "user_control.hpp"
#include "admin_control.hpp"
#include "forum_control.hpp"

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

    // 静态资源（assets/static 下放 index.html / login.html / register.html）
    svr.set_base_dir("./assets/static");
    ns_routes::RegisterPublicRoutes(svr, ctrl, admin_ctrl);
    ns_routes::RegisterUserRoutes(svr);
    ns_routes::RegisterForumRoutes(svr, forum_ctrl);
    ns_routes::RegisterAdminRoutes(svr, admin_ctrl, ctrl);
    ns_routes::RegisterJudgeRoutes(svr, ctrl);

    svr.listen("0.0.0.0", 8080);
    return 0;
}
