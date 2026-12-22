#pragma once
// 用户系统业务层：注册 / 登录 / 注销 / 鉴权 / 登录限流
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <regex>
#include <cctype>
#include <ctime>
#include <jsoncpp/json/json.h>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/Util.hpp"
#include "../../../libs/common/CryptoUtil.hpp"
#include "../../../libs/common/JwtUtil.hpp"
#include "user_model.hpp"
#include "mail_sender.hpp"
#include "email_model.hpp"
#include "mail_queue.hpp"

namespace ns_user_control
{
    using namespace ns_user_model;
    using namespace ns_crypto;
    using namespace ns_jwt;
    using namespace ns_log;
    using namespace ns_util;

    const long token_ttl = 2 * 60 * 60; // token 有效期 2 小时

    // JWT 签名密钥不再硬编码：泄露源码等于泄露密钥，任何人都能伪造任意用户。
    // 读取顺序：OJ_JWT_SECRET 环境变量 → OJ_JWT_CONF 指定的文件 → conf/jwt.conf。
    // 缺失、长度不足 32 字节、或仍是模板占位符时直接拒绝启动，避免"悄悄用默认值跑起来"。
    // 模板占位符恰好超过 32 字节，单靠长度校验拦不住，必须显式比对。
    const char *const kJwtPlaceholderSecret = "CHANGE_ME_TO_A_LONG_RANDOM_STRING";

    inline void RejectPlaceholderJwtSecret(const std::string &secret, const std::string &source)
    {
        if (secret != kJwtPlaceholderSecret)
            return;
        LOG(FATAL) << "JWT 密钥仍是模板占位符：" << source
                   << "（请运行 scripts/tools/gen_jwt_conf.sh 生成随机密钥，或改用 OJ_JWT_SECRET）\n";
        exit(1);
    }

    inline std::string LoadTokenSecret()
    {
        const char *env = getenv("OJ_JWT_SECRET");
        if (env != nullptr && *env != '\0')
        {
            std::string s(env);
            if (s.size() >= 32)
            {
                RejectPlaceholderJwtSecret(s, "OJ_JWT_SECRET");
                return s;
            }
            LOG(FATAL) << "OJ_JWT_SECRET 太短（至少 32 字节）\n";
            exit(1);
        }

        const char *conf_env = getenv("OJ_JWT_CONF");
        const std::string path = (conf_env != nullptr && *conf_env != '\0') ? conf_env : "conf/jwt.conf";
        std::string content;
        if (!ns_util::FileUtil::ReadFile(path, &content, true))
        {
            LOG(FATAL) << "读取 JWT 配置失败：" << path
                       << "（可运行 scripts/tools/gen_jwt_conf.sh 生成，或改用 OJ_JWT_SECRET）\n";
            exit(1);
        }
        std::istringstream in(content);
        std::string line;
        while (std::getline(in, line))
        {
            const size_t hash = line.find('#');
            if (hash != std::string::npos)
                line.erase(hash);
            const size_t eq = line.find('=');
            if (eq == std::string::npos)
                continue;
            std::string key = line.substr(0, eq);
            std::string val = line.substr(eq + 1);
            const char *ws = " \t\r\n";
            const size_t b = key.find_first_not_of(ws);
            if (b == std::string::npos)
                continue;
            key = key.substr(b, key.find_last_not_of(ws) - b + 1);
            const size_t vb = val.find_first_not_of(ws);
            if (vb == std::string::npos)
                continue;
            val = val.substr(vb, val.find_last_not_of(ws) - vb + 1);
            if (!val.empty() && (val.front() == '"' || val.front() == '\''))
                val = val.substr(1, val.size() - 2);
            if (key != "secret")
                continue;
            if (val.size() < 32)
            {
                LOG(FATAL) << "JWT 密钥太短（至少 32 字节）：" << path << "\n";
                exit(1);
            }
            RejectPlaceholderJwtSecret(val, path);
            return val;
        }
        LOG(FATAL) << "JWT 配置缺少 secret：" << path << "\n";
        exit(1);
    }

    struct MailInfo
    {
        std::string backend;
        std::string url;
        std::string from;
        std::string base_url;
        ns_mail::MailQueueStats queue;
    };

    class UserControl
    {
    public:
        UserControl() : token_secret_(LoadTokenSecret()), mail_queue_(&mail_)
        {
            mail_queue_.Start();
        }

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
            std::string email = NormalizeEmail(in.get("email", "").asString());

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
            if (!CheckEmail(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "请填写有效的邮箱地址（不超过128字符，需包含一个 @）", Json::Value());
                return;
            }

            // 验证码必须正确才建账号：不产生"半成品待验证账号"
            std::string code = in.get("code", "").asString();
            if (!IsSixDigits(code))
            {
                *http_code = 400;
                *out_json = MakeResp(1009, "请填写邮箱收到的 6 位验证码", Json::Value());
                return;
            }
            if (email_model_.VerifyCode(email, CodeHash(email, code)) != 1)
            {
                *http_code = 400;
                *out_json = MakeResp(1009, "验证码无效或已过期，请重新获取", Json::Value());
                return;
            }

            std::string password_hash = CryptoUtil::HashPassword(password);
            if (password_hash.empty())
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }

            // 邮箱刚刚由验证码证明过，直接以 verified=1 建身份，注册完即可提交
            uint64_t new_user_id = 0;
            int ret = model_.Register(username, password_hash, email, &new_user_id, 1);
            if (ret == 1)
            {
                *http_code = 400;
                *out_json = MakeResp(1002, "用户名已被注册", Json::Value());
                return;
            }
            if (ret == 2)
            {
                *http_code = 400;
                *out_json = MakeResp(1006, "邮箱已被注册", Json::Value());
                return;
            }
            if (ret == -1)
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            *http_code = 200;
            Json::Value data;
            data["email"] = email;
            data["verified"] = 1;
            (void)new_user_id;
            *out_json = MakeResp(0, "注册成功，请登录", data);
        }

        // ==================== 登录 ====================
        void Login(const std::string &in_json, const std::string &client_ip,
                   int *http_code, std::string *out_json, std::string *set_cookie)
        {
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("password") ||
                (!in.isMember("username") && !in.isMember("account")))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "参数缺失或格式错误", Json::Value());
                return;
            }
            // 账号可以是用户名，也可以是邮箱（含 @ 即按邮箱查）；兼容旧前端字段名 username
            std::string account = Trim(in.isMember("account") ? in["account"].asString()
                                                            : in["username"].asString());
            std::string password = in["password"].asString();

            // 账号 = 用户名或邮箱。长度在入口拦截，避免超长输入进入 SQL/哈希。
            if (account.size() > 254 || password.size() > 128)
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "账号或密码过长", Json::Value());
                return;
            }

            // 1. 限流：同一"账号+IP"连续失败5次，锁10分钟（邮箱撞完再用用户名也绕不过去）
            std::string limit_key = LowerAscii(account) + "@" + client_ip;
            long long retry_after = 0;
            if (IsLocked(limit_key, &retry_after))
            {
                *http_code = 429;
                *out_json = MakeResp(1004, "失败次数过多，请" + std::to_string(retry_after) + "秒后再试", Json::Value());
                return;
            }

            // 2. 查用户（用户名或邮箱）
            User u;
            bool exists = model_.SelectByAccount(account, &u);
            if (!exists)
            {
                // 用户不存在也走一次完整 PBKDF2，让两种失败的耗时一致，防时序侧信道枚举用户名。
                // dummy 哈希只算一次，避免每次失败都重新生成盐+哈希（两倍开销）。
                static const std::string dummy_hash = CryptoUtil::HashPassword(CryptoUtil::RandomHex(16));
                CryptoUtil::VerifyPassword(password, dummy_hash);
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
            payload["tv"] = u.token_version;           // 改密/重置后 +1，旧 token 立即失效
            std::string token = JwtUtil::Sign(payload, token_secret_);

            // HttpOnly: JS 读不到，防 XSS 偷 token; SameSite=Lax: 防跨站 POST 的 CSRF
            *set_cookie = "oj_token=" + token +
                          "; Path=/; HttpOnly; SameSite=Lax; Max-Age=" + std::to_string(token_ttl);

            Json::Value data;
            data["id"] = (Json::UInt64)u.id;
            data["username"] = u.username;
            data["role"] = u.role;
            data["verified"] = u.verified;
            *http_code = 200;
            *out_json = MakeResp(0, "登录成功", data);
        }

        // ==================== E2：找回密码 / 修改密码 ====================
        // 发重置验证码。邮箱不存在时也返回同样的 200 与话术，避免被拿来枚举注册邮箱。
        void SendResetCode(const std::string &in_json, const std::string &client_ip,
                           int *http_code, std::string *out_json)
        {
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("email"))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "请填写邮箱", Json::Value());
                return;
            }
            std::string email = NormalizeEmail(in["email"].asString());
            if (!CheckEmail(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "邮箱格式不正确", Json::Value());
                return;
            }

            const std::string ok_msg = "如果该邮箱已注册，验证码会发送到邮箱";
            // IP 配额对"存在/不存在"都生效，避免用配额差异反推邮箱是否注册
            if (email_model_.CountByIp(client_ip, 3600, "reset") >= 20)
            {
                *http_code = 429;
                *out_json = MakeResp(1008, "发送次数已达上限，请稍后再试", Json::Value());
                return;
            }

            User u;
            if (!model_.SelectByEmail(email, &u))
            {
                *http_code = 200;
                *out_json = MakeResp(0, ok_msg, Json::Value());
                return;
            }
            if (email_model_.CountByEmail(email, 60, true, "reset") > 0)
            {
                *http_code = 429;
                *out_json = MakeResp(1007, "发送太频繁了，请 60 秒后再试", Json::Value());
                return;
            }
            if (email_model_.CountByEmail(email, 86400, false, "reset") >= 10)
            {
                *http_code = 429;
                *out_json = MakeResp(1008, "发送次数已达上限，请明天再试", Json::Value());
                return;
            }

            std::string code = SixDigitCode();
            std::string err;
            if (!email_model_.InsertCode(email, CodeHash(email, code), client_ip, 600, &err, "reset"))
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            std::string body = "你好：\n\n你正在重置 OnlineJudge 的登录密码，本次验证码是：" + code +
                               "\n\n10 分钟内有效，只能使用一次。不是本人操作请忽略这封邮件。\n";
            if (!DeliverEmail(email, "【OnlineJudge】重置密码验证码", body, &err))
            {
                // 不 InvalidateEmail：后台队列还会重试，保留这次验证码；用户重新获取会作废旧码
                LOG(ERROR) << "发送重置验证码失败，已加入重试队列: " << err << "\n";
                *http_code = 502;
                *out_json = MakeResp(5001, "验证码邮件暂时没发出去，系统已加入后台重试；如仍未收到请稍后重新获取", Json::Value());
                return;
            }
            LOG(INFO) << "重置密码验证码已发送: " << email << "\n";
            Json::Value data;
            data["expire_sec"] = 600;
            *http_code = 200;
            *out_json = MakeResp(0, ok_msg, data);
        }

        // 邮箱验证码重置密码：成功即 token_version+1，所有旧会话立即失效
        void ResetPassword(const std::string &in_json, int *http_code, std::string *out_json)
        {
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("email") ||
                !in.isMember("code") || !in.isMember("password"))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "参数缺失或格式错误", Json::Value());
                return;
            }
            std::string email = NormalizeEmail(in["email"].asString());
            std::string code = Trim(in["code"].asString());
            std::string password = in["password"].asString();
            if (!CheckEmail(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "邮箱格式不正确", Json::Value());
                return;
            }
            if (!IsSixDigits(code))
            {
                *http_code = 400;
                *out_json = MakeResp(1009, "请填写邮箱收到的 6 位验证码", Json::Value());
                return;
            }
            if (!CheckPassword(password))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "密码需8~64位，且同时包含字母和数字", Json::Value());
                return;
            }
            if (email_model_.VerifyCode(email, CodeHash(email, code), "reset") != 1)
            {
                *http_code = 400;
                *out_json = MakeResp(1009, "验证码无效或已过期，请重新获取", Json::Value());
                return;
            }
            User u;
            if (!model_.SelectByEmail(email, &u))
            {
                *http_code = 400;
                *out_json = MakeResp(1009, "验证码无效或已过期，请重新获取", Json::Value());
                return;
            }
            if (!model_.SetPassword(u.id, CryptoUtil::HashPassword(password)))
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            model_.BumpTokenVersion(u.id);
            email_model_.InvalidateEmail(email, "reset");
            LOG(INFO) << "密码已重置: " << u.username << "\n";
            *http_code = 200;
            *out_json = MakeResp(0, "密码已重置，请用新密码登录", Json::Value());
        }

        // 登录态改密：校验旧密码 -> 写新密码 -> token_version+1 -> 立即签发新 token（不踢自己）
        void ChangePassword(const std::string &cookie_header, const std::string &in_json,
                            int *http_code, std::string *out_json, std::string *set_cookie)
        {
            Json::Value payload;
            if (!CheckToken(cookie_header, &payload))
            {
                *http_code = 401;
                *out_json = MakeResp(4001, "未登录", Json::Value());
                return;
            }
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("old_password") ||
                !in.isMember("new_password"))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "参数缺失或格式错误", Json::Value());
                return;
            }
            std::string old_password = in["old_password"].asString();
            std::string new_password = in["new_password"].asString();
            uint64_t user_id = static_cast<uint64_t>(payload["sub"].asInt64());
            User u;
            if (!model_.SelectById(user_id, &u))
            {
                *http_code = 401;
                *out_json = MakeResp(4001, "账号不存在", Json::Value());
                return;
            }
            if (!CryptoUtil::VerifyPassword(old_password, u.password_hash))
            {
                *http_code = 400;
                *out_json = MakeResp(1003, "旧密码不正确", Json::Value());
                return;
            }
            if (!CheckPassword(new_password))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "密码需8~64位，且同时包含字母和数字", Json::Value());
                return;
            }
            if (CryptoUtil::VerifyPassword(new_password, u.password_hash))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "新密码不能与旧密码相同", Json::Value());
                return;
            }
            if (!model_.SetPassword(u.id, CryptoUtil::HashPassword(new_password)))
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            model_.BumpTokenVersion(u.id);
            {
                std::string err;
                if (!model_.RevokeToken(payload["jti"].asString(),
                                        (long long)payload["exp"].asInt64(), &err))
                    LOG(ERROR) << "改密后写入登出黑名单失败: " << err << "\n";
            }

            User fresh;
            if (!model_.SelectById(u.id, &fresh))
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            *set_cookie = SessionCookie(IssueToken(fresh));
            LOG(INFO) << "用户修改了密码: " << u.username << "\n";
            *http_code = 200;
            *out_json = MakeResp(0, "密码已修改", Json::Value());
        }

        // ==================== 换绑邮箱（C-2） ====================
        // 给"待绑定"的新邮箱发 6 位验证码。登录即可调用，不需要先验证旧邮箱。
        void SendBindCode(const std::string &cookie_header, const std::string &in_json,
                          const std::string &client_ip, int *http_code, std::string *out_json)
        {
            Json::Value payload;
            if (!CheckToken(cookie_header, &payload))
            {
                *http_code = 401;
                *out_json = MakeResp(4001, "未登录", Json::Value());
                return;
            }
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("email"))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "请填写新邮箱", Json::Value());
                return;
            }
            std::string email = NormalizeEmail(in["email"].asString());
            if (!CheckEmail(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "邮箱格式不正确", Json::Value());
                return;
            }
            uint64_t user_id = static_cast<uint64_t>(payload["sub"].asInt64());
            User u;
            if (!model_.SelectById(user_id, &u))
            {
                *http_code = 401;
                *out_json = MakeResp(4001, "账号不存在", Json::Value());
                return;
            }
            if (!u.email.empty() && LowerAscii(email) == LowerAscii(u.email))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "新邮箱与当前邮箱相同", Json::Value());
                return;
            }
            if (model_.EmailExists(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1006, "该邮箱已被其他账号使用", Json::Value());
                return;
            }
            if (email_model_.CountByIp(client_ip, 3600, "bind") >= 20 ||
                email_model_.CountByEmail(email, 86400, false, "bind") >= 10)
            {
                *http_code = 429;
                *out_json = MakeResp(1008, "发送次数已达上限，请稍后再试", Json::Value());
                return;
            }
            if (email_model_.CountByEmail(email, 60, true, "bind") > 0)
            {
                *http_code = 429;
                *out_json = MakeResp(1007, "发送太频繁了，请 60 秒后再试", Json::Value());
                return;
            }

            std::string code = SixDigitCode();
            std::string err;
            if (!email_model_.InsertCode(email, CodeHash(email, code), client_ip, 600, &err, "bind"))
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            std::string body = "你好：\n\n你正在为 OnlineJudge 账号换绑邮箱，本次验证码是：" + code +
                               "\n\n10 分钟内有效，只能使用一次。不是本人操作请忽略这封邮件。\n";
            if (!DeliverEmail(email, "【OnlineJudge】换绑邮箱验证码", body, &err))
            {
                LOG(ERROR) << "发送换绑验证码失败，已加入重试队列: " << err << "\n";
                *http_code = 502;
                *out_json = MakeResp(5001, "验证码邮件暂时没发出去，系统已加入后台重试；如仍未收到请稍后重新获取", Json::Value());
                return;
            }
            LOG(INFO) << "换绑邮箱验证码已发送: " << email << " (user_id=" << user_id << ")\n";
            Json::Value data;
            data["expire_sec"] = 600;
            *http_code = 200;
            *out_json = MakeResp(0, "验证码已发送，请查收新邮箱", data);
        }

        // 校验新邮箱验证码 + 当前密码后换绑；旧邮箱随即失效。
        void ChangeEmail(const std::string &cookie_header, const std::string &in_json,
                         int *http_code, std::string *out_json)
        {
            Json::Value payload;
            if (!CheckToken(cookie_header, &payload))
            {
                *http_code = 401;
                *out_json = MakeResp(4001, "未登录", Json::Value());
                return;
            }
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("email") || !in.isMember("code") ||
                !in.isMember("password"))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "参数缺失或格式错误", Json::Value());
                return;
            }
            std::string email = NormalizeEmail(in["email"].asString());
            std::string code = in["code"].asString();
            std::string password = in["password"].asString();
            if (!CheckEmail(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "邮箱格式不正确", Json::Value());
                return;
            }
            uint64_t user_id = static_cast<uint64_t>(payload["sub"].asInt64());
            User u;
            if (!model_.SelectById(user_id, &u))
            {
                *http_code = 401;
                *out_json = MakeResp(4001, "账号不存在", Json::Value());
                return;
            }
            if (!CryptoUtil::VerifyPassword(password, u.password_hash))
            {
                *http_code = 400;
                *out_json = MakeResp(1003, "当前密码不正确", Json::Value());
                return;
            }
            if (!u.email.empty() && LowerAscii(email) == LowerAscii(u.email))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "新邮箱与当前邮箱相同", Json::Value());
                return;
            }
            if (email_model_.VerifyCode(email, CodeHash(email, code), "bind") != 1)
            {
                *http_code = 400;
                *out_json = MakeResp(1009, "验证码错误或已过期", Json::Value());
                return;
            }
            if (model_.EmailExists(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1006, "该邮箱已被其他账号使用", Json::Value());
                return;
            }
            std::string err;
            if (!model_.ReplacePrimaryEmail(user_id, email, &err))
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            LOG(INFO) << "用户换绑邮箱: " << u.username << " -> " << email << "\n";
            *http_code = 200;
            *out_json = MakeResp(0, "邮箱已更新", Json::Value());
        }

        // ==================== 注销 ====================
        // 把当前 token 的 jti 拉黑到自然过期（内存黑名单），并返回"清 Cookie"头
        void Logout(const std::string &cookie_header, std::string *set_cookie)
        {
            std::string token;
            Json::Value payload;
            if (ParseToken(cookie_header, &token, &payload))
            {
                std::string err;
                if (!model_.RevokeToken(payload["jti"].asString(),
                                        (long long)payload["exp"].asInt64(), &err))
                    LOG(ERROR) << "登出黑名单写入失败: " << err << "\n";
            }
            *set_cookie = "oj_token=; Path=/; HttpOnly; SameSite=Lax; Max-Age=0";
        }

        // ==================== 鉴权 ====================
        // 从 Cookie 头解析并校验 token，成功返回 true 并填充 payload
        bool CheckToken(const std::string &cookie_header, Json::Value *payload, bool check_status = true)
        {
            std::string token;
            Json::Value p;
            if (!ParseToken(cookie_header, &token, &p))
                return false;
            if (model_.IsTokenRevoked(p["jti"].asString())) // 已注销的 token 立即失效
                return false;
            // 改密/重置密码会让 token_version+1：旧 token 里的 tv 对不上，立刻失效
            User u;
            if (!model_.SelectById((uint64_t)p["sub"].asInt64(), &u))
                return false;
            if (check_status && u.status != 0) // 封禁立即生效，不必等 token 过期
                return false;
            if (p.get("tv", 0).asInt() != u.token_version)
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

        // 管理员强制下线：token_version +1，该用户已签发的 JWT 立即失效（当前登录态下次请求即 401）
        bool BumpTokenVersion(uint64_t id)
        {
            return model_.BumpTokenVersion(id);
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

        // ==================== 邮箱验证 ====================
        // 提交闸门：已绑定邮箱但未验证的账号不能提交。存量账号（email 为空）与管理员豁免，
        // 否则上线这一刻会把现有账号全部锁死；新注册账号必有邮箱，所以没有绕过口子。
        static bool CanSubmit(const ns_user_model::User &u)
        {
            return u.email.empty() || u.verified != 0 || u.role == 1;
        }

        // ==================== 注册验证码（6 位，绑定邮箱） ====================
        void SendRegisterCode(const std::string &in_json, const std::string &client_ip,
                              int *http_code, std::string *out_json)
        {
            Json::Value in;
            Json::Reader reader;
            if (!reader.parse(in_json, in) || !in.isMember("email"))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "请填写邮箱", Json::Value());
                return;
            }
            std::string email = NormalizeEmail(in["email"].asString());
            if (!CheckEmail(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "邮箱格式不正确", Json::Value());
                return;
            }
            if (model_.EmailExists(email))
            {
                *http_code = 400;
                *out_json = MakeResp(1006, "该邮箱已被注册", Json::Value());
                return;
            }
            // 冷却 60s，单邮箱 10 封/天，单 IP 20 封/小时（按库统计，重启也有效）
            if (email_model_.CountByEmail(email, 60, true) > 0)
            {
                *http_code = 429;
                *out_json = MakeResp(1007, "发送太频繁了，请 60 秒后再试", Json::Value());
                return;
            }
            if (email_model_.CountByEmail(email, 86400) >= 10 ||
                email_model_.CountByIp(client_ip, 3600) >= 20)
            {
                *http_code = 429;
                *out_json = MakeResp(1008, "发送次数已达上限，请明天再试", Json::Value());
                return;
            }

            std::string code = SixDigitCode();
            std::string err;
            if (!email_model_.InsertCode(email, CodeHash(email, code), client_ip, 600, &err))
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "服务器内部错误", Json::Value());
                return;
            }
            std::string body = "你好：\n\n你正在注册 OnlineJudge，本次验证码是：" + code +
                               "\n\n10 分钟内有效，请勿转发给他人。如果不是你本人操作，请忽略这封邮件。\n";
            if (!DeliverEmail(email, "【OnlineJudge】注册验证码", body, &err))
            {
                // 不 InvalidateEmail：后台队列会重试这封信，验证码仍然可用
                LOG(ERROR) << "发送注册验证码失败，已加入重试队列: " << err << "\n";
                *http_code = 502;
                *out_json = MakeResp(5001, "验证码邮件暂时没发出去，系统已加入后台重试；如仍未收到请稍后重新获取", Json::Value());
                return;
            }
            LOG(INFO) << "注册验证码已发送: " << email << "\n";
            Json::Value data;
            data["expire_sec"] = 600;
            *http_code = 200;
            *out_json = MakeResp(0, "验证码已发送，请查收邮箱", data);
        }

        static bool IsSixDigits(const std::string &s)
        {
            if (s.size() != 6)
                return false;
            for (char c : s)
                if (c < '0' || c > '9')
                    return false;
            return true;
        }

        // 6 位数字：取 4 字节随机数的低 1000000 区间，避免 rand() 的可预测性
        static std::string SixDigitCode()
        {
            std::string hex = CryptoUtil::RandomHex(4);
            unsigned long v = hex.empty() ? 0 : std::strtoul(hex.c_str(), nullptr, 16);
            v %= 1000000UL;
            std::string s = std::to_string(v);
            return std::string(6 - s.size(), '0') + s;
        }

        // 码不落库明文：HASH(pepper | email | code)，pepper 可用 OJ_MAIL_PEPPER 覆盖
        static std::string CodeHash(const std::string &email, const std::string &code)
        {
            const char *pepper_env = getenv("OJ_MAIL_PEPPER");
            std::string pepper = (pepper_env && *pepper_env) ? pepper_env : "oj-default-mail-pepper";
            return CryptoUtil::Sha256Hex(pepper + "|" + email + "|" + code);
        }

        // 生成令牌 -> 入库（只存 sha256）-> 发信
        bool SendVerifyMail(uint64_t user_id, const std::string &email, std::string *err)
        {
            std::string token = CryptoUtil::RandomHex(32);
            if (token.empty())
            {
                *err = "随机数生成失败";
                return false;
            }
            if (!email_model_.Insert(user_id, email, CryptoUtil::Sha256Hex(token), "verify",
                                     24 * 3600, err))
                return false;
            std::string link = mail_.Config().base_url + "/verify-email?token=" + token;
            std::string body = "你好：\n\n请点击下面的链接完成邮箱验证（24 小时内有效）：\n" +
                               link + "\n\n如果不是你本人注册，请忽略这封邮件。\n";
            return DeliverEmail(email, "【OnlineJudge】请验证你的邮箱", body, err);
        }

        // GET /verify-email?token=...
        void VerifyEmail(const std::string &token, int *http_code, std::string *html)
        {
            if (token.size() != 64)
            {
                *http_code = 400;
                *html = MailResultPage("验证失败", "链接不完整或已失效，请回到站点重新发送验证邮件。", false);
                return;
            }
            uint64_t user_id = 0;
            std::string email;
            if (!email_model_.Consume(CryptoUtil::Sha256Hex(token), "verify", &user_id, &email))
            {
                *http_code = 400;
                *html = MailResultPage("验证失败", "这个验证链接已经使用过或已过期（有效期 24 小时）。", false);
                return;
            }
            if (!model_.SetIdentityVerified(user_id))
            {
                *http_code = 500;
                *html = MailResultPage("验证失败", "服务器内部错误，请稍后重试。", false);
                return;
            }
            LOG(INFO) << "邮箱验证成功: user_id=" << user_id << " email=" << email << "\n";
            *http_code = 200;
            *html = MailResultPage("验证成功", "邮箱已验证，现在可以回去提交代码了。", true);
        }

        // POST /resend-verify（登录用户，60 秒冷却）
        void ResendVerify(const std::string &cookie_header, int *http_code, std::string *out_json)
        {
            Json::Value payload;
            if (!CheckToken(cookie_header, &payload))
            {
                *http_code = 401;
                *out_json = MakeResp(4001, "未登录", Json::Value());
                return;
            }
            uint64_t user_id = static_cast<uint64_t>(payload["sub"].asInt64());
            ns_user_model::User u;
            if (!model_.SelectById(user_id, &u))
            {
                *http_code = 401;
                *out_json = MakeResp(4001, "账号不存在", Json::Value());
                return;
            }
            if (u.email.empty())
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "该账号没有绑定邮箱", Json::Value());
                return;
            }
            if (u.verified != 0)
            {
                *http_code = 400;
                *out_json = MakeResp(1001, "邮箱已经验证过了", Json::Value());
                return;
            }
            long long recent = email_model_.RecentCount(user_id, "verify", 60);
            if (recent > 0)
            {
                *http_code = 429;
                *out_json = MakeResp(1007, "发送太频繁了，请 60 秒后再试", Json::Value());
                return;
            }
            std::string err;
            if (!SendVerifyMail(user_id, u.email, &err))
            {
                *http_code = 500;
                *out_json = MakeResp(5000, "验证邮件发送失败，请联系管理员", Json::Value());
                LOG(ERROR) << "重发验证邮件失败: " << err << "\n";
                return;
            }
            *http_code = 200;
            *out_json = MakeResp(0, "验证邮件已重新发送", Json::Value());
        }

        static std::string MailResultPage(const std::string &title, const std::string &msg, bool ok)
        {
            std::string color = ok ? "#047857" : "#b91c1c";
            std::string head = ok ? "验证成功" : "验证失败";
            std::string html;
            html += "<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"utf-8\">";
            html += "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
            html += "<title>" + head + " - OnlineJudge</title></head>";
            html += "<body style=\"margin:0;background:#f7f8fc;font-family:Inter,'Segoe UI','PingFang SC','Microsoft YaHei',sans-serif;color:#171a31\">";
            html += "<div style=\"max-width:520px;margin:12vh auto;padding:36px;background:#fff;border:1px solid #e5e7f0;border-radius:14px\">";
            html += "<h1 style=\"margin:0 0 12px;font-size:22px;color:" + color + "\">" + title + "</h1>";
            html += "<p style=\"margin:0 0 24px;color:#62667b;line-height:1.7\">" + msg + "</p>";
            html += "<a href=\"/login.html\" style=\"display:inline-block;padding:10px 18px;border-radius:8px;background:#5741bd;color:#fff;text-decoration:none\">去登录</a>";
            html += "<a href=\"/\" style=\"margin-left:12px;color:#5741bd;text-decoration:none\">回到首页</a>";
            html += "</div></body></html>";
            return html;
        }

        // 管理端"邮件自检"页用：只暴露 backend/url/from/base_url，绝不把授权码带出去
        MailInfo GetMailInfo()
        {
            const ns_mail::MailConfig &c = mail_.Config();
            MailInfo info;
            info.backend = c.backend;
            info.url = c.url;
            info.from = c.from;
            info.base_url = c.base_url;
            info.queue = mail_queue_.Stats();
            return info;
        }

        // 同步发一封测试邮件：结果立即返回，进队列就看不到真实错误了
        bool SendTestMail(const std::string &to, std::string *err)
        {
            if (to.empty() || to.find('@') == std::string::npos || to.size() > 254)
            {
                *err = "收件人邮箱格式不正确";
                return false;
            }
            const std::string body = "这是一封 OnlineJudge 邮件配置自检邮件。\n\n"
                                     "收到它说明 SMTP 配置与发信链路正常。\n时间：" +
                                     ns_util::TimeUtil::GetTimeStamp() + "\n";
            return mail_.Send(to, "【OnlineJudge】邮件配置自检", body, err);
        }

        // M2-1：系统告警邮件。告警只在故障首次触发时发一封，直接同步发即可；
        // 不要走 MailQueue —— 队列按收件人去重，会把同地址待发的验证码邮件顶掉。
        // SMTP 成功/失败都只影响这一封告警，采样线程最多等一个 curl 超时（10s）。
        bool SendAlertMail(const std::string &to, const std::string &subject,
                           const std::string &body, std::string *err)
        {
            if (to.empty() || to.find('@') == std::string::npos || to.size() > 254)
            {
                *err = "收件人邮箱格式不正确";
                return false;
            }
            return mail_.Send(to, subject, body, err);
        }

        // 第 4 批：清理过期/已用的邮箱令牌，返回删除行数；供后台维护线程调用。
        int CleanupEmailTokens(int retain_days)
        {
            return email_model_.DeleteExpired(retain_days);
        }

    private:
        // 同步发一次；失败就交给后台队列重试。成功时顺手清掉这个收件人的旧任务。
        bool DeliverEmail(const std::string &to, const std::string &subject,
                          const std::string &body, std::string *err)
        {
            mail_queue_.CancelPending(to);
            if (mail_.Send(to, subject, body, err))
                return true;
            mail_queue_.Enqueue(to, subject, body);
            return false;
        }

        UserModel model_;
        ns_mail::MailSender mail_;
        ns_email_model::EmailTokenModel email_model_;
        ns_mail::MailQueue mail_queue_;

        // ---------- 登录失败限流（内存态，重启即清零；多实例部署时换 Redis） ----------
        struct FailItem
        {
            int count = 0;
            time_t lock_until = 0;
            time_t last_fail = 0;
        };
        std::map<std::string, FailItem> fail_map_;
        std::mutex fail_mtx_;
        const int kMaxFail = 5;
        const int kLockSeconds = 600;
        const time_t kFailTtl = 3600;
        const size_t kFailMax = 10000;

        bool IsLocked(const std::string &key, long long *retry_after)
        {
            std::lock_guard<std::mutex> lock(fail_mtx_);
            auto it = fail_map_.find(key);
            if (it == fail_map_.end())
                return false;
            const time_t now = time(nullptr);
            if (it->second.lock_until > now)
            {
                *retry_after = (long long)(it->second.lock_until - now);
                return true;
            }
            // 锁已过期且长期没再失败：顺手清掉，避免 map 只增不减
            if (it->second.last_fail > 0 && now - it->second.last_fail > kFailTtl)
                fail_map_.erase(it);
            return false;
        }
        void RecordFail(const std::string &key)
        {
            std::lock_guard<std::mutex> lock(fail_mtx_);
            const time_t now = time(nullptr);
            if (fail_map_.size() >= kFailMax)
                PruneFailMap(now);
            if (fail_map_.size() >= kFailMax)
                fail_map_.erase(fail_map_.begin()); // 极端洪泛时宁可误放一个，也不让内存无限增长
            FailItem &item = fail_map_[key];
            item.count++;
            item.last_fail = now;
            if (item.count >= kMaxFail)
            {
                item.lock_until = now + kLockSeconds;
                item.count = 0; // 锁定期结束后重新计数
            }
        }
        void PruneFailMap(time_t now)
        {
            for (auto it = fail_map_.begin(); it != fail_map_.end();)
            {
                if (it->second.lock_until <= now && it->second.last_fail > 0 &&
                    now - it->second.last_fail > kFailTtl)
                    it = fail_map_.erase(it);
                else
                    ++it;
            }
        }
        void RecordSuccess(const std::string &key)
        {
            std::lock_guard<std::mutex> lock(fail_mtx_);
            fail_map_.erase(key);
        }

        const std::string token_secret_;

        // ---------- 工具 ----------
        std::string IssueToken(const User &u)
        {
            Json::Value payload;
            payload["sub"] = (Json::UInt64)u.id;
            payload["username"] = u.username;
            payload["role"] = u.role;
            payload["iat"] = (Json::Int64)time(nullptr);
            payload["exp"] = (Json::Int64)(time(nullptr) + token_ttl);
            payload["jti"] = CryptoUtil::RandomHex(8);
            payload["tv"] = u.token_version;
            return JwtUtil::Sign(payload, token_secret_);
        }

        std::string SessionCookie(const std::string &token)
        {
            return "oj_token=" + token +
                   "; Path=/; HttpOnly; SameSite=Lax; Max-Age=" + std::to_string(token_ttl);
        }

        bool ParseToken(const std::string &cookie_header, std::string *token, Json::Value *payload)
        {
            *token = GetCookieValue(cookie_header, "oj_token");
            if (token->empty())
                return false;
            return JwtUtil::Verify(*token, token_secret_, payload);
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
        // 邮箱：≤128、恰好一个 @、@ 前后非空、@ 之后至少一个点、不含空白/控制字符（防邮件头注入）
        static bool CheckEmail(const std::string &s)
        {
            if (s.empty() || s.size() > 128)
                return false;
            size_t at = s.find('@');
            if (at == std::string::npos || at == 0 || at + 1 >= s.size())
                return false;
            if (s.find('@', at + 1) != std::string::npos)
                return false;
            if (s.find('.', at) == std::string::npos)
                return false;
            for (unsigned char c : s)
            {
                if (c <= 0x20 || c == 0x7f) // 空格、制表符、\r\n 一律拒绝
                    return false;
            }
            return true;
        }
        // 邮箱归一化：去首尾空白 + 转小写（唯一性判断与登录查询都用这个形式）
        static std::string NormalizeEmail(const std::string &s)
        {
            return LowerAscii(Trim(s));
        }
        static std::string Trim(const std::string &s)
        {
            size_t b = s.find_first_not_of(" \t\r\n");
            if (b == std::string::npos)
                return "";
            size_t e = s.find_last_not_of(" \t\r\n");
            return s.substr(b, e - b + 1);
        }
        static std::string LowerAscii(const std::string &s)
        {
            std::string out = s;
            for (char &c : out)
                c = (char)std::tolower((unsigned char)c);
            return out;
        }
    };
}