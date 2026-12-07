#include "../../libs/common/CryptoUtil.hpp"
#include <iostream>
int main()
{
    std::string h = ns_crypto::CryptoUtil::HashPassword("abcd1234");
    std::cout << "存储串: " << h << "\n";                                   // pbkdf2$100000$xxxx$xxxx
    std::cout << "正确密码: " << ns_crypto::CryptoUtil::VerifyPassword("abcd1234", h) << "\n"; // 1
    std::cout << "错误密码: " << ns_crypto::CryptoUtil::VerifyPassword("wrongpwd", h) << "\n"; // 0
    // 同一密码两次哈希结果应不同（盐随机），但都能通过校验
    std::string h2 = ns_crypto::CryptoUtil::HashPassword("abcd1234");
    std::cout << "盐随机生效: " << (h != h2) << "\n";                        // 1
    return 0;
}