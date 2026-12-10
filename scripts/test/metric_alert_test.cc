// M2-1b：指标告警判断单测（纯函数，不依赖 MySQL / 服务）。
#include <cstdio>
#include <string>
#include <vector>
#include "infra/metric_alert.hpp"

using namespace ns_metric_alert;

static int g_failed = 0;

static void Check(bool ok, const std::string &name, const std::string &detail = "")
{
    if (ok)
        std::printf("[PASS] %s\n", name.c_str());
    else
    {
        std::printf("[FAIL] %s %s\n", name.c_str(), detail.c_str());
        ++g_failed;
    }
}

static bool HasKind(const std::vector<AlertEvent> &events, const std::string &kind)
{
    for (size_t i = 0; i < events.size(); ++i)
        if (events[i].kind == kind)
            return true;
    return false;
}

int main()
{
    AlertConfig cfg;
    cfg.pending_threshold = 20;
    cfg.offline_threshold = 1;
    cfg.fail_rate_pct = 20;
    cfg.fail_min_done = 5;

    {
        AlertState st;
        AlertInput in;
        in.pending = 19;
        in.online = 2;
        in.total = 2;
        in.recent_done = 10;
        in.recent_failed = 0;
        std::vector<AlertEvent> e = Evaluate(in, cfg, &st);
        Check(e.empty(), "未达阈值不告警");

        in.pending = 20;
        e = Evaluate(in, cfg, &st);
        Check(HasKind(e, "queue_backlog"), "pending 达阈值触发堆积告警");

        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "持续堆积不重复告警");

        in.pending = 19;
        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "恢复时不产生告警");
        in.pending = 20;
        e = Evaluate(in, cfg, &st);
        Check(HasKind(e, "queue_backlog"), "恢复后再次超阈值重新告警");
    }

    {
        AlertState st;
        AlertInput in;
        in.total = 2;
        in.online = 1;
        in.recent_done = 0;
        std::vector<AlertEvent> e = Evaluate(in, cfg, &st);
        Check(HasKind(e, "judge_machine_offline"), "离线判题机触发告警");

        in.online = 2;
        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "判题机恢复后不再告警");
    }

    {
        AlertState st;
        AlertInput in;
        in.total = 1;
        in.online = 1;
        in.recent_done = 4;
        in.recent_failed = 4;
        std::vector<AlertEvent> e = Evaluate(in, cfg, &st);
        Check(e.empty(), "样本不足 fail_min_done 不判断失败率");

        in.recent_done = 5;
        in.recent_failed = 1;
        e = Evaluate(in, cfg, &st);
        Check(HasKind(e, "judge_failure_rate"), "SE 率达阈值触发失败率告警");

        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "持续失败不重复告警");

        in.recent_failed = 0;
        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "失败率恢复不产生告警");
        in.recent_failed = 2; // 40%
        e = Evaluate(in, cfg, &st);
        Check(HasKind(e, "judge_failure_rate"), "恢复后再次超阈值重新告警");
    }

    {
        AlertState st;
        AlertInput in;
        in.total = 1;
        in.online = 1;
        in.recent_done = 100;
        in.recent_failed = 100;
        std::vector<AlertEvent> e = Evaluate(in, cfg, &st);
        Check(HasKind(e, "judge_failure_rate"), "100% 失败率可触发");
        Check(FailurePct(1, 0) == 0, "无样本时失败率为 0");
    }

    {
        AlertConfig off;
        off.pending_threshold = 0;
        off.offline_threshold = 0;
        off.fail_rate_pct = 0;
        AlertState st;
        AlertInput in;
        in.pending = 999;
        in.total = 3;
        in.online = 0;
        in.recent_done = 100;
        in.recent_failed = 100;
        std::vector<AlertEvent> e = Evaluate(in, off, &st);
        Check(e.empty(), "阈值设为 0 时全部告警关闭");
    }

    if (g_failed == 0)
        std::printf("PASS metric_alert_test\n");
    else
        std::printf("FAIL metric_alert_test (%d)\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
