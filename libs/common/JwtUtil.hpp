#pragma once
// 基于 HMAC-SHA256 的最小 JWT 实现
#include <iostream>
#include <string>
#include <vector>
#include <ctime>
#include <jsoncpp/json/json.h>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <openssl/crypto.h>
#include "Log.hpp"

namespace ns_jwt
{
    using namespace ns_log;

    static const std::string base64_chars =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
        "abcdefghijklmnopqrstuvwxyz"
        "0123456789+/";

    class JwtUtil
    {
    public:
        // ---------- base64url（无 padding，+→- / /→_） ----------
        static std::string Base64UrlEncode(const std::string &raw)
        {
            std::string out;
            int val = 0, valb = -6;
            for (unsigned char c : raw)
            {
                val = (val << 8) + c;
                valb += 8;
                while (valb >= 0)
                {
                    out.push_back(base64_chars[(val >> valb) & 0x3F]);
                    valb -= 6;
                }
            }
            if (valb > -6)
                out.push_back(base64_chars[((val << 8) >> (valb + 8)) & 0x3F]);
            for (char &c : out)
            {
                if (c == '+') c = '-';
                else if (c == '/') c = '_';
            }
            return out;
        }

        static bool Base64UrlDecode(const std::string &in, std::string *out)
        {
            out->clear();
            int val = 0, valb = -8;
            for (char c : in)
            {
                if (c == '-') c = '+';
                else if (c == '_') c = '/';
                size_t pos = base64_chars.find(c);
                if (pos == std::string::npos) // 非法字符
                    return false;
                val = (val << 6) + (int)pos;
                valb += 6;
                if (valb >= 0)
                {
                    out->push_back((char)((val >> valb) & 0xFF));
                    valb -= 8;
                }
            }
            return true;
        }

        // ---------- HMAC-SHA256 ----------
        static std::string HmacSha256(const std::string &data, const std::string &key)
        {
            unsigned char md[EVP_MAX_MD_SIZE];
            unsigned int md_len = 0;
            HMAC(EVP_sha256(), key.data(), (int)key.size(),
                 (const unsigned char *)data.data(), data.size(), md, &md_len);
            return std::string((const char *)md, md_len);
        }

        // ---------- 紧凑 JSON ----------
        static std::string ToCompactJson(const Json::Value &v)
        {
            Json::StreamWriterBuilder builder;
            builder["indentation"] = "";
            builder["emitUTF8"] = true;
            return Json::writeString(builder, v);
        }
        static bool ParseJson(const std::string &s, Json::Value *v)
        {
            Json::Reader reader;
            return reader.parse(s, *v);
        }

        // ---------- 签发 ----------
        static std::string Sign(const Json::Value &payload, const std::string &secret)
        {
            Json::Value header;
            header["alg"] = "HS256";
            header["typ"] = "JWT";
            std::string h = Base64UrlEncode(ToCompactJson(header));
            std::string p = Base64UrlEncode(ToCompactJson(payload));
            std::string sig = Base64UrlEncode(HmacSha256(h + "." + p, secret));
            return h + "." + p + "." + sig;
        }

        // ---------- 校验：验签 + 查过期 ----------
        static bool Verify(const std::string &token, const std::string &secret, Json::Value *payload)
        {
            // 1. 严格拆成三段
            std::vector<std::string> parts;
            std::string cur;
            for (char c : token)
            {
                if (c == '.') { parts.push_back(cur); cur.clear(); }
                else cur += c;
            }
            parts.push_back(cur);
            if (parts.size() != 3)
                return false;

            // 2. 只接受固定头部：防 alg 混淆/大小写变体；签名仍按 HMAC-SHA256 重算
            std::string header_raw;
            if (!Base64UrlDecode(parts[0], &header_raw))
                return false;
            Json::Value header;
            if (!ParseJson(header_raw, &header) || !header.isObject())
                return false;
            if (header.get("alg", "").asString() != "HS256" ||
                header.get("typ", "").asString() != "JWT")
                return false;

            // 3. 重算签名并常量时间比较（防止逐字节试探）
            std::string expect = HmacSha256(parts[0] + "." + parts[1], secret);
            std::string actual;
            if (!Base64UrlDecode(parts[2], &actual))
                return false;
            if (actual.size() != expect.size())
                return false;
            if (CRYPTO_memcmp(actual.data(), expect.data(), expect.size()) != 0)
                return false;

            // 4. 解 payload，校验必需声明与过期时间
            std::string payload_raw;
            if (!Base64UrlDecode(parts[1], &payload_raw))
                return false;
            if (!ParseJson(payload_raw, payload) || !payload->isObject())
                return false;
            if (!payload->isMember("sub") || !payload->isMember("exp") ||
                !payload->isMember("jti") || !payload->isMember("tv"))
                return false;
            if ((*payload)["sub"].asInt64() <= 0 ||
                (*payload)["jti"].asString().empty())
                return false;
            const Json::Int64 now = (Json::Int64)time(nullptr);
            if ((*payload)["exp"].asInt64() <= now)
                return false;
            if (payload->isMember("iat") && (*payload)["iat"].asInt64() > now + 300)
                return false;
            return true;
        }
    };
}