#include <iostream>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <ftw.h>
#include <ctime>
#include <chrono>
#include <cerrno>
#include <cstring>
#include <jsoncpp/json/json.h>
#include <signal.h>
#include "../../../libs/common/Util.hpp"
#include "../../../libs/common/Log.hpp"
#include "compile.hpp"
#include "run.hpp"

namespace compile_run
{
    using namespace ns_compiler;
    using namespace ns_log;
    using namespace ns_util;
    using namespace ns_runner;
    class CompileAndRun
    {
    public:
        /*
        核心功能，提取in串字段：
        cpu_limit
        mem_limit
        code
        返回out串
        返回码
        请求结果
        */
        // 递归删除：用户程序可以在自己的 run 目录里建任意多子目录/文件，
        // 只 unlink 已知文件会留下垃圾，最终把判题机磁盘吃满。
        static int RemoveTreeEntry(const char *path, const struct stat *, int type, struct FTW *)
        {
            if (type == FTW_DP)
                rmdir(path);
            else
                unlink(path);
            return 0;
        }
        static void RemoveTree(const std::string &path)
        {
            struct stat st;
            if (lstat(path.c_str(), &st) != 0)
                return;
            if (!S_ISDIR(st.st_mode))
            {
                unlink(path.c_str());
                return;
            }
            nftw(path.c_str(), RemoveTreeEntry, 32, FTW_DEPTH | FTW_PHYS);
        }

        static void RemoveTempFile(const std::string &file_name, const std::string &run_dir)
        {
            std::string _src = PathUtil::Src(file_name);
            if (FileUtil::IsFileExists(_src))
                unlink(_src.c_str());
            std::string _py_src = PathUtil::PySrc(file_name);
            if (FileUtil::IsFileExists(_py_src))
                unlink(_py_src.c_str());

            std::string _stdout = PathUtil::StdOut(file_name);
            if (FileUtil::IsFileExists(_stdout))
                unlink(_stdout.c_str());

            std::string _stderr = PathUtil::StdErr(file_name);
            if (FileUtil::IsFileExists(_stderr))
                unlink(_stderr.c_str());

            std::string _compileerr = PathUtil::CompileError(file_name);
            if (FileUtil::IsFileExists(_compileerr))
                unlink(_compileerr.c_str());

            std::string _execute = PathUtil::Exe(file_name);
            if (FileUtil::IsFileExists(_execute))
                unlink(_execute.c_str());

            std::string _stdin = PathUtil::StdIn(file_name);
            if (FileUtil::IsFileExists(_stdin))
                unlink(_stdin.c_str());

            if (!run_dir.empty())
                RemoveTree(run_dir);
        }

        // 每次请求一个 0700 的独立目录：编译和运行都只在这个目录里有写权限。
        // file_name 里带 run_xxx/ 前缀，PathUtil 生成的所有路径自然落进该目录。
        static std::string PrepareRunFile(std::string *run_dir)
        {
            const std::string id = FileUtil::UniqFileName();
            const std::string rel = "run_" + id;
            const std::string dir = temp_path + rel;
            if (mkdir(dir.c_str(), 0700) != 0)
            {
                LOG(ERROR) << "创建运行临时目录失败: " << dir << " " << strerror(errno) << "\n";
                run_dir->clear();
                return "";
            }
            *run_dir = dir;
            return rel + "/" + id;
        }

        // 启动时清掉上次异常退出留下的 run_*。只删超过 1 小时的目录，避免误删正在跑的请求。
        static void CleanupStaleRuns(int max_age_sec = 3600)
        {
            DIR *dirp = opendir(temp_path.c_str());
            if (dirp == nullptr)
                return;
            const time_t now = time(nullptr);
            struct dirent *entry = nullptr;
            while ((entry = readdir(dirp)) != nullptr)
            {
                if (strncmp(entry->d_name, "run_", 4) != 0)
                    continue;
                const std::string path = temp_path + entry->d_name;
                struct stat st;
                if (lstat(path.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
                    continue;
                if (now - st.st_mtime > max_age_sec)
                    RemoveTree(path);
            }
            closedir(dirp);
        }
        /*
        code < 0 : 内部错误或者代码为空
        code > 0 : 收到信号导致异常崩溃
        code = 0 : 正常运行
        */
        // 单个输出文件最多往回读 1MB。用户程序可以往 stdout 写任意大的东西，
        // 而这份内容要进内存、进 JSON、过 HTTP、再进数据库，不设上限就是一条打爆全链路的路径。
        static const size_t kMaxOutputBytes = 1024 * 1024;

        // 编译错误最多回传 64KB：恶意 #include 能把系统头/源码片段塞进报错，
        // 不截断会让错误信息本身变成放大器。
        static const size_t kMaxCompileErrorBytes = 64 * 1024;
        static bool ReadCompileError(const std::string &path, std::string *out)
        {
            out->clear();
            std::ifstream in(path, std::ios::in | std::ios::binary);
            if (!in.is_open())
                return false;
            out->resize(kMaxCompileErrorBytes);
            in.read(&(*out)[0], static_cast<std::streamsize>(kMaxCompileErrorBytes));
            out->resize(static_cast<size_t>(in.gcount()));
            TrimIncompleteTail(out);
            if (!in.eof())
                *out += "\n...(编译错误过长，已截断)\n";
            return true;
        }

        // 内容可能被硬切在半个多字节字符上（磁盘上的文件是不管边界写进来的），
        // 把结尾那截不完整的字符丢掉，保证返回的 JSON 里是合法 UTF-8。
        static void TrimIncompleteTail(std::string *s)
        {
            size_t n = s->size();
            size_t back = 0;    // 从尾部数到"某个字符的起始字节"为止，最多回退 3 个续字节
            while (n > 0 && back < 3 && (static_cast<unsigned char>((*s)[n - 1]) & 0xC0) == 0x80)
            {
                --n;
                ++back;
            }
            if (n == 0)
            {
                s->clear();
                return;
            }
            unsigned char lead = static_cast<unsigned char>((*s)[n - 1]);
            size_t need = 1;                       // 这个字符总共占几个字节
            if ((lead & 0xE0) == 0xC0) need = 2;
            else if ((lead & 0xF0) == 0xE0) need = 3;
            else if ((lead & 0xF8) == 0xF0) need = 4;
            // 从起始字节到结尾不足 need 字节 → 尾部是半截字符，整个丢掉
            if (s->size() - (n - 1) < need)
                s->resize(n - 1);
        }

        // 读输出文件；超过上限只读前 1MB，并通过 truncated 告诉调用方"还有，被切了"
        static bool ReadOutput(const std::string &path, std::string *out, bool *truncated)
        {
            *truncated = false;
            struct stat st;
            if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
                return false;
            if (static_cast<size_t>(st.st_size) <= kMaxOutputBytes)
                return FileUtil::ReadFile(path, out, true);

            std::ifstream in(path, std::ios::in | std::ios::binary);
            if (!in.is_open())
                return false;
            out->resize(kMaxOutputBytes);
            in.read(&(*out)[0], static_cast<std::streamsize>(kMaxOutputBytes));
            out->resize(static_cast<size_t>(in.gcount()));
            TrimIncompleteTail(out);
            *truncated = true;
            return true;
        }

        static std::string CodeToDesc(int code, const std::string &file_name)
        {
            std::string mes;
            switch (code)
            {
            case 0:
                mes = "编译运行成功";
                break;
            case 1:
                mes = "答案错误：部分测试用例未通过";
                break;
            case -3:
                if (!ReadCompileError(PathUtil::CompileError(file_name), &mes))
                    mes = "编译失败（无错误输出）";
                break;
            case -2:
                mes = "发生未知错误";
                break;
            case -1:
                mes = "提交代码为空";
                break;
            case -4:
                mes = "提交的代码过长（上限 65536 字节）";
                break;
            case 125:
                // Runner/compiler 的"沙箱没准备好"专用退出码（用户代码自己 exit(125) 也会落这里，极少见）
                mes = "运行环境初始化失败（沙箱未能启用），请联系管理员";
                break;
            // Runner 用 shell 约定：128+n 表示被信号 n 杀死
            case 128 + SIGABRT:
                mes = "超出内存限制";
                break;
            case 128 + SIGXCPU:
                mes = "超出时间限制";
                break;
            case 128 + SIGFPE:
                mes = "浮点数溢出";
                break;
            case 128 + SIGXFSZ:
                mes = "输出过多：超过单次运行的输出上限";
                break;
            case 128 + SIGSEGV:
                mes = "段错误（访问了非法内存）";
                break;
            case 128 + SIGKILL:
                mes = "进程被强制杀死";
                break;
            default:
                // 剩下的是 2~127：程序自己返回了非 0 退出码
                mes = "程序异常退出（退出码 " + std::to_string(code) + "）";
                break;
            }
            return mes;
        }
        // 一份用户代码最多 64KB：正常题解连 5KB 都不到，
        // 超过这个量级基本是有人在拿判题机当网盘或者想撑爆磁盘
        static const size_t kMaxCodeBytes = 64 * 1024;
        static int ElapsedMs(const std::chrono::steady_clock::time_point &start)
        {
            return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now() - start)
                                        .count());
        }
        // 编译阶段：只做"写源码 + 编译"，跟运行完全分开。
        // 返回 0 成功；-1 代码为空；-4 代码过长；-2 写文件失败；-3 编译失败
        // compile_time_ms 是编译/语法检查墙钟耗时（含超时/失败）；未进入编译则为 0。
        static int Build(const std::string &code, std::string file_name, const std::string &run_dir,
                         const std::string &language, int *compile_time_ms = nullptr)
        {
            if (compile_time_ms != nullptr)
                *compile_time_ms = 0;
            if (code.size() == 0)
                return -1;
            if (code.size() > kMaxCodeBytes)
                return -4;
            if (language == "python3")
            {
                if (!FileUtil::WriteFile(PathUtil::PySrc(file_name), code))
                    return -2;
                const auto start = std::chrono::steady_clock::now();
                const bool ok = compiler::CompilePython(file_name, run_dir);
                if (compile_time_ms != nullptr)
                    *compile_time_ms = ElapsedMs(start);
                if (!ok)
                    return -3;
                return 0;
            }
            if (language != "cpp")
                return -1;
            if (!FileUtil::WriteFile(PathUtil::Src(file_name), code))
                return -2;
            const auto start = std::chrono::steady_clock::now();
            const bool ok = compiler::Compile(file_name, run_dir);
            if (compile_time_ms != nullptr)
                *compile_time_ms = ElapsedMs(start);
            if (!ok)
                return -3;
            return 0;
        }
        // 运行阶段：喂一组输入跑一次。返回 0 / 信号编号(128+n) / -2 内部错误
        static int RunOnce(const std::string &file_name, const std::string &input, int cpu_limit, int mem_limit,
                           const std::string &run_dir, const std::string &language,
                           int *time_ms = nullptr, int *mem_kb = nullptr, int *wall_time_ms = nullptr)
        {
            if (wall_time_ms != nullptr)
                *wall_time_ms = 0;
            // 把这次要喂给程序的输入落盘：run.hpp 会把它 dup2 到子进程的 fd 0。
            // 没传 input 时也要写一个空文件——要保证"文件一定存在"，读 stdin 的程序才有一个确定的 EOF，
            // 而不会因为 open 失败变成继承父进程的 stdin（那会把 compile_server 的终端输入吸走）。
            if (!FileUtil::WriteFile(PathUtil::StdIn(file_name), input))
            {
                LOG(ERROR) << "写入标准输入文件失败: " << PathUtil::StdIn(file_name) << "\n";
                return -2;
            }
            // Python 的解释器启动和 GC 开销远大于 C++，按题目上限放大；仍受沙箱和父进程墙钟兜底。
            int run_cpu = cpu_limit;
            int run_mem = mem_limit;
            if (language == "python3")
            {
                run_cpu = cpu_limit > 0 ? cpu_limit * 3 : cpu_limit;
                run_mem = mem_limit > 0 ? mem_limit * 2 : mem_limit;
            }
            const auto run_start = std::chrono::steady_clock::now();
            int run_code = Runner::Run(file_name, run_cpu, run_mem, run_dir, language, time_ms, mem_kb);
            if (wall_time_ms != nullptr)
                *wall_time_ms = ElapsedMs(run_start);
            if (run_code < 0)
                return -2;
            // Python 的内存上限由 RLIMIT_AS 触发时表现为 MemoryError + exit(1)，
            // 不是被 SIGKILL；这里把它归一成 MLE，避免前端显示成普通 RE。
            if (language == "python3" && run_code == 1)
            {
                std::string err;
                bool trun = false;
                ReadOutput(PathUtil::StdErr(file_name), &err, &trun);
                if (err.find("MemoryError") != std::string::npos)
                    run_code = 128 + SIGABRT;
                else if (err.find("Traceback (most recent call last)") != std::string::npos)
                    run_code = 2; // 顶层未捕获异常：函数式 tail 自己捕获方法内异常，这里兜底导入期/模块级异常
            }
            return run_code;
        }
        // 把一次运行的结果打包成一个 JSON 对象（status / reason / stdout / stderr）
        static Json::Value MakeResultValue(int status_code, const std::string &file_name,
                                           int time_ms = 0, int mem_kb = 0, int wall_time_ms = 0)
        {
            Json::Value v;
            v["status"] = status_code;
            v["reason"] = CodeToDesc(status_code, file_name);
            // 只有真的跑过才有意义：编译失败 / 内部错误时保持 0
            v["time"] = time_ms;
            v["memory"] = mem_kb;
            v["wall_time_ms"] = wall_time_ms;
            v["truncated"] = false;
            // 只要不是内部错误就把输出带回去：WA/TLE/MLE 的输出对用户排查同样有用
            if (status_code >= 0)
            {
                bool trun_out = false, trun_err = false;
                std::string _stdout;
                ReadOutput(PathUtil::StdOut(file_name), &_stdout, &trun_out);
                v["stdout"] = _stdout;

                std::string _stderr;
                ReadOutput(PathUtil::StdErr(file_name), &_stderr, &trun_err);
                v["stderr"] = _stderr;
                // 只有真截断过才为 true，前端/调度侧可以据此提示"输出只保留了一部分"
                v["truncated"] = (trun_out || trun_err);
            }
            return v;
        }
        // 并发满了时返回的结果：故意用 200 + status=-2，
        // 因为 oj_server 把"非 200"当成"这台机器可能挂了"去摘除重试，
        // 而"忙"是暂时的，过一会儿换个请求就好了，不该因此把机器下线。
        static std::string BusyJson()
        {
            Json::Value v;
            v["status"] = -2;
            v["reason"] = "判题机繁忙，请稍后重试";
            v["time"] = 0;
            v["memory"] = 0;
            v["compile_time_ms"] = 0;
            v["wall_time_ms"] = 0;
            return ToJson(v);
        }
        static std::string ToJson(const Json::Value &v)
        {
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "   ";
            std::unique_ptr<Json::StreamWriter> writer(builder.newStreamWriter());
            std::ostringstream oss;
            writer->write(v, &oss);
            return oss.str();
        }
        // 老接口：编译一次、跑一次（函数式判题走这条）
        static void Start(std::string &in_json, std::string *out_json)
        {
            Json::Value in_value;
            Json::Reader reader;
            reader.parse(in_json, in_value);
            std::string code = in_value["code"].asString();
            std::string input = in_value["input"].asString();
            int cpu_limit = in_value["cpu_limit"].asInt();
            int mem_limit = in_value["mem_limit"].asInt();
            std::string language = "cpp";
            if (in_value.isMember("language") && in_value["language"].isString())
                language = in_value["language"].asString();

            std::string run_dir;
            std::string file_name = PrepareRunFile(&run_dir);
            if (file_name.empty())
            {
                Json::Value v;
                v["status"] = -2;
                v["reason"] = "内部错误：创建运行目录失败";
                v["time"] = 0;
                v["memory"] = 0;
                v["compile_time_ms"] = 0;
                v["wall_time_ms"] = 0;
                *out_json = ToJson(v);
                return;
            }
            int compile_time_ms = 0;
            int status_code = Build(code, file_name, run_dir, language, &compile_time_ms);
            int time_ms = 0;
            int mem_kb = 0;
            int wall_time_ms = 0;
            if (status_code == 0)
                status_code = RunOnce(file_name, input, cpu_limit, mem_limit, run_dir, language,
                                      &time_ms, &mem_kb, &wall_time_ms);

            Json::Value result = MakeResultValue(status_code, file_name, time_ms, mem_kb, wall_time_ms);
            result["compile_time_ms"] = compile_time_ms;
            *out_json = ToJson(result);
            RemoveTempFile(file_name, run_dir);
        }
        // 新接口：编译一次、按顺序跑 N 组输入（ACM 判题走这条）。
        // 返回 {"status": 编译状态, "reason": ..., "results":[{status,reason,stdout,stderr}, ...]}
        // 编译失败时 status != 0，results 为空数组——编译失败跑 N 次是同一份错误，没必要重复。
        static void StartBatch(std::string &in_json, std::string *out_json)
        {
            Json::Value in_value;
            Json::Reader reader;
            Json::Value out_value;
            if (!reader.parse(in_json, in_value) || !in_value["inputs"].isArray())
            {
                out_value["status"] = -1;
                out_value["reason"] = "请求格式错误：缺少 inputs 数组";
                out_value["compile_time_ms"] = 0;
                out_value["wall_time_ms"] = 0;
                out_value["results"] = Json::Value(Json::arrayValue);
                *out_json = ToJson(out_value);
                return;
            }
            std::string code = in_value["code"].asString();
            int cpu_limit = in_value["cpu_limit"].asInt();
            int mem_limit = in_value["mem_limit"].asInt();
            std::string language = "cpp";
            if (in_value.isMember("language") && in_value["language"].isString())
                language = in_value["language"].asString();
            const Json::Value &inputs = in_value["inputs"];

            std::string run_dir;
            std::string file_name = PrepareRunFile(&run_dir);
            if (file_name.empty())
            {
                out_value["status"] = -2;
                out_value["reason"] = "内部错误：创建运行目录失败";
                out_value["compile_time_ms"] = 0;
                out_value["wall_time_ms"] = 0;
                out_value["results"] = Json::Value(Json::arrayValue);
                *out_json = ToJson(out_value);
                return;
            }
            int compile_time_ms = 0;
            int status_code = Build(code, file_name, run_dir, language, &compile_time_ms);
            out_value["status"] = status_code;
            out_value["reason"] = CodeToDesc(status_code, file_name);
            out_value["compile_time_ms"] = compile_time_ms;

            Json::Value results(Json::arrayValue);
            int max_wall_time_ms = 0;
            if (status_code == 0)
            {
                for (Json::ArrayIndex i = 0; i < inputs.size(); i++)
                {
                    int time_ms = 0;
                    int mem_kb = 0;
                    int wall_time_ms = 0;
                    int run_code = RunOnce(file_name, inputs[i].asString(), cpu_limit, mem_limit, run_dir, language,
                                           &time_ms, &mem_kb, &wall_time_ms);
                    if (wall_time_ms > max_wall_time_ms)
                        max_wall_time_ms = wall_time_ms;
                    results.append(MakeResultValue(run_code, file_name, time_ms, mem_kb, wall_time_ms));
                }
            }
            out_value["wall_time_ms"] = max_wall_time_ms;
            out_value["results"] = results;

            *out_json = ToJson(out_value);
            RemoveTempFile(file_name, run_dir);
        }
    };
}