#pragma once
// 密码哈希与随机数工具：基于 OpenSSL 的 PBKDF2-HMAC-SHA256
#include <iostream>
#include <string>
#include <vector>
#include <cstdlib>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>   // CRYPTO_memcmp 常量时间比较

namespace ns_crypto
{
    class CryptoUtil
    {
    public:
        // 字节流转 hex
        static std::string ToHex(const unsigned char *data, size_t len)
        {
            static const char *hex = "0123456789abcdef";
            std::string out;
            out.reserve(len * 2);
            for (size_t i = 0; i < len; i++)
            {
                out += hex[data[i] >> 4];
                out += hex[data[i] & 0x0F];
            }
            return out;
        }

        // hex 转字节流，非法输入返回 false
        static bool FromHex(const std::string &in, std::string *out)
        {
            if (in.size() % 2 != 0)
                return false;
            out->clear();
            for (size_t i = 0; i < in.size(); i += 2)
            {
                int hi = HexVal(in[i]);
                int lo = HexVal(in[i + 1]);
                if (hi < 0 || lo < 0)
                    return false;
                out->push_back((char)((hi << 4) | lo));
            }
            return true;
        }

        // n 字节随机数的 hex 表示（用于盐、token 的 jti）
        static std::string RandomHex(size_t n)
        {
            std::vector<unsigned char> buf(n);
            if (RAND_bytes(buf.data(), (int)n) != 1)
                return "";
            return ToHex(buf.data(), n);
        }

        // SHA-256 的 hex 表示（邮箱验证/重置令牌只存哈希，不存明文）
        static std::string Sha256Hex(const std::string &in)
        {
            unsigned char md[EVP_MAX_MD_SIZE];
            unsigned int len = 0;
            if (EVP_Digest(in.data(), in.size(), md, &len, EVP_sha256(), nullptr) != 1)
                return "";
            return ToHex(md, len);
        }

        // 生成密码哈希串: pbkdf2$迭代次数$盐hex$哈希hex
        // 串里带算法参数，将来换算法/加大迭代不影响老用户校验
        static std::string HashPassword(const std::string &pwd)
        {
            unsigned char salt[16];
            if (RAND_bytes(salt, sizeof(salt)) != 1)
                return "";
            unsigned char dk[32];
            if (PKCS5_PBKDF2_HMAC(pwd.data(), (int)pwd.size(),
                                  salt, sizeof(salt), ITERATIONS,
                                  EVP_sha256(), sizeof(dk), dk) != 1)
                return "";
            return "pbkdf2$" + std::to_string(ITERATIONS) + "$" +
                   ToHex(salt, sizeof(salt)) + "$" + ToHex(dk, sizeof(dk));
        }

        // 校验密码：按存储串里的参数重算，再常量时间比较
        static bool VerifyPassword(const std::string &pwd, const std::string &stored)
        {
            std::vector<std::string> parts;
            std::string cur;
            for (char c : stored)
            {
                if (c == '$') { parts.push_back(cur); cur.clear(); }
                else cur += c;
            }
            parts.push_back(cur);
            if (parts.size() != 4 || parts[0] != "pbkdf2")
                return false;
            int iters = std::atoi(parts[1].c_str());
            if (iters <= 0)
                return false;
            std::string salt, expect;
            if (!FromHex(parts[2], &salt) || !FromHex(parts[3], &expect))
                return false;
            unsigned char dk[32];
            if (PKCS5_PBKDF2_HMAC(pwd.data(), (int)pwd.size(),
                                  (const unsigned char *)salt.data(), (int)salt.size(),
                                  iters, EVP_sha256(), sizeof(dk), dk) != 1)
                return false;
            if (expect.size() != sizeof(dk))
                return false;
            return CRYPTO_memcmp(dk, expect.data(), sizeof(dk)) == 0;
        }

    private:
        static const int ITERATIONS = 100000;
        static int HexVal(char c)
        {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        }
    };
}