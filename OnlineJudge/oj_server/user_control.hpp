#pragma once
// 用户系统业务层：注册 / 登录 / 注销 / 鉴权 / 登录限流
#include <iostream>
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <regex>
#include <cctype>
#include <ctime>
#include <jsoncpp/json/json.h>
#include "../comm/Log.hpp"
#include "../comm/Util.hpp"
#include "../comm/CryptoUtil.hpp"
#include "../comm/JwtUtil.hpp"
#include "user_model.hpp"

namespace ns_user_control
{
    using namespace ns_user_model;
    using namespace ns_crypto;
    using namespace ns_jwt;
    using namespace ns_log;
    using namespace ns_util;

    // TODO: 部署前务必换成一段足够长的随机字符串（泄露 = 任何人可伪造任意用户登录态）
    const std::string token_secret = "oJ_2026_Change_Me_To_A_Long_Random_String!";
    const long token_ttl = 2 * 60 * 60; // token 有效期 2 小时

    class UserControl
    {
    public:
        UserControl() {}

        // ==================== 注册 ====================
        void Register(const std::string &in_json, int *http_code, std::string *out_json)
        {
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("username") || !in.isMember("password"))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "参数缺失或格式错误", Json::Value());
                return;
            }
            std::string username = in["username"].asString();
            std::string password = in["password"].asString();
            std::string email = in.get("email", "").asString();

            if (!CheckUsername(username))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "用户名需为4~32位字母/数字/下划线", Json::Value());
                return;
            }
            if (!CheckPassword(password))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "密码需8~64位，且同时包含字母和数字", Json::Value());
                return;
            }

            User u;
            u.username = username;
            u.email = email;
            u.password_hash = CryptoUtil::HashPassword(password);
            if (u.password_hash.empty())
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }

            int ret = model_.Insert(u);
            if (ret == 1)
            {
                *http_code = 400;
                *out_json = MakeResp(1002, "用户名已被注册", Json::Value());
                return;
            }
            if (ret == -1)
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            *http_code = 200;
            *out_json = MakeResp(0, "注册成功", Json::Value());
        }

        // ==================== 登录 ====================
        void Login(const std::string &in_json, const std::string &client_ip,
                   int *http_code, std::string *out_json, std::string *set_cookie)
        {
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("username") || !in.isMember("password"))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "参数缺失或格式错误", Json::Value());
                return;
            }
            std::string username = in["username"].asString();
            std::string password = in["password"].asString();

            // 1. 限流：同一"用户名+IP"连续失败5次，锁10分钟
            std::string limit_key = username + "@" + client_ip;
            long long retry_after = 0;
            if (IsLocked(limit_key, &retry_after))
            {
                *http_code = 429;
                *out_json = MakeResp(1004, "失败次数过多，请" + std::to_string(retry_after) + "秒后再试", Json::Value());
                return;
            }

            // 2. 查用户
            User u;
            bool exists = model_.SelectByName(username, &u);
            if (!exists)
            {
                // 用户不存在也走一次完整哈希，让两种失败的耗时一致，防时序侧信道枚举用户名
                CryptoUtil::VerifyPassword(password, CryptoUtil::HashPassword(password));
                RecordFail(limit_key);
                *http_code = 401;
                *out_json = MakeResp(1003, "用户名或密码错误", Json::Value());
                return;
            }

            // 3. 校验密码（内部为常量时间比较）
            if (!CryptoUtil::VerifyPassword(password, u.password_hash))
            {
                RecordFail(limit_key);
                *http_code = 401;
                *out_json = MakeResp(1003, "用户名或密码错误", Json::Value());
                return;
            }

            // 4. 封禁检查
            if (u.status != 0)
            {
                *http_code = 403;
                *out_json = MakeResp(1005, "账号已被封禁，请联系管理员", Json::Value());
                return;
            }

            RecordSuccess(limit_key);

            // 5. 签发 JWT 写入 Cookie
            Json::Value payload;
            payload["sub"] = (Json::UInt64)u.id;
            payload["username"] = u.username;
            payload["role"] = u.role;
            payload["iat"] = (Json::Int64)time(nullptr);
            payload["exp"] = (Json::Int64)(time(nullptr) + token_ttl);
            payload["jti"] = CryptoUtil::RandomHex(8); // token 唯一 id，注销拉黑用
            std::string token = JwtUtil::Sign(payload, token_secret);

            // HttpOnly: JS 读不到，防 XSS 偷 token; SameSite=Lax: 防跨站 POST 的 CSRF
            *set_cookie = "oj_token=" + token +
                          "; Path=/; HttpOnly; SameSite=Lax; Max-Age=" + std::to_string(token_ttl);

            Json::Value data;
            data["id"] = (Json::UInt64)u.id;
            data["username"] = u.username;
            data["role"] = u.role;
            *http_code = 200;
            *out_json = MakeResp(0, "登录成功", data);
        }

        // ==================== 注销 ====================
        // 把当前 token 的 jti 拉黑到自然过期（内存黑名单），并返回"清 Cookie"头
        void Logout(const std::string &cookie_header, std::string *set_cookie)
        {
            std::string token;
            Json::Value payload;
            if (ParseToken(cookie_header, &token, &payload))
                Blacklist(payload["jti"].asString(), (time_t)payload["exp"].asInt64());
            *set_cookie = "oj_token=; Path=/; HttpOnly; SameSite=Lax; Max-Age=0";
        }

        // ==================== 鉴权 ====================
        // 从 Cookie 头解析并校验 token，成功返回 true 并填充 payload
        bool CheckToken(const std::string &cookie_header, Json::Value *payload)
        {
            std::string token;
            Json::Value p;
            if (!ParseToken(cookie_header, &token, &p))
                return false;
            if (IsBlacklisted(p["jti"].asString())) // 已注销的 token 立即失效
                return false;
            if (payload)
                *payload = p;
            return true;
        }

        // 按 id 取用户（给管理端鉴权用：角色/状态要现查库，不能信 JWT 里的旧快照）
        // === P9：管理端用户列表 / 改角色 / 改状态（纯透传，权限判断在 AdminControl 里）===
        bool ListUsers(const std::string &keyword, int status_filter, int page, int page_size,
                       std::vector<ns_user_model::UserRow> *out, int *total)
        {
            return model_.ListUsers(keyword, status_filter, page, page_size, out, total);
        }

        bool SetUserRole(uint64_t id, int role)
        {
            return model_.SetRole(id, role);
        }

        bool SetUserStatus(uint64_t id, int status)
        {
            return model_.SetStatus(id, status);
        }

        int CountActiveAdmins()
        {
            return model_.CountActiveAdmins();
        }

        bool GetUserById(uint64_t id, User *out)
        {
            return model_.SelectById(id, out);
        }

        // 统一响应格式: {"code":0, "msg":"ok", "data":{...}}，code=0 表示业务成功
        static std::string MakeResp(int code, const std::string &msg, const Json::Value &data)
        {
            Json::Value root;
            root["code"] = code;
            root["msg"] = msg;
            if (!data.isNull())
                root["data"] = data;
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            return Json::writeString(builder, root);
        }

    private:
        UserModel model_;

        // ---------- 登录失败限流（内存态，重启即清零；多实例部署时换 Redis） ----------
        struct FailItem
        {
            int count = 0;
            time_t lock_until = 0;
        };
        std::map<std::string, FailItem> fail_map_;
        std::mutex fail_mtx_;
        const int kMaxFail = 5;
        const int kLockSeconds = 600;

        bool IsLocked(const std::string &key, long long *retry_after)
        {
            std::lock_guard<std::mutex> lock(fail_mtx_);
            auto it = fail_map_.find(key);
            if (it == fail_map_.end())
                return false;
            time_t now = time(nullptr);
            if (it->second.lock_until > now)
            {
                *retry_after = (long long)(it->second.lock_until - now);
                return true;
            }
            return false;
        }
        void RecordFail(const std::string &key)
        {
            std::lock_guard<std::mutex> lock(fail_mtx_);
            FailItem &item = fail_map_[key];
            item.count++;
            if (item.count >= kMaxFail)
            {
                item.lock_until = time(nullptr) + kLockSeconds;
                item.count = 0; // 锁定期结束后重新计数
            }
        }
        void RecordSuccess(const std::string &key)
        {
            std::lock_guard<std::mutex> lock(fail_mtx_);
            fail_map_.erase(key);
        }

        // ---------- 注销黑名单 ----------
        std::map<std::string, time_t> blacklist_; // jti -> 过期时间
        std::mutex black_mtx_;

        void Blacklist(const std::string &jti, time_t expire_at)
        {
            if (jti.empty())
                return;
            std::lock_guard<std::mutex> lock(black_mtx_);
            blacklist_[jti] = expire_at;
            // 顺手清理已过期条目，防止 map 无限膨胀
            time_t now = time(nullptr);
            for (auto it = blacklist_.begin(); it != blacklist_.end();)
            {
                if (it->second <= now)
                    it = blacklist_.erase(it);
                else
                    ++it;
            }
        }
        bool IsBlacklisted(const std::string &jti)
        {
            if (jti.empty())
                return false;
            std::lock_guard<std::mutex> lock(black_mtx_);
            return blacklist_.count(jti) > 0;
        }

        // ---------- 工具 ----------
        bool ParseToken(const std::string &cookie_header, std::string *token, Json::Value *payload)
        {
            *token = GetCookieValue(cookie_header, "oj_token");
            if (token->empty())
                return false;
            return JwtUtil::Verify(*token, token_secret, payload);
        }

        // 从 "k1=v1; k2=v2" 形式的 Cookie 头里取指定 key 的值
        static std::string GetCookieValue(const std::string &cookie_header, const std::string &key)
        {
            std::vector<std::string> items;
            StringUtil::SplitString(cookie_header, &items, ";");
            for (auto &item : items)
            {
                std::vector<std::string> kv;
                StringUtil::SplitString(item, &kv, "=");
                if (kv.size() != 2) // JWT 的 base64url 里没有 '='，不会被切成3段
                    continue;
                std::string k = kv[0];
                size_t b = k.find_first_not_of(" ");
                size_t e = k.find_last_not_of(" ");
                if (b == std::string::npos)
                    continue;
                k = k.substr(b, e - b + 1);
                if (k == key)
                    return kv[1];
            }
            return "";
        }

        // 用户名：4~32 位字母/数字/下划线（正则白名单，防注入第一道闸）
        static bool CheckUsername(const std::string &s)
        {
            static std::regex re("^[A-Za-z0-9_]{4,32}$");
            return std::regex_match(s, re);
        }
        // 密码：8~64 位，同时含字母和数字
        static bool CheckPassword(const std::string &s)
        {
            if (s.size() < 8 || s.size() > 64)
                return false;
            bool has_letter = false, has_digit = false;
            for (char c : s)
            {
                if (std::isalpha((unsigned char)c)) has_letter = true;
                else if (std::isdigit((unsigned char)c)) has_digit = true;
            }
            return has_letter && has_digit;
        }
    };
}