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
#include <functional>
#include <jsoncpp/json/json.h>
#include "../../../libs/vendor/httplib.h"
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/Util.hpp"
#include "oj_model.hpp"
#include "oj_view.hpp"
#include "submission_model.hpp"
#include "judge_event_model.hpp"
#include "problem_status_model.hpp"
#include "judge_machine_pool.hpp"
#include "metrics_control.hpp"
#include "question_control.hpp"
#include "submission_control.hpp"
#include "judge_control.hpp"
#include "../../../libs/common/JudgeToken.hpp"

namespace ns_control
{
    using namespace ns_view;
    using namespace ns_model;
    using namespace ns_log;
    using namespace ns_judge_pool;
    class Control
    {
    public:

        Control()
            : question_control_(&model_, &view_, &status_model_),
              metrics_control_(&machine_pool_, &submission_model_, &judge_event_model_),
              judge_control_(&model_, &machine_pool_, &submission_model_, &judge_event_model_),
              submission_control_(&submission_model_, &view_, [this]() { return judge_control_.AsyncJudgeEnabled(); })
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
            machine_pool_.OnlineMachine();
        }

        // 探测式恢复：只把真正活着的机器捞回来，返回恢复台数
        int RecoverJudgeMachines()
        {
            return machine_pool_.RecoverOffline();
        }

        ns_view::MetricsData Metrics()
        {
            return metrics_control_.Metrics();
        }

        std::string MetricsJson()
        {
            return metrics_control_.MetricsJson();
        }

        int CleanupJudgeEvents(int days)
        {
            return metrics_control_.CleanupJudgeEvents(days);
        }

        std::string JudgeMachineSnapshot()
        {
            Json::StreamWriterBuilder wb;
            wb["emitUTF8"] = true;
            wb["indentation"] = "";
            return Json::writeString(wb, machine_pool_.Snapshot());
        }

        // 后台恢复线程：每 5 秒扫一次离线机器，探活成功就拉回在线列表。
        // 之前全离线后只能 kill -QUIT oj_server 才能恢复，判题会一直报"暂时不可用"。
        // force_recovery 为 SIGQUIT 置位回调：只在普通线程上下文触发强制恢复，
        // 由恢复线程 100ms 切片检查，避免信号处理器里直接加锁/记日志。
        void StartRecoveryLoop(std::function<bool()> force_recovery = nullptr)
        {
            if (recovery_running_)
                return;
            recovery_running_ = true;
            recovery_ = std::thread([this, force_recovery]() {
                auto run_force_recovery = [&]() {
                    if (force_recovery && force_recovery())
                        Recovery();
                };
                auto short_wait = [&](int total_ms) {
                    for (int elapsed = 0; elapsed < total_ms && recovery_running_; elapsed += 100)
                    {
                        run_force_recovery();
                        std::this_thread::sleep_for(std::chrono::milliseconds(
                            std::min(100, total_ms - elapsed)));
                    }
                };
                short_wait(5000); // 启动时先让判题机就位
                while (recovery_running_)
                {
                    run_force_recovery();
                    // 在线机器也一起探：一台机器悄悄死了、又恰好没被调度选中，
                    // 以前的"只探离线"永远发现不了它（N1 遗留的"死机仍显示 online"）。
                    int changed = machine_pool_.ProbeAll();
                    if (changed > 0)
                        LOG(INFO) << "健康检查：判题机在线状态变化 " << changed << " 台\n";
                    // 拆成 100ms 小睡，SIGTERM/强制恢复都不用等满 5 秒。
                    short_wait(5000);
                }
            });
        }
        // 管理端改完题库后调用：把题目缓存整张换新（P4 新增题目、后续编辑/下线都要用）
        bool ReloadQuestions()
        {
            return question_control_.ReloadQuestions();
        }
        // N5：题库页服务端筛选 + 分页。参数都来自查询串，非法值一律当"不过滤"，
        // 不要让用户随手改 URL 就 500。
        bool AllQuestions(const std::string &keyword, const std::string &star,
                          const std::string &tag, int page, uint64_t user_id, std::string *html)
        {
            return question_control_.AllQuestions(keyword, star, tag, page, user_id, html);
        }
        // M4-4b：给首页推荐/每日一题等 JSON 接口批量取三态（匿名返回空 map）。
        bool QuestionStatuses(uint64_t user_id, const std::vector<std::string> &numbers,
                              std::map<std::string, int> *out)
        {
            return question_control_.QuestionStatuses(user_id, numbers, out);
        }
        // 首页"热门标签"
        bool HotTags(int limit, std::vector<std::pair<std::string, int>> *out)
        {
            return question_control_.HotTags(limit, out);
        }
        // 首页"练习推荐"
        bool Recommend(int count, std::vector<Question> *out)
        {
            return question_control_.Recommend(count, out);
        }
        // 提交记录列表页（公开榜单语义：不要求登录，未登录也能看）
        bool AllSubmissions(int page, const std::string &verdict, const std::string &keyword, std::string *html)
        {
            return submission_control_.AllSubmissions(page, verdict, keyword, html);
        }
        bool OneSubmission(const std::string &id_str, bool is_admin, std::string *html)
        {
            return submission_control_.OneSubmission(id_str, is_admin, html);
        }
        int RejudgeSubmission(uint64_t id, std::string *detail, std::string *why)
        {
            return submission_control_.RejudgeSubmission(id, detail, why);
        }
        int RejudgeProblem(const std::string &question_number, std::string *detail, std::string *why)
        {
            return submission_control_.RejudgeProblem(question_number, detail, why);
        }
        bool RejudgeQueueBusy()
        {
            return submission_control_.RejudgeQueueBusy();
        }
        std::string RejudgeQueueBusyReason()
        {
            return submission_control_.RejudgeQueueBusyReason();
        }
        bool OneQuestion(std::string &number, uint64_t user_id, std::string *html)
        {
            return question_control_.OneQuestion(number, user_id, html);
        }
        void Judge(uint64_t user_id, const std::string &number, const std::string in_json, std::string *out_json,
                   long long existing_id = -1, int judge_attempt = -1)
        {
            judge_control_.Judge(user_id, number, in_json, out_json, existing_id, judge_attempt);
        }
        bool AsyncJudgeEnabled() const { return judge_control_.AsyncJudgeEnabled(); }
        void EnableAsyncJudge() { judge_control_.EnableAsyncJudge(); }
        int JudgeAsync(uint64_t user_id, const std::string &number,
                       const std::string in_json, std::string *out_json)
        {
            return judge_control_.JudgeAsync(user_id, number, in_json, out_json);
        }
        // S11c：给前端轮询用的轻量接口。只回"判到哪了"，不带代码和输出。
        bool SubmissionStatus(const std::string &id_str, std::string *json, bool *found)
        {
            return submission_control_.SubmissionStatus(id_str, json, found);
        }
        // 后台线程入口（不返回，直到进程退出）
        void StartWorker()
        {
            judge_control_.StartWorker();
        }

        // 优雅停机：先停探活/认领，再交给判题控制 join worker 并重置 judging。
        void Stop()
        {
            recovery_running_ = false;
            if (recovery_.joinable())
                recovery_.join();
            judge_control_.Stop();
        }

        Model model_;
        View view_;
        JudgeMachinePool machine_pool_;
        ns_submission_model::SubmissionModel submission_model_;
        ns_judge_event_model::JudgeEventModel judge_event_model_;
        ns_problem_status_model::ProblemStatusModel status_model_;
        QuestionControl question_control_;
        MetricsControl metrics_control_;
        JudgeControl judge_control_;
        SubmissionControl submission_control_;
        std::atomic<bool> recovery_running_{false};
        std::thread recovery_;
    };
}