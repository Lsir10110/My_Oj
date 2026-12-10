#pragma once
// M2-1b：指标告警判断（纯函数，便于单测）。
//
// 设计取舍：
//   - 同一异常持续期间只告警一次，恢复后状态复位，下一次异常再告警；
//   - 失败率用近 1 小时的 "SE / 判完" 口径，并要求最少样本数，避免一条提交就 100%；
//   - 阈值 <= 0 表示关闭该项，方便按环境调整。
#include <string>
#include <vector>

namespace ns_metric_alert
{
    struct AlertConfig
    {
        int pending_threshold = 20; // 待判题 >= 此值
        int offline_threshold = 1;  // 离线判题机 >= 此值
        int fail_rate_pct = 20;     // SE 率 >= 此百分比
        int fail_min_done = 5;      // 失败率至少需要这么多已判完样本
    };

    struct AlertState
    {
        bool queue_active = false;
        bool machine_active = false;
        bool failure_active = false;
    };

    struct AlertInput
    {
        int pending = 0;
        int online = 0;
        int total = 0;
        int recent_done = 0;
        int recent_failed = 0;
    };

    struct AlertEvent
    {
        std::string kind;
        std::string detail;
    };

    inline int FailurePct(int failed, int done)
    {
        if (done <= 0 || failed <= 0)
            return 0;
        int pct = failed * 100 / done;
        return pct > 100 ? 100 : pct;
    }

    inline std::vector<AlertEvent> Evaluate(const AlertInput &in, const AlertConfig &cfg,
                                            AlertState *state)
    {
        std::vector<AlertEvent> events;
        if (state == nullptr)
            return events;

        const bool queue_bad = cfg.pending_threshold > 0 && in.pending >= cfg.pending_threshold;
        if (queue_bad && !state->queue_active)
        {
            AlertEvent e;
            e.kind = "queue_backlog";
            e.detail = "待判题堆积：pending=" + std::to_string(in.pending) +
                       "（阈值 " + std::to_string(cfg.pending_threshold) + "）";
            events.push_back(e);
        }
        state->queue_active = queue_bad;

        const int offline = in.total - in.online;
        const bool machine_bad = cfg.offline_threshold > 0 && in.total > 0 &&
                                 offline >= cfg.offline_threshold;
        if (machine_bad && !state->machine_active)
        {
            AlertEvent e;
            e.kind = "judge_machine_offline";
            e.detail = "判题机离线：online=" + std::to_string(in.online) + "/" +
                       std::to_string(in.total) + "（阈值 " + std::to_string(cfg.offline_threshold) +
                       " 台）";
            events.push_back(e);
        }
        state->machine_active = machine_bad;

        const int pct = FailurePct(in.recent_failed, in.recent_done);
        const bool failure_bad = cfg.fail_rate_pct > 0 && in.recent_done >= cfg.fail_min_done &&
                                 pct >= cfg.fail_rate_pct;
        if (failure_bad && !state->failure_active)
        {
            AlertEvent e;
            e.kind = "judge_failure_rate";
            e.detail = "近 1 小时判题失败率 " + std::to_string(pct) + "%（failed=" +
                       std::to_string(in.recent_failed) + "/done=" + std::to_string(in.recent_done) +
                       "，阈值 " + std::to_string(cfg.fail_rate_pct) + "%）";
            events.push_back(e);
        }
        state->failure_active = failure_bad;

        return events;
    }
} // namespace ns_metric_alert
