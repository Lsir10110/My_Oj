#include "compile_run.hpp"
#include "sandbox.hpp"
#include "../../../libs/vendor/httplib.h"
#include "../../../libs/common/JudgeToken.hpp"
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <vector>
#include <string>
#include <cctype>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

using namespace compile_run;
using namespace ns_log;
using namespace httplib;

// 同时最多处理这么多个判题请求。默认线程池有 8 个线程，
// 但每个请求都会 fork 一个 g++ 和一个用户程序，真放 8 个进来机器就只剩编译了。
// 同时最多处理这么多个判题请求，默认 4；机器更强/更弱可以用环境变量 OJ_MAX_CONCURRENT 调
static int MaxConcurrent()
{
    static const int n = []() {
        const char *env = getenv("OJ_MAX_CONCURRENT");
        int v = env != nullptr ? atoi(env) : 0;
        return v > 0 ? v : 4;
    }();
    return n;
}
static std::atomic<int> g_running(0);

// /ping 资源快照：目录递归扫描有上限，避免异常大的临时目录把探活拖慢。
static uint64_t TempDirBytes(const std::string &root, int max_entries)
{
    std::vector<std::string> stack;
    stack.push_back(root);
    uint64_t total = 0;
    int entries = 0;
    while (!stack.empty() && entries < max_entries)
    {
        const std::string dir = stack.back();
        stack.pop_back();
        DIR *dirp = opendir(dir.c_str());
        if (dirp == nullptr)
            continue;
        struct dirent *ent = nullptr;
        while ((ent = readdir(dirp)) != nullptr)
        {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
                continue;
            if (++entries > max_entries)
                break;
            const std::string path = dir + "/" + ent->d_name;
            struct stat st;
            if (lstat(path.c_str(), &st) != 0)
                continue;
            if (S_ISREG(st.st_mode))
                total += static_cast<uint64_t>(st.st_size);
            else if (S_ISDIR(st.st_mode))
                stack.push_back(path);
        }
        closedir(dirp);
    }
    return total;
}

static uint64_t DiskFreeMb(const std::string &path)
{
    struct statvfs vfs;
    if (statvfs(path.c_str(), &vfs) != 0)
        return 0;
    const unsigned long long bytes =
        static_cast<unsigned long long>(vfs.f_bavail) * static_cast<unsigned long long>(vfs.f_frsize);
    return bytes / (1024ULL * 1024ULL);
}

// 请求摘要只记录元信息，不打印代码/输入/输出正文。
static void LogJudgeRequestStart(const std::string &path, const std::string &body, bool batch)
{
    std::string language = "-";
    size_t code_bytes = 0;
    Json::Value in_value;
    Json::Reader reader;
    if (reader.parse(body, in_value) && in_value.isObject())
    {
        language = "cpp";
        if (in_value.isMember("language") && in_value["language"].isString())
            language = in_value["language"].asString();
        if (in_value.isMember("code") && in_value["code"].isString())
            code_bytes = in_value["code"].asString().size();
    }
    // language 来自请求，只保留安全字符并限制长度，避免伪造日志字段。
    std::string safe_language;
    for (size_t i = 0; i < language.size() && safe_language.size() < 24; i++)
    {
        const unsigned char c = static_cast<unsigned char>(language[i]);
        if (std::isalnum(c) || c == '_' || c == '-' || c == '.')
            safe_language.push_back(static_cast<char>(c));
        else
            safe_language.push_back('_');
    }
    if (safe_language.empty())
        safe_language = "-";
    LOG(INFO) << "判题请求开始 path=" << path << " language=" << safe_language
              << " code_bytes=" << code_bytes << " batch=" << (batch ? 1 : 0) << "\n";
}

static void LogJudgeRequestEnd(const std::string &path, const std::string &res_json, bool batch)
{
    int status = -1;
    int compile_time_ms = 0;
    int wall_time_ms = 0;
    size_t result_count = 0;
    Json::Value out_value;
    Json::Reader reader;
    if (reader.parse(res_json, out_value) && out_value.isObject())
    {
        status = out_value.get("status", -1).asInt();
        compile_time_ms = out_value.get("compile_time_ms", 0).asInt();
        wall_time_ms = out_value.get("wall_time_ms", 0).asInt();
        if (batch)
        {
            const Json::Value &results = out_value["results"];
            if (results.isArray())
            {
                result_count = results.size();
                if (wall_time_ms == 0)
                {
                    for (Json::ArrayIndex i = 0; i < results.size(); i++)
                    {
                        const int w = results[i].get("wall_time_ms", 0).asInt();
                        if (w > wall_time_ms)
                            wall_time_ms = w;
                    }
                }
            }
        }
        else if (status != -2)
        {
            result_count = 1;
        }
    }
    LOG(INFO) << "判题请求结束 path=" << path << " status=" << status
              << " compile_time_ms=" << compile_time_ms << " wall_time_ms=" << wall_time_ms
              << " results=" << result_count << "\n";
}

// 试图占一个并发名额：占到了返回 true，满了返回 false（并且把之前 +1 的退回去）
static bool AcquireSlot()
{
    if (g_running.fetch_add(1) + 1 > MaxConcurrent())
    {
        g_running.fetch_sub(1);
        return false;
    }
    return true;
}
// RAII：不管处理函数怎么返回（正常/提前 return/异常），离开作用域都会把名额还回去
struct SlotGuard
{
    ~SlotGuard() { g_running.fetch_sub(1); }
};
void USAGE(std::string proc)
{
    std::cerr << "Usage:" << "\n\t" << proc << " prot [listen_addr]" << std::endl;
    std::cerr << "  listen_addr 默认 127.0.0.1（仅本机）；跨机部署显式传 0.0.0.0，"
              << "并在防火墙/安全组只放行调度层主机。" << std::endl;
}
// 判题机鉴权（S10d）：只要这台机器配了 token，没带对的一律 401。
// 故意返回非 200：oj_server 会把"这台机器异常"记日志并摘除，
// 配错 token 是部署事故，应该立刻炸出来，而不是安静地判成 SE。
static bool CheckJudgeToken(const Request &req, Response &res)
{
    const std::string &expected = ns_judge_token::Get();
    if (expected.empty())
        return true;   // 没配置 = 单机开发模式，不校验
    if (req.get_header_value(ns_judge_token::HeaderName()) == expected)
        return true;
    res.status = 401;
    res.set_content("{\"status\":-2,\"reason\":\"判题机鉴权失败\"}", "application/json;charset=utf-8");
    return false;
}

int main(int argc, char *argv[])
{
    if(argc != 2 && argc != 3)
    {
        USAGE(argv[0]);
        return 1;
    }
    // 上次异常退出可能留下 run_*；启动时清理一小时前的残留，避免 temp 无限增长。
    CompileAndRun::CleanupStaleRuns();

    Server svr;
    // 请求体上限 4MB：代码本身有 64KB 的硬上限（见 compile_run.hpp），
    // 这里留的大头是批量接口要一次带上 N 组输入。默认值不写死，免得哪天题面数据变大。
    svr.set_payload_max_length(4 * 1024 * 1024);
    svr.Get("/hello", [](const Request &req, Response &res)
            { res.set_content("hello , 你好", "text/plain;charset=utf-8"); });
    // /ping 与 /hello 的区别：它受 token 保护，oj_server 用它区分"机器死了"和"机器活着但 token 配错"。
    svr.Get("/ping", [](const Request &req, Response &res)
            {
        if(!CheckJudgeToken(req,res)) { LOG(WARNING) << "判题请求鉴权失败 path=/ping\n"; return; }
        ScopedContext trace_scope(req.get_header_value(TraceHeaderName()));
        Json::Value root;
        root["status"] = 0;
        root["reason"] = "pong";
        root["temp_bytes"] = (Json::UInt64)TempDirBytes(ns_util::temp_path, 5000);
        root["disk_free_mb"] = (Json::UInt64)DiskFreeMb(".");
        root["running"] = g_running.load();
        root["max_concurrent"] = MaxConcurrent();
        Json::StreamWriterBuilder wb;
        wb["indentation"] = "";
        res.set_content(Json::writeString(wb, root), "application/json;charset=utf-8"); });
    svr.Post("/compile_and_run", [](const Request &req, Response &res)
             {
        if(!CheckJudgeToken(req,res)) { LOG(WARNING) << "判题请求鉴权失败 path=/compile_and_run\n"; return; }
        ScopedContext trace_scope(req.get_header_value(TraceHeaderName()));
        LogJudgeRequestStart("/compile_and_run", req.body, false);
        if(!AcquireSlot()){
            LOG(WARNING) << "判题机繁忙，拒绝请求 path=/compile_and_run\n";
            const std::string busy = CompileAndRun::BusyJson();
            res.set_content(busy,"application/json;charset=utf-8");
            LogJudgeRequestEnd("/compile_and_run", busy, false);
            return;
        }
        SlotGuard guard;
        std::string req_json = req.body;
        std::string res_json;
        if(!req_json.empty()){
        CompileAndRun::Start(req_json, &res_json);
        res.set_content(res_json,"application/json;charset=utf-8");
        }
        LogJudgeRequestEnd("/compile_and_run", res_json, false);
    });
    // 批量接口：编译一次，按顺序跑 N 组输入。ACM 判题用它，省掉 N-1 次重复编译。
    svr.Post("/compile_and_run_batch", [](const Request &req, Response &res)
             {
        if(!CheckJudgeToken(req,res)) { LOG(WARNING) << "判题请求鉴权失败 path=/compile_and_run_batch\n"; return; }
        ScopedContext trace_scope(req.get_header_value(TraceHeaderName()));
        LogJudgeRequestStart("/compile_and_run_batch", req.body, true);
        if(!AcquireSlot()){
            LOG(WARNING) << "判题机繁忙，拒绝请求 path=/compile_and_run_batch\n";
            const std::string busy = CompileAndRun::BusyJson();
            res.set_content(busy,"application/json;charset=utf-8");
            LogJudgeRequestEnd("/compile_and_run_batch", busy, true);
            return;
        }
        SlotGuard guard;
        std::string req_json = req.body;
        std::string res_json;
        if(!req_json.empty()){
        CompileAndRun::StartBatch(req_json, &res_json);
        res.set_content(res_json,"application/json;charset=utf-8");
        }
        LogJudgeRequestEnd("/compile_and_run_batch", res_json, true);
    });
    // 判题服务只做编译和执行，没有任何需要 root 的操作，不允许以 root 启动。
    // 之前试过"root 启动后 fork 再 setuid"，那要求进程先拿到 root，攻击面反而更大；
    // 现在改成从源头解决：用专用低权限用户（ojrun）直接启动。
    if (getuid() == 0)
    {
        std::cerr << "[FATAL] 不要以 root 启动判题服务，请用低权限用户启动"
                     "（见 deploy/compile_server.service）" << std::endl;
        return 1;
    }
    std::cerr << "[INFO] 判题服务运行身份: uid=" << getuid() << " gid=" << getgid() << std::endl;

    if (ns_judge_token::Get().empty())
        std::cerr << "[WARN] 未配置判题机 token（环境变量 OJ_JUDGE_TOKEN 或 ./conf/judge_token\n"
                     "      当前任何能连到本机的人都可以直接调用判题接口。\n";
    else
        std::cerr << "[INFO] 判题机已开启 token 校验。\n";

    // N3：文件系统沙箱在子进程里各自启用（运行/编译两份），这里只把"当前内核支不支持"打出来，
    // 免得部署到老内核上以为有沙箱、其实没上。
    if (ns_sandbox::Abi() >= 1)
    {
        std::cerr << "[INFO] 文件系统沙箱: " << ns_sandbox::Describe() << "\n";
        std::cerr << "[INFO] 网络沙箱: " << ns_sandbox::DescribeNetwork() << "\n";
    }
    else
        std::cerr << "[WARN] 内核未启用 Landlock（需要 Linux 5.13+），用户程序只能靠 uid/目录权限隔离。\n";
    // M1-5b：判题机默认只监听回环，避免被同网段直接访问；跨机部署时用第二个参数或
    // OJ_LISTEN_ADDR 显式放开，并由防火墙限制来源（默认值保持"最小暴露面"）。
    const char *addr = argc == 3 ? argv[2] : "127.0.0.1";
    if (argc != 3)
    {
        const char *env_addr = getenv("OJ_LISTEN_ADDR");
        if (env_addr != nullptr && *env_addr != '\0')
            addr = env_addr;
    }
    char *port_end = nullptr;
    errno = 0;
    const long port = std::strtol(argv[1], &port_end, 10);
    if (errno != 0 || port_end == nullptr || *port_end != '\0' || port < 1 || port > 65535)
    {
        std::cerr << "[FATAL] 端口无效: " << argv[1] << "（应为 1-65535）" << std::endl;
        return 1;
    }
    std::cerr << "[INFO] 监听地址: " << addr << ":" << port << "\n";
    if (!svr.listen(addr, static_cast<int>(port)))
    {
        std::cerr << "[FATAL] 监听失败: " << addr << ":" << port
                  << "（端口被占用或地址不可用）" << std::endl;
        return 1;
    }
    return 0;
}
