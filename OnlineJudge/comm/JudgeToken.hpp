#ifndef __JUDGE_TOKEN_HPP__
#define __JUDGE_TOKEN_HPP__

#include <string>
#include <cstdlib>
#include <fstream>

namespace ns_judge_token
{
    // 判题机（compile_server）与调度端（oj_server）之间的共享口令。
    // 取值顺序：环境变量 OJ_JUDGE_TOKEN  >  ./conf/judge_token 文件（相对进程工作目录）。
    //
    // 两边都没配置时返回空串，调用方按"不校验"处理：
    // 单机开发时不用每次造 token 也能跑起来，但日志里会提醒。
    // 一旦 compile_server 这边配了，没带对 token 的请求一律 401。
    inline const std::string &Get()
    {
        // 用函数内 static 只读一次：每个请求都去开文件/getenv 没必要
        static const std::string token = []() -> std::string {
            const char *env = getenv("OJ_JUDGE_TOKEN");
            if (env != nullptr && *env != '\0')
                return std::string(env);

            std::ifstream in("./conf/judge_token");
            if (!in.is_open())
                return std::string();

            std::string line;
            std::getline(in, line);
            // 手写的配置文件经常带着行尾的 \r 或空格，不修掉就会"看起来一模一样却校验不过"
            while (!line.empty() &&
                   (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
                line.pop_back();
            return line;
        }();
        return token;
    }

    // 约定的请求头名字
    inline const char *HeaderName()
    {
        return "X-Judge-Token";
    }
}

#endif
