#pragma once
// M2-1b：指标告警判断（纯函数，便于单测）。
//
// D3-b：告警改为三态（trigger / reminder / recover）：
//   - 首次越过阈值触发一次；
//   - 持续异常按 remind_sec 提醒，避免重复刷屏；
//   - 恢复时显式发出 recover 事件并清空状态；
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
        long long remind_sec = 6 * 3600; // 持续提醒间隔（秒），0 关闭
    };

    struct AlertTrack
    {
        bool active = false;
        long long since = 0;       // 首次触发时间（epoch 秒）
        long long last_notify = 0; // 上次通知时间（epoch 秒）
        std::string detail;        // 当前活动描述
    };

    struct AlertState
    {
        AlertTrack queue;
        AlertTrack machine;
        AlertTrack failure;
    };

    struct AlertInput
    {
        int pending = 0;
        int online = 0;
        int total = 0;
        int recent_done = 0;
        int recent_failed = 0;
        long long now_sec = 0; // 采样时刻；0 表示未知（测试/未设）
    };

    struct AlertEvent
    {
        std::string kind;
        std::string phase; // trigger / reminder / recover
        std::string detail;
    };

    inline int FailurePct(int failed, int done)
    {
        if (done <= 0 || failed <= 0)
            return 0;
        int pct = failed * 100 / done;
        return pct > 100 ? 100 : pct;
    }

    inline std::string DurationText(long long since, long long now)
    {
        if (since <= 0 || now <= 0 || now < since)
            return "持续时长未知";
        return "已持续 " + std::to_string((now - since) / 60) + " 分钟";
    }

    inline void EvaluateOne(const std::string &kind, bool bad, const std::string &detail,
                            long long now, long long remind_sec, AlertTrack *track,
                            std::vector<AlertEvent> *events)
    {
        if (track == nullptr || events == nullptr)
            return;
        if (!track->active)
        {
            if (bad)
            {
                track->active = true;
                track->since = now;
                track->last_notify = now;
                track->detail = detail;
                AlertEvent e;
                e.kind = kind;
                e.phase = "trigger";
                e.detail = detail;
                events->push_back(e);
            }
            return;
        }
        // 已经处于活动状态：维护最新描述；条件恢复时发 recover。
        if (bad)
        {
            track->detail = detail;
            if (remind_sec > 0 && now > 0 && track->last_notify > 0 &&
                now - track->last_notify >= remind_sec)
            {
                track->last_notify = now;
                AlertEvent e;
                e.kind = kind;
                e.phase = "reminder";
                e.detail = detail + "；" + DurationText(track->since, now);
                events->push_back(e);
            }
            return;
        }
        AlertEvent e;
        e.kind = kind;
        e.phase = "recover";
        if (now > 0 && track->since > 0)
            e.detail = "已恢复：" + track->detail + "；" + DurationText(track->since, now);
        else
            e.detail = "已恢复：" + track->detail + "；持续时长未知";
        events->push_back(e);
        track->active = false;
        track->since = 0;
        track->last_notify = 0;
        track->detail.clear();
    }

    inline std::vector<AlertEvent> Evaluate(const AlertInput &in, const AlertConfig &cfg,
                                            AlertState *state)
    {
        std::vector<AlertEvent> events;
        if (state == nullptr)
            return events;

        const bool queue_bad = cfg.pending_threshold > 0 && in.pending >= cfg.pending_threshold;
        std::string queue_detail;
        if (queue_bad)
            queue_detail = "待判题堆积：pending=" + std::to_string(in.pending) +
                           "（阈值 " + std::to_string(cfg.pending_threshold) + "）";
        EvaluateOne("queue_backlog", queue_bad, queue_detail, in.now_sec,
                    cfg.remind_sec, &state->queue, &events);

        const int offline = in.total - in.online;
        const bool machine_bad = cfg.offline_threshold > 0 && in.total > 0 &&
                                 offline >= cfg.offline_threshold;
        std::string machine_detail;
        if (machine_bad)
            machine_detail = "判题机离线：online=" + std::to_string(in.online) + "/" +
                             std::to_string(in.total) + "（阈值 " +
                             std::to_string(cfg.offline_threshold) + " 台）";
        EvaluateOne("judge_machine_offline", machine_bad, machine_detail, in.now_sec,
                    cfg.remind_sec, &state->machine, &events);

        const int pct = FailurePct(in.recent_failed, in.recent_done);
        const bool failure_bad = cfg.fail_rate_pct > 0 && in.recent_done >= cfg.fail_min_done &&
                                 pct >= cfg.fail_rate_pct;
        std::string failure_detail;
        if (failure_bad)
            failure_detail = "近 1 小时判题失败率 " + std::to_string(pct) + "%（failed=" +
                             std::to_string(in.recent_failed) + "/done=" +
                             std::to_string(in.recent_done) + "，阈值 " +
                             std::to_string(cfg.fail_rate_pct) + "%）";
        EvaluateOne("judge_failure_rate", failure_bad, failure_detail, in.now_sec,
                    cfg.remind_sec, &state->failure, &events);

        return events;
    }
} // namespace ns_metric_alert
