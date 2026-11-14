#pragma once
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>
#include <fstream>
#include <assert.h>
#include "../comm/Log.hpp"
#include "../comm/Util.hpp"
namespace ns_model
{
    using namespace ns_util;
    using namespace ns_log;
    struct Question
    {
        std::string number;
        std::string title;
        std::string star;
        int cpu_limit;
        int mem_limit;
        std::string desc;
        std::string hander;
        std::string tail;
        // 判题模式：func（函数式，默认，尾部拼 tail.cpp 里的测试）/ acm（程序式，读 stdin、比标准输出）
        std::string mode;
    };
    const std::string question_list = "./questions/questions.list";
    const std::string questions_path = "./questions/";
    class Model
    {
    public:
        Model()
        {
            assert(LoadQuestionList(question_list));
        }
        bool LoadQuestionList(const std::string &question_list)
        {
            std::ifstream in(question_list);
            if (!in.is_open())
            {
                LOG(FATAL) << "题库加载失败，请检查是否存在题库文件\n";
                return false;
            }
            std::string line;
            while (getline(in, line))
            {
                std::vector<std::string> tokens;
                StringUtil::SplitString(line, &tokens, " ");
                // 前 5 列必填，第 6 列 mode 可选（不写就是 func，老题库文件不用动）
                if (tokens.size() < 5)
                {
                    LOG(WARNING) << "加载部分题目失败，请检查文件格式\n";
                    continue;
                }
                // 1 判断回文数 简单 1 30000 [func|acm]
                Question q;
                q.number = tokens[0];
                q.title = tokens[1];
                q.star = tokens[2];
                q.cpu_limit = atoi(tokens[3].c_str());
                q.mem_limit = atoi(tokens[4].c_str());
                q.mode = (tokens.size() >= 6) ? tokens[5] : "func";
                std::string path = questions_path + q.number + "/";
                FileUtil::ReadFile(path + "desc.txt", &(q.desc), true);
                FileUtil::ReadFile(path + "header.cpp", &(q.hander), true);
                FileUtil::ReadFile(path + "tail.cpp", &(q.tail), true);
                questions.insert({q.number, q});
            }
            LOG(INFO) << "加载题库成功\n";
            in.close();
            return true;
        }
        bool GeyAllQuestions(std::vector<Question> *out)
        {
            if (questions.size() == 0)
            {
                LOG(ERROR) << "用户获取题库失败\n";
                return false;
            }
            for (const auto &q : questions)
            {
                out->push_back(q.second);
            }
            return true;
        }
        bool GetOneQuestion(const std::string &number, Question *q)
        {
            const auto &iter = questions.find(number);
            if (iter == questions.end())
            {
                LOG(WARNING) << "用户获取题目" << number << "失败\n";
                return false;
            }
            (*q) = iter->second;
            return true;
        }
        ~Model()
        {
        }

    private:
        std::unordered_map<std::string, Question> questions;
    };
}