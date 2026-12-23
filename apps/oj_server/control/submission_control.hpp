#pragma once
#include <string>
#include <vector>
#include <sstream>
#include <cstdlib>
#include <functional>
#include <jsoncpp/json/json.h>
#include "oj_view.hpp"
#include "submission_model.hpp"

namespace ns_control
{
    using namespace ns_view;
    // 提交记录页与重判操作：只读/重置提交状态，不执行判题。
    class SubmissionControl
    {
    public:
        // M3-1：重判时队列积压上限（pending+judging）
        static const int kRejudgeQueueLimit = 200;

        SubmissionControl(ns_submission_model::SubmissionModel *submission_model,
                          ns_view::View *view,
                          std::function<bool()> async_enabled)
            : submission_model_(submission_model), view_(view), async_enabled_(async_enabled) {}

        // 提交记录列表页（公开榜单语义：不要求登录，未登录也能看）
        // 服务端分页 + 结论/关键词过滤：数据量涨起来以后不能再靠前端筛一屏
        bool AllSubmissions(int page, const std::string &verdict, const std::string &keyword, std::string *html)
        {
            static const int kPageSize = 20;
            std::vector<ns_submission_model::SubmissionRow> rows;
            int total = 0;
            if (!submission_model_->ListPage(page, kPageSize, verdict, keyword, &rows, &total))
                return false;
            const int max_page = (total + kPageSize - 1) / kPageSize;
            const int cur_page = (max_page > 0 && page > max_page) ? max_page : (page < 1 ? 1 : page);
            return view_->SubmissionsExpandHtml(rows, verdict, keyword, cur_page, max_page, total, html);
        }
        // 单次提交详情页（公开，不要求登录）。M3-1：is_admin 决定是否渲染"重判"按钮，
        // 权限校验在路由层做，这里只负责展示。
        bool OneSubmission(const std::string &id_str, bool is_admin, std::string *html)
        {
            uint64_t id = std::strtoull(id_str.c_str(), nullptr, 10);
            ns_submission_model::Submission s;
            if (!submission_model_->GetById(id, &s))
                return false; // 没有这条记录
            return view_->SubmissionExpandHtml(s, is_admin, html);
        }

        // M3-1：重判。同步判题模式下没有后台 worker 消费 pending，直接拒绝并说明原因，
        // 避免把提交置成 pending 后永远没人判。
        // 返回重置条数；0 表示状态不允许/没有目标（why 说明）；-1 表示内部错误。
        int RejudgeSubmission(uint64_t id, std::string *detail, std::string *why)
        {
            if (!async_enabled_())
            {
                *why = "当前是同步判题模式（OJ_ASYNC_JUDGE=0），重判需要异步队列；请在异步模式下操作";
                return 0;
            }
            if (RejudgeQueueBusy())
            {
                *why = RejudgeQueueBusyReason();
                return 0;
            }
            std::string old_verdict;
            int n = submission_model_->RejudgeOne(id, &old_verdict, why);
            if (n == 1)
            {
                std::ostringstream d;
                d << "原结论 " << (old_verdict.empty() ? "—" : old_verdict);
                if (detail)
                    *detail = d.str();
            }
            return n;
        }

        // M3-1：按题批量重判（只处理已判完的记录，单次上限 500 条）。
        int RejudgeProblem(const std::string &question_number, std::string *detail, std::string *why)
        {
            if (!async_enabled_())
            {
                *why = "当前是同步判题模式（OJ_ASYNC_JUDGE=0），重判需要异步队列；请在异步模式下操作";
                return 0;
            }
            if (RejudgeQueueBusy())
            {
                *why = RejudgeQueueBusyReason();
                return 0;
            }
            return submission_model_->RejudgeByProblem(question_number, detail, why);
        }

        // 队列积压保护：pending + judging 超过上限时拒绝批量重判，避免把判题机压垮。
        bool RejudgeQueueBusy()
        {
            return submission_model_->CountByState("pending") + submission_model_->CountByState("judging") >
                   kRejudgeQueueLimit;
        }
        std::string RejudgeQueueBusyReason()
        {
            std::ostringstream oss;
            oss << "判题队列积压（pending+judging="
                << (submission_model_->CountByState("pending") + submission_model_->CountByState("judging"))
                << "）超过上限 " << kRejudgeQueueLimit << "，请等队列消化后再重判";
            return oss.str();
        }
        // S11c：给前端轮询用的轻量接口。只回"判到哪了"，不带代码和输出。
        // state=done 时顺手把 stdout/stderr 一起带回去，前端拿到就能直接渲染结果，
        // 不用再请求一次详情页。
        bool SubmissionStatus(const std::string &id_str, std::string *json, bool *found)
        {
            *found = false;
            char *end = nullptr;
            unsigned long long id = std::strtoull(id_str.c_str(), &end, 10);
            if (end == id_str.c_str() || id == 0)
            {
                *json = "{\"error\":\"bad id\"}";
                return false;
            }
            std::string verdict, state;
            int status = 0;
            if (!submission_model_->GetState(static_cast<uint64_t>(id), &verdict, &status, &state))
            {
                *json = "{\"error\":\"not found\"}";
                return false;
            }
            *found = true;
            Json::Value v;
            v["submission_id"] = Json::UInt64(id);
            v["state"] = state;
            v["verdict"] = verdict;
            v["status"] = status;
            v["stdout"] = "";
            v["stderr"] = "";
            v["time"] = 0;
            v["memory"] = 0;
            if (state == "done")
            {
                // 判完了才去取大字段：pending 阶段每秒钟拉一次 MEDIUMTEXT 太浪费
                ns_submission_model::Submission s;
                if (submission_model_->GetById(static_cast<uint64_t>(id), &s))
                {
                    v["stdout"] = s.stdout_text;
                    v["stderr"] = s.stderr_text;
                    v["time"] = s.time_ms;
                    v["memory"] = s.memory_kb;
                }
                v["reason"] = VerdictReason(verdict);
            }
            else
            {
                v["reason"] = "判题中，请稍候…";
            }
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            *json = Json::writeString(builder, v);
            return true;
        }

        // 结果 JSON 里不存 reason（历史设计），轮询接口用它把结论翻译回一句话
        static std::string VerdictReason(const std::string &verdict)
        {
            if (verdict == "AC") return "答案正确";
            if (verdict == "WA") return "答案错误：部分测试用例未通过";
            if (verdict == "CE") return "编译错误";
            if (verdict == "TLE") return "超出时间限制";
            if (verdict == "MLE") return "超出内存限制";
            if (verdict == "RE") return "运行错误";
            return "判题服务内部错误";
        }


    private:
        ns_submission_model::SubmissionModel *submission_model_;
        ns_view::View *view_;
        std::function<bool()> async_enabled_;
    };
}
