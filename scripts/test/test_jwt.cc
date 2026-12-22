// test/test_jwt.cc
// JWT 自检程序：手动运行，也由 scripts/test/run_regression.sh 的单元测试步骤运行。
#include "../../libs/common/JwtUtil.hpp"
#include <iostream>

namespace
{
    int failures = 0;

    void Check(bool ok, const char *name)
    {
        if (ok)
            std::cout << "[PASS] " << name << "\n";
        else
        {
            std::cout << "[FAIL] " << name << "\n";
            ++failures;
        }
    }
}

int main()
{
    Json::Value payload;
    payload["sub"] = (Json::UInt64)1;
    payload["username"] = "zhangsan";
    payload["exp"] = (Json::Int64)(time(nullptr) + 3600);
    payload["jti"] = "abcdef1234567890";
    payload["tv"] = 0; // token_version：Verify 要求必需声明，不能省略
    std::string token = ns_jwt::JwtUtil::Sign(payload, "test_secret");

    // 三段式，形如 eyJhbGciOi...
    size_t dots = 0;
    for (char c : token)
    {
        if (c == '.')
            ++dots;
    }
    Check(dots == 2, "token 为三段式");

    Json::Value out;
    Check(ns_jwt::JwtUtil::Verify(token, "test_secret", &out), "正确秘钥验签通过");
    Check(out["username"].asString() == "zhangsan", "payload 解出用户名");

    Json::Value bad;
    Check(!ns_jwt::JwtUtil::Verify(token, "wrong_secret", &bad), "错误秘钥验签失败");

    // 篡改签名后验签必须失败
    size_t pos = token.rfind('.');
    std::string forged = token.substr(0, pos + 1) + "xxx";
    Check(!ns_jwt::JwtUtil::Verify(forged, "test_secret", &bad), "篡改签名验签失败");

    // 缺少 tv 的旧 token 必须被拒绝（token_version 机制）
    Json::Value legacy = payload;
    legacy.removeMember("tv");
    std::string legacy_token = ns_jwt::JwtUtil::Sign(legacy, "test_secret");
    Check(!ns_jwt::JwtUtil::Verify(legacy_token, "test_secret", &bad), "缺少 tv 的 token 被拒绝");

    // 过期 token 必须被拒绝
    Json::Value expired = payload;
    expired["exp"] = (Json::Int64)(time(nullptr) - 10);
    std::string expired_token = ns_jwt::JwtUtil::Sign(expired, "test_secret");
    Check(!ns_jwt::JwtUtil::Verify(expired_token, "test_secret", &bad), "过期 token 被拒绝");

    if (failures > 0)
    {
        std::cout << "[FAIL] test_jwt：" << failures << " 项失败\n";
        return 1;
    }
    std::cout << "[PASS] test_jwt：全部通过\n";
    return 0;
}
