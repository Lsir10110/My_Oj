// M2-1b/D3-b：指标告警判断单测（纯函数，不依赖 MySQL / 服务）。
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

static const AlertEvent *FindEvent(const std::vector<AlertEvent> &events,
                                   const std::string &kind, const std::string &phase)
{
    for (size_t i = 0; i < events.size(); ++i)
        if (events[i].kind == kind && events[i].phase == phase)
            return &events[i];
    return nullptr;
}

int main()
{
    AlertConfig cfg;
    cfg.pending_threshold = 20;
    cfg.offline_threshold = 1;
    cfg.fail_rate_pct = 20;
    cfg.fail_min_done = 5;
    cfg.remind_sec = 3600;

    {
        AlertState st;
        AlertInput in;
        in.pending = 19;
        in.online = 2;
        in.total = 2;
        in.recent_done = 10;
        in.recent_failed = 0;
        in.now_sec = 1000;
        std::vector<AlertEvent> e = Evaluate(in, cfg, &st);
        Check(e.empty(), "未达阈值不触发堆积告警");

        in.pending = 20;
        e = Evaluate(in, cfg, &st);
        const AlertEvent *trigger = FindEvent(e, "queue_backlog", "trigger");
        Check(trigger != nullptr, "pending 达阈值触发堆积告警（trigger）");
        Check(st.queue.active && st.queue.since == 1000, "触发后记录活动状态与开始时间");

        in.now_sec = 2000;
        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "持续堆积未到提醒间隔不重复告警");

        in.now_sec = 4600;
        e = Evaluate(in, cfg, &st);
        const AlertEvent *remind = FindEvent(e, "queue_backlog", "reminder");
        Check(remind != nullptr, "持续堆积达到 remind_sec 发送提醒");
        Check(remind && remind->detail.find("已持续 60 分钟") != std::string::npos,
              "提醒文案包含持续时长");
        Check(st.queue.last_notify == 4600, "提醒后更新 last_notify");

        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "提醒后同一时刻不重复提醒");

        in.pending = 19;
        in.now_sec = 8200;
        e = Evaluate(in, cfg, &st);
        const AlertEvent *recover = FindEvent(e, "queue_backlog", "recover");
        Check(recover != nullptr, "恢复时发送 recover 事件");
        Check(recover && recover->detail.find("已恢复") != std::string::npos &&
                  recover->detail.find("已持续 120 分钟") != std::string::npos,
              "恢复文案包含已恢复与持续时长");
        Check(!st.queue.active && st.queue.since == 0, "恢复后清空活动状态");

        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "恢复后不再产生告警");
        in.pending = 20;
        in.now_sec = 9000;
        e = Evaluate(in, cfg, &st);
        Check(FindEvent(e, "queue_backlog", "trigger") != nullptr && st.queue.since == 9000,
              "恢复后再次超阈值重新触发并从新时间计时");
    }

    {
        AlertState st;
        AlertInput in;
        in.total = 2;
        in.online = 1;
        in.now_sec = 100;
        std::vector<AlertEvent> e = Evaluate(in, cfg, &st);
        Check(FindEvent(e, "judge_machine_offline", "trigger") != nullptr,
              "离线判题机触发告警");

        in.online = 2;
        in.now_sec = 200;
        e = Evaluate(in, cfg, &st);
        Check(FindEvent(e, "judge_machine_offline", "recover") != nullptr,
              "判题机恢复后发送 recover");

        in.online = 2;
        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "判题机持续正常不告警");

        in.online = 0;
        in.now_sec = 0;
        e = Evaluate(in, cfg, &st);
        const AlertEvent *trigger = FindEvent(e, "judge_machine_offline", "trigger");
        Check(trigger != nullptr, "now_sec 未知时仍可触发告警");
        in.online = 2;
        e = Evaluate(in, cfg, &st);
        const AlertEvent *recover = FindEvent(e, "judge_machine_offline", "recover");
        Check(recover && recover->detail.find("持续时长未知") != std::string::npos,
              "now_sec 未知时恢复文案标记持续时长未知");
    }

    {
        AlertState st;
        AlertInput in;
        in.total = 1;
        in.online = 1;
        in.recent_done = 4;
        in.recent_failed = 4;
        in.now_sec = 100;
        std::vector<AlertEvent> e = Evaluate(in, cfg, &st);
        Check(e.empty(), "样本不足 fail_min_done 不判断失败率");

        in.recent_done = 5;
        in.recent_failed = 1;
        e = Evaluate(in, cfg, &st);
        Check(FindEvent(e, "judge_failure_rate", "trigger") != nullptr,
              "SE 率达阈值触发失败率告警");

        in.now_sec = 300;
        e = Evaluate(in, cfg, &st);
        Check(e.empty(), "持续失败未到提醒间隔不重复告警");

        in.recent_failed = 0;
        e = Evaluate(in, cfg, &st);
        Check(FindEvent(e, "judge_failure_rate", "recover") != nullptr,
              "失败率恢复时发送 recover");

        in.recent_failed = 2; // 40%
        e = Evaluate(in, cfg, &st);
        Check(FindEvent(e, "judge_failure_rate", "trigger") != nullptr,
              "恢复后再次超阈值重新触发");
    }

    {
        AlertState st;
        AlertInput in;
        in.total = 1;
        in.online = 1;
        in.recent_done = 100;
        in.recent_failed = 100;
        in.now_sec = 100;
        std::vector<AlertEvent> e = Evaluate(in, cfg, &st);
        Check(FindEvent(e, "judge_failure_rate", "trigger") != nullptr, "100% 失败率可触发");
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
        in.now_sec = 100;
        std::vector<AlertEvent> e = Evaluate(in, off, &st);
        Check(e.empty(), "阈值设为 0 时全部告警关闭");

        // 已经活动的告警遇到阈值关闭，按恢复处理并清空。
        AlertState active;
        AlertConfig on = cfg;
        on.remind_sec = 0;
        e = Evaluate(in, on, &active);
        Check(FindEvent(e, "queue_backlog", "trigger") != nullptr, "开启时触发堆积告警");
        e = Evaluate(in, off, &active);
        Check(FindEvent(e, "queue_backlog", "recover") != nullptr && !active.queue.active,
              "阈值置 0 时活动告警转恢复");
    }

    {
        AlertState st;
        AlertInput in;
        in.pending = 20;
        in.now_sec = 100;
        AlertConfig no_remind = cfg;
        no_remind.remind_sec = 0;
        std::vector<AlertEvent> e = Evaluate(in, no_remind, &st);
        Check(FindEvent(e, "queue_backlog", "trigger") != nullptr, "remind_sec=0 仍能触发");
        in.now_sec = 100 + 100000;
        e = Evaluate(in, no_remind, &st);
        Check(e.empty(), "remind_sec=0 时不发送持续提醒");
    }

    if (g_failed == 0)
        std::printf("PASS metric_alert_test\n");
    else
        std::printf("FAIL metric_alert_test (%d)\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
