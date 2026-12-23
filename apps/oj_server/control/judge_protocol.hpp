#pragma once
#include <string>
#include <vector>
#include <sstream>
#include <cstdlib>
#include <signal.h>
#include <jsoncpp/json/json.h>
#include "../../../libs/common/Log.hpp"

namespace ns_judge_protocol
{
    using namespace ns_log;
    // 把 status 翻译成统一的判题结论，后续提交记录、前端都只认这个字段
    static std::string ToVerdict(int status)
    {
        if (status == 0)
            return "AC";
        if (status == -3 || status == -4)
            return "CE"; // -4 是"代码过长"，本质上也是一份不会被编译的提交
        if (status < 0)
            return "SE";
        if (status == 1)
            return "WA"; // tail.cpp 约定：有测试用例未通过就以 1 退出
        if (status == 128 + SIGXCPU)
            return "TLE";
        if (status == 128 + SIGABRT)
            return "MLE"; // RLIMIT_AS 触顶后 new 抛 bad_alloc，进程以 abort 结束
        return "RE";
    }
    // 构造一条判题结果，字段与 compile_server 的正常返回保持一致（前端只需要认得这 5 个字段）
    static std::string MakeResult(int status, const std::string &verdict, const std::string &reason,
                                  const std::string &stdout_s, const std::string &stderr_s,
                                  int time_ms = 0, int memory_kb = 0,
                                  int compile_time_ms = 0, int wall_time_ms = 0)
    {
        Json::Value value;
        value["status"] = status;
        value["reason"] = reason;
        value["stdout"] = stdout_s;
        value["stderr"] = stderr_s;
        value["verdict"] = verdict;
        // S9：只有真的跑过才有值；编译错误、判题机不可用这类一律是 0
        value["time"] = time_ms;
        value["memory"] = memory_kb;
        value["compile_time_ms"] = compile_time_ms;
        value["wall_time_ms"] = wall_time_ms;
        Json::StreamWriterBuilder builder;
        builder["emitUTF8"] = true;
        builder["indentation"] = "";
        return Json::writeString(builder, value);
    }
    // 构造一条"判题失败"的结果
    static std::string MakeJudgeError(int status, const std::string &reason)
    {
        return MakeResult(status, ToVerdict(status), reason, "", "");
    }
    // compile_server 的返回体里没有 verdict，这里补上（只加字段，不动已有字段）
    static std::string AddVerdict(const std::string &raw)
    {
        Json::Value value;
        Json::Reader reader;
        if (!reader.parse(raw, value))
        {
            LOG(ERROR) << "判题机返回体无法解析\n";
            return MakeJudgeError(-2, "判题机返回了无法解析的结果");
        }
        value["verdict"] = ToVerdict(value.get("status", -2).asInt());
        if (!value.isMember("time"))
            value["time"] = 0;
        if (!value.isMember("memory"))
            value["memory"] = 0;
        if (!value.isMember("compile_time_ms"))
            value["compile_time_ms"] = 0;
        if (!value.isMember("wall_time_ms"))
            value["wall_time_ms"] = 0;
        Json::StreamWriterBuilder builder;
        builder["emitUTF8"] = true;
        builder["indentation"] = "";
        return Json::writeString(builder, value);
    }
    // 把输出"抹平"：去掉每行行尾空白、去掉末尾空行。
    // 否则"多一个空格""少一个换行"这种差异会被判成 WA，跟主流 OJ 的行为不一致。
    static std::string NormalizeOutput(const std::string &s)
    {
        std::vector<std::string> lines;
        std::string line;
        std::istringstream in(s);
        while (std::getline(in, line))
        {
            while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r'))
                line.pop_back();
            lines.push_back(line);
        }
        while (!lines.empty() && lines.back().empty())
            lines.pop_back();
        std::string out;
        for (size_t i = 0; i < lines.size(); i++)
        {
            if (i != 0)
                out += "\n";
            out += lines[i];
        }
        return out;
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
}
