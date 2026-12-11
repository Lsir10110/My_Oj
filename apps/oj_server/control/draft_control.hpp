#pragma once
// 草稿控制层（M4-4a）：鉴权、参数校验、大小/配额/限频，再落到 UserDraftModel。
//
// 约定：
//   * 身份只从 HttpOnly Cookie 的 JWT 取，接口层不接收 user_id，避免越权读写他人草稿；
//   * 未登录 401；封禁 403；题号非法/代码过大 400；保存过频 429；
//   * 响应统一 {"code":0,"msg":"ok","data":{...}}，code!=0 表示业务失败；
//   * 草稿正文不写日志，只记录"保存失败"等不含正文的错误。
#include <string>
#include <map>
#include <mutex>
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <jsoncpp/json/json.h>
#include "user_draft_model.hpp"
#include "user_control.hpp"
#include "../../../libs/common/Log.hpp"

namespace ns_draft_control
{
    using namespace ns_user_draft_model;

    class DraftControl
    {
    public:
        static const int kMaxDraftBytes = 64 * 1024;   // 单份草稿上限
        static const int kMaxDraftsPerUser = 200;      // 单用户草稿份数上限
        static const int kSaveIntervalSec = 1;         // 同一用户+题的保存间隔

        explicit DraftControl(ns_user_control::UserControl *user_ctrl) : user_ctrl_(user_ctrl) {}

        // GET /api/draft/{number}
        void GetDraft(const std::string &cookie, const std::string &number_str,
                      std::string *json, int *http_code)
        {
            ns_user_model::User u;
            if (!LoadUser(cookie, &u, http_code, json))
                return;
            int number = 0;
            if (!ParseNumber(number_str, &number))
            {
                *http_code = 400;
                *json = ns_user_control::UserControl::MakeResp(
                    1001, "题号格式不正确", Json::Value());
                return;
            }
            Draft d;
            if (!model_.Get(u.id, number, &d))
            {
                *http_code = 500;
                *json = ns_user_control::UserControl::MakeResp(
                    5000, "读取草稿失败，请稍后重试", Json::Value());
                return;
            }
            Json::Value data;
            data["exists"] = d.exists;
            data["number"] = number;
            if (d.exists)
            {
                data["code"] = d.code;
                data["updated_at"] = d.updated_at;
            }
            *http_code = 200;
            *json = ns_user_control::UserControl::MakeResp(0, "ok", data);
        }

        // POST /api/draft/{number}，请求体 {"code":"..."}
        void SaveDraft(const std::string &cookie, const std::string &number_str,
                       const std::string &body, std::string *json, int *http_code)
        {
            ns_user_model::User u;
            if (!LoadUser(cookie, &u, http_code, json))
                return;
            int number = 0;
            if (!ParseNumber(number_str, &number))
            {
                *http_code = 400;
                *json = ns_user_control::UserControl::MakeResp(
                    1001, "题号格式不正确", Json::Value());
                return;
            }
            // 先卡请求体，避免超大 JSON 进入解析器；正常草稿 ≤64KB，留一点 JSON 包装余量。
            if (body.size() > static_cast<size_t>(kMaxDraftBytes) + 4096)
            {
                *http_code = 400;
                *json = ns_user_control::UserControl::MakeResp(
                    1002, "草稿不能超过 64KB", Json::Value());
                return;
            }
            Json::Value req;
            Json::Reader reader;
            if (!reader.parse(body, req) || !req.isObject() || !req["code"].isString())
            {
                *http_code = 400;
                *json = ns_user_control::UserControl::MakeResp(
                    1003, "请求格式错误，需要 JSON：{\"code\":\"...\"}", Json::Value());
                return;
            }
            const std::string code = req["code"].asString();
            if (code.size() > static_cast<size_t>(kMaxDraftBytes))
            {
                *http_code = 400;
                *json = ns_user_control::UserControl::MakeResp(
                    1002, "草稿不能超过 64KB", Json::Value());
                return;
            }
            bool question_exists = false;
            if (!model_.ProblemExists(number, &question_exists))
            {
                *http_code = 500;
                *json = ns_user_control::UserControl::MakeResp(
                    5000, "题目校验失败，请稍后重试", Json::Value());
                return;
            }
            if (!question_exists)
            {
                *http_code = 404;
                *json = ns_user_control::UserControl::MakeResp(
                    1004, "题目不存在", Json::Value());
                return;
            }
            if (!CheckRate(u.id, number))
            {
                *http_code = 429;
                *json = ns_user_control::UserControl::MakeResp(
                    4290, "保存太频繁了，请稍后再试", Json::Value());
                return;
            }
            // 配额：已存在的草稿覆盖不受份数限制；新题草稿受上限约束。
            int count = 0;
            if (!model_.CountByUser(u.id, &count))
            {
                *http_code = 500;
                *json = ns_user_control::UserControl::MakeResp(
                    5000, "统计草稿数量失败，请稍后重试", Json::Value());
                return;
            }
            if (count >= kMaxDraftsPerUser)
            {
                Draft old;
                bool existed = model_.Get(u.id, number, &old) && old.exists;
                if (!model_.Get(u.id, number, &old) && !existed)
                {
                    *http_code = 500;
                    *json = ns_user_control::UserControl::MakeResp(
                        5000, "读取草稿失败，请稍后重试", Json::Value());
                    return;
                }
                if (!old.exists)
                {
                    *http_code = 400;
                    *json = ns_user_control::UserControl::MakeResp(
                        1005, "草稿数量已达上限（200 份），请先清理旧草稿", Json::Value());
                    return;
                }
            }
            std::string updated_at;
            if (!model_.Save(u.id, number, code, &updated_at))
            {
                *http_code = 500;
                *json = ns_user_control::UserControl::MakeResp(
                    5000, "保存草稿失败，请稍后重试", Json::Value());
                return;
            }
            Json::Value data;
            data["number"] = number;
            data["saved_at"] = updated_at;
            data["bytes"] = static_cast<Json::UInt64>(code.size());
            *http_code = 200;
            *json = ns_user_control::UserControl::MakeResp(0, "ok", data);
        }

        // DELETE /api/draft/{number}
        void DeleteDraft(const std::string &cookie, const std::string &number_str,
                         std::string *json, int *http_code)
        {
            ns_user_model::User u;
            if (!LoadUser(cookie, &u, http_code, json))
                return;
            int number = 0;
            if (!ParseNumber(number_str, &number))
            {
                *http_code = 400;
                *json = ns_user_control::UserControl::MakeResp(
                    1001, "题号格式不正确", Json::Value());
                return;
            }
            if (!model_.Delete(u.id, number))
            {
                *http_code = 500;
                *json = ns_user_control::UserControl::MakeResp(
                    5000, "删除草稿失败，请稍后重试", Json::Value());
                return;
            }
            *http_code = 200;
            *json = ns_user_control::UserControl::MakeResp(0, "ok", Json::Value());
        }

    private:
        // 登录 + 未封禁；错误信息直接写入 json/http_code。
        bool LoadUser(const std::string &cookie, ns_user_model::User *u,
                      int *http_code, std::string *json)
        {
            Json::Value payload;
            if (cookie.empty() || user_ctrl_ == nullptr ||
                !user_ctrl_->CheckToken(cookie, &payload, false))
            {
                *http_code = 401;
                *json = ns_user_control::UserControl::MakeResp(
                    4001, "请先登录后再使用草稿", Json::Value());
                return false;
            }
            uint64_t uid = static_cast<uint64_t>(payload["sub"].asUInt64());
            if (!user_ctrl_->GetUserById(uid, u))
            {
                *http_code = 401;
                *json = ns_user_control::UserControl::MakeResp(
                    4001, "登录状态已失效，请重新登录", Json::Value());
                return false;
            }
            if (u->status != 0)
            {
                *http_code = 403;
                *json = ns_user_control::UserControl::MakeResp(
                    4003, "账号已被封禁", Json::Value());
                return false;
            }
            return true;
        }

        // 只接受纯数字题号（1..8 位，>0），避免 "12abc" 之类的歧义。
        bool ParseNumber(const std::string &s, int *number)
        {
            if (s.empty() || s.size() > 8)
                return false;
            for (char c : s)
                if (c < '0' || c > '9')
                    return false;
            errno = 0;
            long v = std::strtol(s.c_str(), nullptr, 10);
            if (errno != 0 || v <= 0 || v > 99999999)
                return false;
            *number = static_cast<int>(v);
            return true;
        }

        bool CheckRate(uint64_t user_id, int number)
        {
            std::lock_guard<std::mutex> lock(rate_mtx_);
            const std::string key = std::to_string(user_id) + ":" + std::to_string(number);
            const std::time_t now = std::time(nullptr);
            auto it = last_save_.find(key);
            if (it != last_save_.end() && now - it->second < kSaveIntervalSec)
                return false;
            last_save_[key] = now;
            // 简单清理，避免长期运行后 map 无限增长（只保留最近 120 秒内活跃的 key）
            if (last_save_.size() > 4096)
            {
                for (auto i = last_save_.begin(); i != last_save_.end();)
                {
                    if (now - i->second > 120)
                        i = last_save_.erase(i);
                    else
                        ++i;
                }
            }
            return true;
        }

        ns_user_control::UserControl *user_ctrl_ = nullptr;
        ns_user_draft_model::UserDraftModel model_;
        std::mutex rate_mtx_;
        std::map<std::string, std::time_t> last_save_;
    };
} // namespace ns_draft_control
