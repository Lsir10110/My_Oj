#pragma once
#include <assert.h>
#include <iostream>
#include <vector>
#include <fstream>
#include <algorithm>
#include <mutex>
#include <signal.h>
#include <jsoncpp/json/json.h>
#include "../comm/Log.hpp"
#include "../comm/Util.hpp"
#include "oj_model.hpp"
#include "oj_view.hpp"
#include "submission_model.hpp"

namespace ns_control
{
    using namespace ns_view;
    using namespace ns_model;
    using namespace ns_log;
    Model model_;
    View view_;
    class Machine
    {
    public:
        Machine() : ip(""), port(0), load(0), mtx(nullptr) {}
        ~Machine() {}

    public:
        void IncLoad()
        {
            if (mtx)
                mtx->lock();
            load++;
            if (mtx)
                mtx->unlock();
        }
        void ResetLoad()
        {
            if (mtx)
                mtx->lock();
            load = 0;
            if (mtx)
                mtx->unlock();
        }
        void DecLoad()
        {
            if (mtx)
                mtx->lock();
            load--;
            if (mtx)
                mtx->unlock();
        }
        uint64_t Load()
        {
            uint64_t _load = 0;
            if (mtx)
                mtx->lock();
            _load = load;
            if (mtx)
                mtx->unlock();
            return _load;
        }

    public:
        std::string ip;
        int port;
        uint64_t load;
        std::mutex *mtx;
    };
    const std::string service_machine = "./conf/service_machine.conf";
    class LoadBlance
    {
    public:
        LoadBlance()
        {
            LOG(DEBUG) << "加载机器...\n";
            assert(LoadConf(service_machine));
            LOG(INFO) << "加载" << service_machine << "成功" << "\n";
        }
        ~LoadBlance() {}

    public:
        bool LoadConf(const std::string &machine_list)
        {
            std::ifstream in(machine_list);
            if (!in.is_open())
            {
                LOG(FATAL) << "加载" << machine_list << "失败" << "\n";
                return false;
            }
            std::string line;
            std::vector<std::string> tokens;
            while (getline(in, line))
            {
                StringUtil::SplitString(line, &tokens, ":");
                Machine m;
                m.ip = tokens[0];
                m.port = std::atoi(tokens[1].c_str());
                m.load = 0;
                m.mtx = new std::mutex();

                online_machines.push_back(machines.size());
                machines.push_back(m);
            }
            in.close();
            return true;
        }
        bool SmartChoice(int *id, Machine **m)
        {
            // 采用轮询方式进行主机调度
            mtx.lock();
            if (online_machines.size() == 0)
            {
                mtx.unlock();
                LOG(FATAL) << "后端主机已经全部离线\n";
                return false;
            }
            *id = online_machines[0];
            *m = &machines[online_machines[0]];
            uint64_t min_load = machines[online_machines[0]].Load();
            for (int i = 0; i < online_machines.size(); i++)
            {
                uint64_t tem_load = machines[online_machines[i]].Load();
                if (tem_load < min_load)
                {
                    min_load = tem_load;
                    *id = online_machines[i];
                    *m = &machines[online_machines[i]];
                }
            }
            mtx.unlock();
            return true;
        }
        void OfflineMachine(int id)
        {
            mtx.lock();
            for (auto iter = online_machines.begin(); iter != online_machines.end(); iter++)
            {
                if (*iter == id)
                {
                    machines[*iter].ResetLoad();
                    offline_machines.push_back(*iter);
                    online_machines.erase(iter);
                    break;
                }
            }
            mtx.unlock();
        }
        void OnlineMachine()
        {
            mtx.lock();
            online_machines.insert(online_machines.end(), offline_machines.begin(), offline_machines.end());
            offline_machines.erase(offline_machines.begin(), offline_machines.end());
            mtx.unlock();
            LOG(INFO) << "全部主机重新上线！\n";
        }
        // for test
        void ShowMachines()
        {
            mtx.lock();
            std::cout << "当前在线主机：";
            for (auto iter : online_machines)
            {
                std::cout << iter << " ";
            }
            std::cout << std::endl;
            std::cout << "当前离线主机：";
            for (auto iter : offline_machines)
            {
                std::cout << iter << " ";
            }
            std::cout << std::endl;
            mtx.unlock();
        }

    private:
        std::vector<Machine> machines;

        std::vector<int> online_machines;

        std::vector<int> offline_machines;

        std::mutex mtx;
    };
    class Control
    {
    public:
        Control()
        {
        }
        ~Control()
        {
        }
        void Recovery()
        {
            loadblance_.OnlineMachine();
        }
        bool AllQuestions(std::string *html)
        {
            bool ret = true;
            std::vector<Question> all;
            if (model_.GeyAllQuestions(&all))
            {
                sort(all.begin(), all.end(), [](const Question &q1, const Question &q2)
                     { return std::atoi(q1.number.c_str()) < std::atoi(q2.number.c_str()); });
                view_.AllExpandHtml(all, html);
            }
            else
            {
                ret = false;
            }
            return ret;
        }
        // 提交记录列表页（公开榜单语义：不要求登录，未登录也能看）
        bool AllSubmissions(std::string *html)
        {
            std::vector<ns_submission_model::SubmissionRow> rows;
            if (!submission_model_.ListRecent(50, &rows))
                return false;
            return view_.SubmissionsExpandHtml(rows, html);
        }
        // 单次提交详情页（公开，不要求登录）
        bool OneSubmission(const std::string &id_str, std::string *html)
        {
            uint64_t id = std::strtoull(id_str.c_str(), nullptr, 10);
            ns_submission_model::Submission s;
            if (!submission_model_.GetById(id, &s))
                return false; // 没有这条记录
            return view_.SubmissionExpandHtml(s, html);
        }
        bool OneQuestion(std::string &number, std::string *html)
        {
            bool ret = true;
            Question q;
            if (model_.GetOneQuestion(number, &q))
            {
                view_.OneExpandHtml(q, html);
            }
            else
            {
                ret = false;
            }
            return ret;
        }
        /*
        status 约定（compile_server 与 oj_server 共用）：
          0    程序正常结束
         -1    请求侧错误（提交代码为空 / 题目不存在 / 请求格式不对）
         -2    内部错误（判题机不可用 / 返回体无法解析）
         -3    编译错误
         >0    进程被信号终止，数值即信号编号（如 24 = SIGXCPU）
        */
        /*
        判题结论（verdict）取值：
          AC  通过        WA  答案错误（有测试用例没过）
          CE  编译错误    TLE 运行超时
          MLE 内存超限    RE  运行错误（崩溃 / 除零 / 段错误）
          SE  系统内部错误（题目不存在 / 判题机不可用）

        status 与 verdict 的对应（compile_server 用 shell 约定上报状态）：
          0        -> AC    程序自己 return 0
          1        -> WA    tail.cpp 的约定：有测试用例没过就 return 1
          2~127    -> RE    程序自己返回了其它非 0 退出码
          128+n    -> TLE/MLE/RE  被信号 n 杀死（152=SIGXCPU，134=SIGABRT）
        */
        // 把 status 翻译成统一的判题结论，后续提交记录、前端都只认这个字段
        static std::string ToVerdict(int status)
        {
            if (status == 0)
                return "AC";
            if (status == -3)
                return "CE";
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
        // 构造一条"判题失败"的结果，字段与 compile_server 的正常返回保持一致
        static std::string MakeJudgeError(int status, const std::string &reason)
        {
            Json::Value value;
            value["status"] = status;
            value["reason"] = reason;
            value["stdout"] = "";
            value["stderr"] = "";
            value["verdict"] = ToVerdict(status);
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            return Json::writeString(builder, value);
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
            Json::StreamWriterBuilder builder;
            builder["emitUTF8"] = true;
            builder["indentation"] = "";
            return Json::writeString(builder, value);
        }
        void Judge(uint64_t user_id, const std::string &number, const std::string in_json, std::string *out_json)
        {
            // 0. 题目必须存在：否则 q.tail 为空，会把一份"没有任何测试"的代码当成正常题目判
            Question q;
            if (!model_.GetOneQuestion(number, &q))
            {
                *out_json = MakeJudgeError(-1, "题目 " + number + " 不存在");
                LOG(WARNING) << "判题失败：题目 " << number << " 不存在\n";
                return;
            }

            // 1. 反序列化请求，拼出交给后端的完整代码
            Json::Reader reader;
            Json::Value in_value;
            if (!reader.parse(in_json, in_value) || !in_value.isMember("code"))
            {
                *out_json = MakeJudgeError(-1, "请求格式错误：缺少 code 字段");
                LOG(WARNING) << "判题失败：请求体缺少 code 字段\n";
                return;
            }
            std::string code = in_value["code"].asString();
            Json::Value compile_value;
            compile_value["code"] = code + "\n" + q.tail;
            compile_value["input"] = in_value["input"].asString();
            compile_value["cpu_limit"] = q.cpu_limit;
            compile_value["mem_limit"] = q.mem_limit;

            Json::FastWriter writer;
            std::string compile_json = writer.write(compile_value);

            // 2. 依次尝试后端机器；失败次数有上限，避免对着一台坏机器无限重试
            const int kMaxRetry = 3;
            bool done = false;
            for (int retry = 1; retry <= kMaxRetry && !done; retry++)
            {
                int id = 0;
                Machine *m = nullptr;
                if (!loadblance_.SmartChoice(&id, &m))
                {
                    LOG(ERROR) << "没有在线的判题机\n";
                    break;
                }
                LOG(INFO) << "选择主机成功，主机Id：" << id << "，详情：" << m->ip << ":" << m->port
                          << "（第 " << retry << " 次尝试）\n";

                httplib::Client cli(m->ip, m->port);
                cli.set_connection_timeout(2, 0); // 连不上就别傻等
                cli.set_read_timeout(15, 0);      // 判题含编译，给 15s

                m->IncLoad();
                auto res = cli.Post("/compile_and_run", compile_json, "application/json;charset=utf-8");
                if (res)
                {
                    if (res->status == 200)
                    {
                        *out_json = AddVerdict(res->body);
                        done = true;
                        RecordSubmission(user_id, number, code, q, *out_json);
                        LOG(INFO) << "请求编译和运行服务成功...\n";
                    }
                    else
                    {
                        LOG(ERROR) << "主机 " << m->ip << ":" << m->port
                                   << " 返回 HTTP " << res->status << "\n";
                    }
                    m->DecLoad();
                }
                else
                {
                    LOG(ERROR) << "请求主机：" << m->ip << ":" << m->port
                               << " 失败，底层错误码(Error Code): " << static_cast<int>(res.error()) << "\n";
                    m->DecLoad();
                    loadblance_.OfflineMachine(id); // 连接不上 -> 立即摘除，交给 Recovery 恢复
                    loadblance_.ShowMachines();
                }
            }

            // 3. 重试用尽仍没有结果，给前端一个明确答复，而不是空字符串
            if (!done)
            {
                *out_json = MakeJudgeError(-2, "判题服务暂时不可用，请稍后重试");
                LOG(ERROR) << "判题失败：重试 " << kMaxRetry << " 次后仍无可用结果\n";
            }
        }

    private:
        // 把一次判题结果写进 submission 表。失败只记日志，不影响本次返回给用户的结果。
        void RecordSubmission(uint64_t user_id, const std::string &number,
                              const std::string &code, const Question &q,
                              const std::string &result_json)
        {
            Json::Value value;
            Json::Reader reader;
            if (!reader.parse(result_json, value))
            {
                LOG(ERROR) << "提交记录落库失败：判题结果无法解析\n";
                return;
            }
            ns_submission_model::Submission s;
            s.user_id = user_id;
            s.question_number = number;
            s.verdict = value.get("verdict", "SE").asString();
            s.status = value.get("status", -2).asInt();
            s.cpu_limit = q.cpu_limit;
            s.mem_limit = q.mem_limit;
            s.code = code;
            s.stdout_text = value.get("stdout", "").asString();
            s.stderr_text = value.get("stderr", "").asString();
            long long id = submission_model_.Insert(s);
            if (id > 0)
                LOG(INFO) << "提交记录已落库，id=" << id << "，verdict=" << s.verdict << "\n";
        }

        LoadBlance loadblance_;
        ns_submission_model::SubmissionModel submission_model_;
    };
}