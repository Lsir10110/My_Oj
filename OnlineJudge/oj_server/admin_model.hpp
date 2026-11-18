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
#include <sys/types.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <algorithm>
#include "../comm/Log.hpp"
#include "../comm/Util.hpp"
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

    // 新增题目时提交上来的原始内容（校验在 admin_control 里做，这里只管落盘）
    struct NewProblem
    {
        std::string title;
        std::string star;
        std::string mode = "func";
        std::string desc;
        std::string header;
        std::string tail;
        std::string cases; // ACM 用例原文，格式见 ParseCases()
        int cpu_limit = 1;
        int mem_limit = 30000;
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

        // 新增题目（P4）。
        // 顺序刻意是「先落文件、后落库」：中途失败最多留下一个孤儿目录（P3 的自检能发现、能删），
        // 反过来会先出现一道"表里有、一打开就报错"的题，比孤儿目录更难收拾。
        bool CreateProblem(const NewProblem &np, std::string *err, std::string *new_number)
        {
            std::lock_guard<std::mutex> lock(create_mtx_); // 题号分配必须串行

            int max_number = 0;
            if (!problem_model_.MaxNumber(&max_number))
            {
                *err = "读取当前最大题号失败";
                return false;
            }
            const std::string number = std::to_string(max_number + 1);
            const std::string dir = kQuestionsDir + number + "/";

            struct stat st;
            if (stat(dir.c_str(), &st) == 0)
            {
                *err = "目录 questions/" + number + "/ 已存在，请稍后重试";
                return false;
            }

            // 1) 先在临时文件上做语法检查：模板/测试代码编译不过的话，不该落进题库
            std::string check_err;
            if (!SyntaxCheck(np, &check_err))
            {
                *err = "代码编译失败（模板与测试代码拼起来必须能通过编译）：\n" + check_err;
                return false;
            }

            // 2) 建目录、写正文
            if (mkdir(dir.c_str(), 0755) != 0)
            {
                *err = "创建目录失败：questions/" + number + "/";
                return false;
            }

            std::vector<std::string> written;
            if (!WriteAll(dir, np, &written, err))
            {
                RemoveCreated(dir, written);
                return false;
            }

            // 3) 最后写库
            Problem p;
            p.number = number;
            p.title = np.title;
            p.star = np.star;
            p.cpu_limit = np.cpu_limit;
            p.mem_limit = np.mem_limit;
            p.mode = np.mode;
            p.status = 0;
            std::string db_err;
            if (!problem_model_.Insert(p, &db_err))
            {
                RemoveCreated(dir, written);
                *err = "写入 problem 表失败：" + db_err;
                return false;
            }

            *new_number = number;
            LOG(INFO) << "新增题目 #" << number << " " << np.title << "\n";
            return true;
        }

        // 读取一道题用于编辑：元数据来自表、正文来自文件、ACM 用例拼回文本
        bool LoadForEdit(const std::string &number, NewProblem *np, std::string *err)
        {
            Problem p;
            if (!problem_model_.GetByNumber(number, &p))
            {
                *err = "题目 #" + number + " 不存在或已下线";
                return false;
            }
            np->title = p.title;
            np->star = p.star;
            np->cpu_limit = p.cpu_limit;
            np->mem_limit = p.mem_limit;
            np->mode = p.mode;

            const std::string dir = kQuestionsDir + number + "/";
            ns_util::FileUtil::ReadFile(dir + "desc.txt", &np->desc, true);
            ns_util::FileUtil::ReadFile(dir + "header.cpp", &np->header, true);
            if (p.mode != "acm")
                ns_util::FileUtil::ReadFile(dir + "tail.cpp", &np->tail, true);
            else
                np->cases = CasesToText(dir + "cases/");
            return true;
        }

        // 编辑题目（P5）。题号不可变；文件用"写临时文件 + rename"逐个原子替换，
        // 中途失败最多是"部分文件已更新"，不会出现写了一半的文件。
        bool UpdateProblem(const std::string &number, const NewProblem &np, std::string *err)
        {
            std::lock_guard<std::mutex> lock(create_mtx_); // 与新增共用一把锁：文件与表的一致性

            Problem exist;
            if (!problem_model_.GetByNumber(number, &exist))
            {
                *err = "题目 #" + number + " 不存在或已下线";
                return false;
            }

            std::string check_err;
            if (!SyntaxCheck(np, &check_err))
            {
                *err = "代码编译失败（模板与测试代码拼起来必须能通过编译）：\n" + check_err;
                return false;
            }

            const std::string dir = kQuestionsDir + number + "/";
            struct stat st;
            if (stat(dir.c_str(), &st) != 0 && mkdir(dir.c_str(), 0755) != 0)
            {
                *err = "题目目录不存在且无法创建：questions/" + number + "/";
                return false;
            }

            auto write_atomic = [&](const std::string &name, const std::string &content) -> bool
            {
                std::string final_path = dir + name;
                std::string tmp = final_path + ".tmp";
                if (!ns_util::FileUtil::WriteFile(tmp, content))
                {
                    *err = "写入文件失败：" + tmp;
                    return false;
                }
                if (std::rename(tmp.c_str(), final_path.c_str()) != 0)
                {
                    unlink(tmp.c_str());
                    *err = "替换文件失败：" + final_path;
                    return false;
                }
                return true;
            };

            if (!write_atomic("desc.txt", np.desc))
                return false;
            if (!write_atomic("header.cpp", np.header))
                return false;

            if (np.mode == "acm")
            {
                auto cases = ParseCases(np.cases);
                if (cases.empty())
                {
                    *err = "ACM 题至少需要一组用例";
                    return false;
                }
                std::string cases_dir = dir + "cases/";
                struct stat cst;
                if (stat(cases_dir.c_str(), &cst) != 0 && mkdir(cases_dir.c_str(), 0755) != 0)
                {
                    *err = "创建用例目录失败";
                    return false;
                }
                for (size_t i = 0; i < cases.size(); i++)
                {
                    std::string idx = std::to_string(i + 1);
                    if (!write_atomic("cases/" + idx + ".in", cases[i].first) ||
                        !write_atomic("cases/" + idx + ".out", cases[i].second))
                        return false;
                }
                RemoveStaleCases(cases_dir, cases.size());
                unlink((dir + "tail.cpp").c_str()); // acm 不再需要 tail
            }
            else
            {
                if (!write_atomic("tail.cpp", np.tail))
                    return false;
                RemoveCasesDir(dir + "cases/"); // func 不再需要用例
            }

            Problem p;
            p.number = number;
            p.title = np.title;
            p.star = np.star;
            p.cpu_limit = np.cpu_limit;
            p.mem_limit = np.mem_limit;
            p.mode = np.mode;
            std::string db_err;
            if (!problem_model_.Update(number, p, &db_err))
            {
                *err = "更新 problem 表失败：" + db_err;
                return false;
            }

            LOG(INFO) << "编辑题目 #" << number << " " << np.title << "\n";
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

        // 把 ACM 用例原文拆成 (输入, 输出) 列表。
        // 格式：每个用例 = 输入若干行 + 一行 "---" + 输出若干行；用例之间用一行 "===" 分隔。
        // 之所以用文本格式而不是多个文件上传框，是因为 httplib 的多文件表单解析要额外写一堆代码，
        // 而这一版的目标是"先能录进去"，用例的可视化管理留给 P7。
        static std::vector<std::pair<std::string, std::string>> ParseCases(const std::string &raw)
        {
            std::vector<std::pair<std::string, std::string>> out;
            std::istringstream in(raw);
            std::string line;
            std::string cur_in, cur_out;
            bool in_output = false;
            bool has_input = false;
            while (std::getline(in, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (line == "---")
                {
                    in_output = true;
                    continue;
                }
                if (line == "===")
                {
                    if (has_input)
                        out.push_back(std::make_pair(cur_in, cur_out));
                    cur_in.clear();
                    cur_out.clear();
                    in_output = false;
                    has_input = false;
                    continue;
                }
                if (in_output)
                    cur_out += line + "\n";
                else
                {
                    if (!line.empty())
                        has_input = true;
                    cur_in += line + "\n";
                }
            }
            if (has_input)
                out.push_back(std::make_pair(cur_in, cur_out));
            return out;
        }

        // g++ -fsyntax-only：只查语法，不产出可执行文件，几十毫秒的事
        static bool SyntaxCheck(const NewProblem &np, std::string *out)
        {
            std::string src = np.header;
            if (np.mode != "acm")
                src += "\n" + np.tail; // 函数式判题就是这样拼的，检查的必须是最终形态

            char base[] = "/tmp/oj_new_XXXXXX";
            int fd = mkstemp(base);
            if (fd < 0)
            {
                *out = "无法创建临时文件";
                return false;
            }
            close(fd);
            std::string path = base;
            std::string cpp = path + ".cpp";
            std::string log = path + ".log";
            std::rename(path.c_str(), cpp.c_str());

            if (!ns_util::FileUtil::WriteFile(cpp, src))
            {
                unlink(cpp.c_str());
                *out = "无法写入临时文件";
                return false;
            }

            std::string cmd = "g++ -fsyntax-only -D COMPILER_ONLINE -std=c++11 '" + cpp + "' > '" + log + "' 2>&1";
            int rc = system(cmd.c_str());

            std::string detail;
            std::ifstream fin(log);
            if (fin.is_open())
            {
                std::stringstream ss;
                ss << fin.rdbuf();
                detail = ss.str();
            }
            fin.close();
            unlink(cpp.c_str());
            unlink(log.c_str());

            if (rc != 0)
            {
                const size_t kMaxShow = 4000;
                if (detail.size() > kMaxShow)
                    detail = detail.substr(0, kMaxShow) + "\n...（编译输出过长，已截断）";
                *out = detail;
                return false;
            }
            return true;
        }

        bool WriteAll(const std::string &dir, const NewProblem &np, std::vector<std::string> *written, std::string *err)
        {
            auto write = [&](const std::string &name, const std::string &content) -> bool
            {
                std::string path = dir + name;
                if (!ns_util::FileUtil::WriteFile(path, content))
                {
                    *err = "写入文件失败：" + path;
                    return false;
                }
                written->push_back(path);
                return true;
            };

            if (!write("desc.txt", np.desc))
                return false;
            if (!write("header.cpp", np.header))
                return false;
            if (np.mode != "acm" && !write("tail.cpp", np.tail))
                return false;

            if (np.mode == "acm")
            {
                auto cases = ParseCases(np.cases);
                if (cases.empty())
                {
                    *err = "ACM 题至少需要一组用例";
                    return false;
                }
                std::string cases_dir = dir + "cases/";
                if (mkdir(cases_dir.c_str(), 0755) != 0)
                {
                    *err = "创建用例目录失败";
                    return false;
                }
                for (size_t i = 0; i < cases.size(); i++)
                {
                    std::string idx = std::to_string(i + 1);
                    if (!write("cases/" + idx + ".in", cases[i].first))
                        return false;
                    if (!write("cases/" + idx + ".out", cases[i].second))
                        return false;
                }
            }
            return true;
        }

        // 落库失败时把刚建的文件与目录撤掉，避免留下"半个题目"
        static void RemoveCreated(const std::string &dir, const std::vector<std::string> &written)
        {
            for (const auto &p : written)
                unlink(p.c_str());
            rmdir((dir + "cases/").c_str()); // 不存在时失败，忽略
            rmdir(dir.c_str());
        }

        // 用例文本：case1.in + "---" + case1.out + "===" + case2.in ...
        static std::string CasesToText(const std::string &cases_dir)
        {
            std::vector<int> idx;
            DIR *d = opendir(cases_dir.c_str());
            if (d == nullptr)
                return "";
            struct dirent *e = nullptr;
            while ((e = readdir(d)) != nullptr)
            {
                std::string name = e->d_name;
                if (name.size() > 3 && name.compare(name.size() - 3, 3, ".in") == 0)
                    idx.push_back(std::atoi(name.substr(0, name.size() - 3).c_str()));
            }
            closedir(d);
            std::sort(idx.begin(), idx.end());

            std::string out;
            for (size_t i = 0; i < idx.size(); i++)
            {
                std::string in, expect;
                ns_util::FileUtil::ReadFile(cases_dir + std::to_string(idx[i]) + ".in", &in, true);
                ns_util::FileUtil::ReadFile(cases_dir + std::to_string(idx[i]) + ".out", &expect, true);
                if (i > 0)
                    out += "===\n";
                out += in;
                out += "---\n";
                out += expect;
            }
            return out;
        }

        // 用例数量变少时，把多出来的 N.in/N.out 删掉，否则旧用例会混进判题
        static void RemoveStaleCases(const std::string &cases_dir, size_t keep)
        {
            DIR *d = opendir(cases_dir.c_str());
            if (d == nullptr)
                return;
            struct dirent *e = nullptr;
            std::vector<std::string> stale;
            while ((e = readdir(d)) != nullptr)
            {
                std::string name = e->d_name;
                if (name == "." || name == "..")
                    continue;
                size_t dot = name.find_last_of('.');
                if (dot == std::string::npos)
                    continue;
                std::string base = name.substr(0, dot);
                std::string ext = name.substr(dot);
                if (ext != ".in" && ext != ".out")
                    continue;
                bool all_digit = !base.empty();
                for (char c : base)
                    if (c < '0' || c > '9')
                    {
                        all_digit = false;
                        break;
                    }
                if (all_digit && static_cast<size_t>(std::atoi(base.c_str())) > keep)
                    stale.push_back(cases_dir + name);
            }
            closedir(d);
            for (const auto &p : stale)
                unlink(p.c_str());
        }

        static void RemoveCasesDir(const std::string &cases_dir)
        {
            DIR *d = opendir(cases_dir.c_str());
            if (d == nullptr)
                return;
            struct dirent *e = nullptr;
            std::vector<std::string> files;
            while ((e = readdir(d)) != nullptr)
            {
                std::string name = e->d_name;
                if (name != "." && name != "..")
                    files.push_back(cases_dir + name);
            }
            closedir(d);
            for (const auto &p : files)
                unlink(p.c_str());
            rmdir(cases_dir.c_str());
        }

        ProblemModel problem_model_;
        std::mutex create_mtx_;
    };
}
