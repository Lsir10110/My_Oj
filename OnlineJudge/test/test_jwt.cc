// test/test_jwt.cc
#include "../../libs/common/JwtUtil.hpp"
#include <iostream>
int main()
{
    Json::Value payload;
    payload["sub"] = (Json::UInt64)1;
    payload["username"] = "zhangsan";
    payload["exp"] = (Json::Int64)(time(nullptr) + 3600);
    payload["jti"] = "abcdef1234567890";
    std::string token = ns_jwt::JwtUtil::Sign(payload, "test_secret");
    std::cout << "token: " << token << "\n\n";   // 三段式，形如 eyJhbGciOi...

    Json::Value out;
    std::cout << "正确秘钥: " << ns_jwt::JwtUtil::Verify(token, "test_secret", &out) << "\n"; // 1
    std::cout << "解出用户名: " << out["username"].asString() << "\n";                        // zhangsan
    std::cout << "错误秘钥: " << ns_jwt::JwtUtil::Verify(token, "wrong_secret", &out) << "\n"; // 0

    // 篡改 payload 后验签必须失败
    size_t pos = token.rfind('.');
    std::string forged = token.substr(0, pos + 1) + "xxx";
    std::cout << "篡改后: " << ns_jwt::JwtUtil::Verify(forged, "test_secret", &out) << "\n";   // 0
    return 0;
}