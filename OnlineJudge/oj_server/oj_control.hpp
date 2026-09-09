#pragma once
#include <assert.h>
#include <iostream>
#include <vector>
#include <fstream>
#include <algorithm>
#include <mutex>
#include <jsoncpp/json/json.h>
#include "../comm/Log.hpp"
#include "../comm/Util.hpp"
#include "oj_model.hpp"
#include "oj_view.hpp"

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
        void Judge(const std::string &number, const std::string in_json, std::string *out_json)
        {
            Question q;
            // 根据number拿到题目信息
            model_.GetOneQuestion(number, &q);
            // 反序列化in_json,分离in_json信息
            Json::Reader reader;
            Json::Value in_value;
            reader.parse(in_json, in_value);
            std::string code = in_value["code"].asString();
            Json::Value compile_value;
            compile_value["code"] = code + "\n" + q.tail;
            compile_value["input"] = in_value["input"].asString();
            compile_value["cpu_limit"] = q.cpu_limit;
            compile_value["mem_limit"] = q.mem_limit;
            // 拼接完整代码交给后端机器处理

            Json::FastWriter writer;
            std::string compile_json = writer.write(compile_value);

            // 根据负载均衡选择主机,后端写入out_json完成输出

            while (true)
            {
                int id = 0;
                Machine *m;
                if (!loadblance_.SmartChoice(&id, &m))
                {
                    break;
                }
                LOG(INFO) << "选择主机成功，主机Id：" << id << "，详情：" << m->ip << m->port << "\n";
                httplib::Client cli(m->ip, m->port);
                m->IncLoad();
                if (auto res = cli.Post("/compile_and_run", compile_json, "application/json;charset=utf-8"))
                {
                    if (res->status == 200)
                    {
                        *out_json = res->body;
                        m->DecLoad();
                        LOG(INFO) << "请求编译和运行服务成功...\n";
                        break;
                    }
                    m->DecLoad();
                }
                else
                {
                    LOG(ERROR) << "请求主机：" << m->ip << " " << m->port << "失败\n";
                    LOG(ERROR) << "请求主机：" << m->ip << ":" << m->port
                               << " 失败，底层错误码(Error Code): " << static_cast<int>(res.error()) << std::endl;
                    m->DecLoad();
                    loadblance_.OfflineMachine(id);
                    loadblance_.ShowMachines();
                }
            }
        }

    private:
        LoadBlance loadblance_;
    };
}