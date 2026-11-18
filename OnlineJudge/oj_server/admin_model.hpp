#pragma once
// 管理端的题库视图模型（P3：只读列表 + 一致性自检）
//
// 为什么需要"自检"：P2 之后题目数据分成两半——
//   元数据在 MySQL 的 problem 表，正文/用例在 questions/N/ 目录。
// 两半之间没有任何外键约束，所以完全可能出现"库里有题、目录没文件"或者"目录还在、库里已经把题删了"。
// 管理页面必须把这种不一致**显式暴露**出来，而不是等判题时报一个看不懂的错误。
//
// 这里只读不写：P3 不提供任何修改入口。

#include <string>
#include <vector>
#include <set>
#include <cstdio>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include "../comm/Log.hpp"
#include "problem_model.hpp"

namespace ns_admin_model
{
    using namespace ns_log;
    using ns_problem_model::Problem;
    using ns_problem_model::ProblemModel;

    const std::string kQuestionsDir = "./questions/";
    const std::string kLegacyList = "./questions/questions.list";

    // 一行 = 一道题 + 它在磁盘上的健康状态
    struct AdminProblemRow
    {
        Problem p;                      // 元数据（来自 problem 表）
        bool dir_ok = false;            // questions/N/ 是否存在
        bool desc_ok = false;           // desc.txt 可读
        bool header_ok = false;         // header.cpp 可读
        bool tail_ok = false;           // tail.cpp 可读
        int case_in = 0;                // ACM 用例 .in 个数
        int case_out = 0;               // ACM 用例 .out 个数
        bool in_legacy_list = false;    // 已退役的 questions.list 里是否还有它（迁移核对用）
        std::vector<std::string> issues;
    };

    class AdminModel
    {
    public:
        // 列出全部题目（含已下线）并做一致性检查。
        // orphan_dirs：questions/ 下有目录、problem 表里没有的题号
        // legacy_only：questions.list 里有、problem 表里没有的题号（迁移漏题会出现在这里）
        bool ListProblems(std::vector<AdminProblemRow> *rows,
                          std::vector<std::string> *orphan_dirs,
                          std::vector<std::string> *legacy_only)
        {
            std::vector<Problem> problems;
            if (!problem_model_.List(&problems, true)) // true：已下线的也要看得到
            {
                LOG(ERROR) << "管理端读取 problem 表失败\n";
                return false;
            }

            std::set<std::string> db_numbers;
            for (const auto &p : problems)
                db_numbers.insert(p.number);

            std::set<std::string> legacy = ReadLegacyList();

            for (const auto &p : problems)
            {
                AdminProblemRow row;
                row.p = p;
                row.in_legacy_list = (legacy.count(p.number) > 0);
                CheckFiles(&row);
                rows->push_back(row);
            }

            // questions/ 下的数字目录，若表里没有 → 孤儿目录
            std::set<std::string> disk = ListQuestionDirs();
            for (const auto &n : disk)
                if (db_numbers.count(n) == 0)
                    orphan_dirs->push_back(n);

            // 已退役的清单里还有、但表里没有 → 迁移漏题
            for (const auto &n : legacy)
                if (db_numbers.count(n) == 0)
                    legacy_only->push_back(n);

            return true;
        }

        // 题库里的一道题在磁盘上是否齐全（P4 新增题目时也用同一套判定）
        static void CheckFiles(AdminProblemRow *row)
        {
            const std::string dir = kQuestionsDir + row->p.number + "/";
            struct stat st;
            row->dir_ok = (stat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode));
            if (!row->dir_ok)
            {
                row->issues.push_back("目录缺失");
                return; // 目录都没有，后面的文件检查没有意义
            }

            row->desc_ok = Readable(dir + "desc.txt");
            row->header_ok = Readable(dir + "header.cpp");
            if (!row->desc_ok)
                row->issues.push_back("缺 desc.txt");
            if (!row->header_ok)
                row->issues.push_back("缺 header.cpp");

            // 函数式判题靠服务端拼 header + tail 注入测试用例，tail.cpp 必须有；
            // ACM 题是"读 stdin、比对 stdout"，服务端不拼 tail，所以它压根不需要这个文件。
            if (row->p.mode != "acm")
            {
                row->tail_ok = Readable(dir + "tail.cpp");
                if (!row->tail_ok)
                    row->issues.push_back("缺 tail.cpp");
            }

            if (row->p.mode == "acm")
            {
                CountCases(dir + "cases/", &row->case_in, &row->case_out);
                if (row->case_in == 0)
                    row->issues.push_back("ACM 题没有用例");
                else if (row->case_in != row->case_out)
                    row->issues.push_back("用例 in/out 数量不一致");
            }
        }

    private:
        static bool Readable(const std::string &path)
        {
            struct stat st;
            return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(path.c_str(), R_OK) == 0;
        }

        static void CountCases(const std::string &dir, int *in, int *out)
        {
            *in = 0;
            *out = 0;
            DIR *d = opendir(dir.c_str());
            if (d == nullptr)
                return;
            struct dirent *e = nullptr;
            while ((e = readdir(d)) != nullptr)
            {
                std::string name = e->d_name;
                if (name.size() > 3 && name.compare(name.size() - 3, 3, ".in") == 0)
                    ++(*in);
                else if (name.size() > 4 && name.compare(name.size() - 4, 4, ".out") == 0)
                    ++(*out);
            }
            closedir(d);
        }

        static std::set<std::string> ListQuestionDirs()
        {
            std::set<std::string> out;
            DIR *d = opendir(kQuestionsDir.c_str());
            if (d == nullptr)
                return out;
            struct dirent *e = nullptr;
            while ((e = readdir(d)) != nullptr)
            {
                std::string name = e->d_name;
                if (name.empty() || name == "." || name == "..")
                    continue;
                bool all_digit = true;
                for (char c : name)
                    if (c < '0' || c > '9')
                    {
                        all_digit = false;
                        break;
                    }
                if (all_digit)
                    out.insert(name);
            }
            closedir(d);
            return out;
        }

        // questions.list 已经退役（代码不再用它判题），只留作"迁移是否完整"的对照
        static std::set<std::string> ReadLegacyList()
        {
            std::set<std::string> out;
            FILE *fp = fopen(kLegacyList.c_str(), "r");
            if (fp == nullptr)
                return out;
            char line[512];
            while (fgets(line, sizeof(line), fp) != nullptr)
            {
                std::string s(line);
                size_t sp = s.find(' ');
                std::string num = (sp == std::string::npos) ? "" : s.substr(0, sp);
                if (num.empty())
                    continue;
                bool all_digit = true;
                for (char c : num)
                    if (c < '0' || c > '9')
                    {
                        all_digit = false;
                        break;
                    }
                if (all_digit)
                    out.insert(num);
            }
            fclose(fp);
            return out;
        }

        ProblemModel problem_model_;
    };
}
