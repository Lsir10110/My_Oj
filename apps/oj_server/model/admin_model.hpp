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
#include <cstring>
#include <cerrno>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <algorithm>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/Util.hpp"
#include "problem_model.hpp"

namespace ns_admin_model
{
    using namespace ns_log;
    using ns_problem_model::Problem;
    using ns_problem_model::ProblemModel;

    const std::string kQuestionsDir = "./questions/";
    const std::string kLegacyList = "./questions/questions.list";
    const std::string kStagingDir = "./questions/.staging/"; // N2：写盘暂存区，成功后再整体搬入题库

    const size_t kMaxCases = 200;           // 单题用例组数上限
    const size_t kMaxCaseBytes = 64 * 1024; // 单组输入/输出上限

    // P7：ACM 用例管理。
    // 判题侧按 *.in 文件名的数字排序逐组跑，所以这里坚持 "1..N 连续编号"：
    // 删除时把后面的往前挪一格再删尾巴，避免出现 1,2,4 这种空洞。
    class CaseManager
    {
    public:
        struct CaseData
        {
            std::string input;
            std::string output;
            bool in_ok = false;
            bool out_ok = false;
        };

        explicit CaseManager(ProblemModel &pm) : pm_(pm) {}

        bool List(const std::string &number, std::vector<CaseData> *out, std::string *err)
        {
            Problem p;
            if (!pm_.GetByNumber(number, &p))
            {
                *err = "题目不存在或已下线";
                return false;
            }
            if (p.mode != "acm")
            {
                *err = "只有 ACM 模式的题目才有用例文件（函数式题目的测试代码在 tail.cpp 里）";
                return false;
            }
            const std::string dir = kQuestionsDir + number + "/cases/";
            DIR *d = opendir(dir.c_str());
            if (d == nullptr)
            {
                *err = "题目目录下没有 cases/ 目录";
                return false;
            }
            std::vector<int> idx;
            struct dirent *ent = nullptr;
            while ((ent = readdir(d)) != nullptr)
            {
                std::string name = ent->d_name;
                if (name.size() > 3 && name.compare(name.size() - 3, 3, ".in") == 0)
                    idx.push_back(atoi(name.c_str()));
            }
            closedir(d);
            std::sort(idx.begin(), idx.end());
            // 编号必须是 1..N 连续：Update/Remove 都按"显示序号 == 文件名"来定位，
            // 一旦有洞（手工删过文件、历史异常）继续按序号写就会改错文件，这里直接报出来。
            for (size_t k = 0; k < idx.size(); k++)
            {
                if (idx[k] != (int)k + 1)
                {
                    *err = "用例文件编号不连续：期望第 " + std::to_string(k + 1) + " 组，实际是 " +
                           std::to_string(idx[k]) + ".in（请人工整理 cases/ 目录）";
                    return false;
                }
            }
            for (int i : idx)
            {
                const std::string base = dir + std::to_string(i);
                CaseData c;
                c.in_ok = FileUtil::ReadFile(base + ".in", &c.input, true);
                c.out_ok = FileUtil::ReadFile(base + ".out", &c.output, true);
                out->push_back(c);
            }
            return true;
        }

        bool Add(const std::string &number, const std::string &input, const std::string &output, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::vector<CaseData> cases;
            if (!List(number, &cases, err))
                return false;
            if (cases.size() >= kMaxCases)
                return Fail(err, "用例数量已达上限（" + std::to_string(kMaxCases) + " 组）");
            const std::string dir = kQuestionsDir + number + "/cases/";
            if (mkdir(dir.c_str(), 0755) != 0 && errno != EEXIST)
                return Fail(err, "创建 cases 目录失败: " + std::string(strerror(errno)));
            const std::string base = dir + std::to_string(cases.size() + 1);
            if (!FileUtil::WriteFile(base + ".in", EndWithNewline(input)) ||
                !FileUtil::WriteFile(base + ".out", EndWithNewline(output)))
                return Fail(err, "写用例文件失败");
            return Touch(number);
        }

        bool Update(const std::string &number, int idx, const std::string &input,
                    const std::string &output, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::vector<CaseData> cases;
            if (!List(number, &cases, err))
                return false;
            if (idx < 1 || idx > (int)cases.size())
                return Fail(err, "用例序号越界（当前共 " + std::to_string(cases.size()) + " 组）");
            const std::string base = kQuestionsDir + number + "/cases/" + std::to_string(idx);
            if (!FileUtil::WriteFile(base + ".in", EndWithNewline(input)) ||
                !FileUtil::WriteFile(base + ".out", EndWithNewline(output)))
                return Fail(err, "写用例文件失败");
            return true;
        }

        bool Remove(const std::string &number, int idx, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            std::vector<CaseData> cases;
            if (!List(number, &cases, err))
                return false;
            const int n = (int)cases.size();
            if (idx < 1 || idx > n)
                return Fail(err, "用例序号越界（当前共 " + std::to_string(n) + " 组）");
            const std::string dir = kQuestionsDir + number + "/cases/";
            for (int i = idx; i < n; i++)
            {
                std::string from = dir + std::to_string(i + 1);
                std::string to = dir + std::to_string(i);
                rename((from + ".in").c_str(), (to + ".in").c_str());
                rename((from + ".out").c_str(), (to + ".out").c_str());
            }
            unlink((dir + std::to_string(n) + ".in").c_str());
            unlink((dir + std::to_string(n) + ".out").c_str());
            return Touch(number);
        }

    private:
        // 用例文件统一以换行结尾：cat 起来不好看，编辑器里也可能因此少一行空行
        static std::string EndWithNewline(const std::string &s)
        {
            if (s.empty() || s[s.size() - 1] == '\n')
                return s;
            return s + "\n";
        }

        static bool Fail(std::string *err, const std::string &msg)
        {
            if (err)
                *err = msg;
            return false;
        }

        // 用例变动后顺手刷新 update_time，让运维能看出这道题刚被动过
        bool Touch(const std::string &number)
        {
            Problem p;
            if (!pm_.GetByNumber(number, &p))
                return true;
            std::string err;
            pm_.Update(number, p, &err);
            return true;
        }

        ProblemModel &pm_;
        std::mutex mtx_;
    };

    // P6：下线题目 —— 表里置 status=1，目录整体挪到 questions/_deleted/<题号>-<时间戳>/
    // 顺序选"先挪目录、再改表"，失败就把目录挪回来：避免"表里已下线、目录还在题库"的半截状态。
    class ProblemLifecycle
    {
    public:
        explicit ProblemLifecycle(ProblemModel &pm) : pm_(pm) {}

        bool Offline(const std::string &number, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            Problem p;
            if (!pm_.GetByNumber(number, &p))
            {
                *err = "题目不存在或已经下线";
                return false;
            }
            const std::string dir = kQuestionsDir + number + "/";
            const std::string deleted_root = kQuestionsDir + "_deleted";
            const std::string archive = deleted_root + "/" + number + "-" + TimeStamp();
            struct stat st;
            if (stat(dir.c_str(), &st) != 0)
            {
                *err = "题目目录不存在，无法归档（先用自检页确认磁盘状态）";
                return false;
            }
            if (stat(deleted_root.c_str(), &st) != 0 && mkdir(deleted_root.c_str(), 0755) != 0)
            {
                *err = "创建归档目录失败: " + std::string(strerror(errno));
                return false;
            }
            if (!MoveTree(dir, archive))
            {
                *err = "归档目录失败: " + std::string(strerror(errno));
                return false;
            }
            std::string db_err;
            if (!pm_.SetStatus(number, 1, &db_err))
            {
                MoveTree(archive, dir);
                *err = "更新数据库失败: " + db_err;
                return false;
            }
            LOG(INFO) << "题目 #" << number << " 已下线，归档到 " << archive << "\n";
            return true;
        }

        bool Restore(const std::string &number, std::string *err)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            Problem p;
            if (pm_.GetByNumber(number, &p))
            {
                *err = "题目还在线，不需要恢复";
                return false;
            }
            std::string archive = LatestArchive(number);
            if (archive.empty())
            {
                *err = "找不到归档目录（questions/_deleted/" + number + "-*）";
                return false;
            }
            const std::string dir = kQuestionsDir + number + "/";
            struct stat st;
            if (stat(dir.c_str(), &st) == 0)
            {
                *err = "题库目录 questions/" + number + "/ 已存在，拒绝覆盖";
                return false;
            }
            if (!MoveTree(archive, dir))
            {
                *err = "移动归档目录失败: " + std::string(strerror(errno));
                return false;
            }
            std::string db_err;
            if (!pm_.SetStatus(number, 0, &db_err))
            {
                MoveTree(dir, archive);
                *err = "更新数据库失败: " + db_err;
                return false;
            }
            LOG(INFO) << "题目 #" << number << " 已恢复\n";
            return true;
        }

        // 目录搬移：先试 rename；失败（跨设备 EXDEV、或某些沙箱环境）就退化成"递归复制 + 删源"。
        // 归档目录与题库目录可能不在同一个文件系统上（将来挪到数据盘），所以不能只靠 rename。
        static bool MoveTree(const std::string &src, const std::string &dst)
        {
            if (rename(src.c_str(), dst.c_str()) == 0)
                return true;
            if (errno != EXDEV)
                return false;
            if (!CopyTree(src, dst))
                return false;
            return RemoveTree(src);
        }

        // 单文件移动：rename 遇到 EXDEV（跨挂载点，或被 Landlock 这类 LSM 挡下）时退化成复制+删源。
        // 只处理 EXDEV，其他错误（权限、目标不可写）必须原样报错，否则回滚逻辑会被掩盖。
        static bool MoveFile(const std::string &src, const std::string &dst)
        {
            if (rename(src.c_str(), dst.c_str()) == 0)
                return true;
            if (errno != EXDEV)
                return false;
            if (!CopyFile(src, dst))
                return false;
            return unlink(src.c_str()) == 0;
        }

        static bool CopyTree(const std::string &src, const std::string &dst)
        {
            struct stat st;
            if (stat(src.c_str(), &st) != 0)
                return false;
            if (!S_ISDIR(st.st_mode))
                return CopyFile(src, dst);
            if (mkdir(dst.c_str(), st.st_mode & 0777) != 0 && errno != EEXIST)
                return false;
            DIR *d = opendir(src.c_str());
            if (d == nullptr)
                return false;
            bool ok = true;
            struct dirent *ent = nullptr;
            while ((ent = readdir(d)) != nullptr)
            {
                std::string name = ent->d_name;
                if (name == "." || name == "..")
                    continue;
                if (!CopyTree(src + "/" + name, dst + "/" + name))
                {
                    ok = false;
                    break;
                }
            }
            closedir(d);
            return ok;
        }

        static bool CopyFile(const std::string &src, const std::string &dst)
        {
            std::ifstream in(src, std::ios::binary);
            if (!in.is_open())
                return false;
            std::ofstream out(dst, std::ios::binary);
            if (!out.is_open())
                return false;
            out << in.rdbuf();
            return out.good();
        }

        static bool RemoveTree(const std::string &path)
        {
            struct stat st;
            if (stat(path.c_str(), &st) != 0)
                return true;
            if (!S_ISDIR(st.st_mode))
                return unlink(path.c_str()) == 0;
            DIR *d = opendir(path.c_str());
            if (d == nullptr)
                return false;
            bool ok = true;
            struct dirent *ent = nullptr;
            while ((ent = readdir(d)) != nullptr)
            {
                std::string name = ent->d_name;
                if (name == "." || name == "..")
                    continue;
                if (!RemoveTree(path + "/" + name))
                    ok = false;
            }
            closedir(d);
            if (ok && rmdir(path.c_str()) != 0)
                ok = false;
            return ok;
        }

        static std::string TimeStamp()
        {
            char buf[32] = {0};
            time_t now = time(nullptr);
            struct tm tmv;
            localtime_r(&now, &tmv);
            strftime(buf, sizeof(buf), "%Y%m%d-%H%M%S", &tmv);
            return buf;
        }

    private:
        // 已下线题目的归档目录（_deleted/<题号>-<时间戳>，按名字排序取最新）
        static std::string LatestArchive(const std::string &number)
        {
            const std::string root = kQuestionsDir + "_deleted";
            DIR *d = opendir(root.c_str());
            if (d == nullptr)
                return "";
            const std::string prefix = number + "-";
            std::string best;
            struct dirent *ent = nullptr;
            while ((ent = readdir(d)) != nullptr)
            {
                std::string name = ent->d_name;
                if (name.size() <= prefix.size() || name.compare(0, prefix.size(), prefix) != 0)
                    continue;
                std::string full = root + "/" + name;
                struct stat st;
                if (stat(full.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
                    continue;
                if (name > best)
                    best = name;
            }
            closedir(d);
            return best.empty() ? "" : (root + "/" + best);
        }

        ProblemModel &pm_;
        std::mutex mtx_;
    };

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
        // Python 函数式模板（可选，必须成对）；ACM 题忽略
        std::string header_py;
        std::string tail_py;
        std::string cases; // ACM 用例原文，格式见 ParseCases()
        std::string tags;  // 标签，已归一化成"逗号分隔、无空格"
        int cpu_limit = 1;
        int mem_limit = 30000;
    };

    class AdminModel
    {
    public:
        AdminModel() : life_(problem_model_), cases_(problem_model_) {}

        // P6：下线 / 恢复（委托给 ProblemLifecycle，统一管理"目录搬移 + 表状态"）
        bool OfflineProblem(const std::string &number, std::string *err) { return life_.Offline(number, err); }
        bool RestoreProblem(const std::string &number, std::string *err) { return life_.Restore(number, err); }

        // P7：用例管理（委托给 CaseManager）
        bool ListCases(const std::string &number, std::vector<CaseManager::CaseData> *out, std::string *err)
        {
            return cases_.List(number, out, err);
        }
        bool AddCase(const std::string &number, const std::string &in, const std::string &out, std::string *err)
        {
            return cases_.Add(number, in, out, err);
        }
        bool UpdateCase(const std::string &number, int idx, const std::string &in, const std::string &out, std::string *err)
        {
            return cases_.Update(number, idx, in, out, err);
        }
        bool DeleteCase(const std::string &number, int idx, std::string *err)
        {
            return cases_.Remove(number, idx, err);
        }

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
        // 顺序：语法检查 -> 在暂存区把整道题写完整 -> 整体搬进 questions/N -> 落库。
        // 相比"直接往 questions/N 里写"，中途崩溃只会在暂存区留下垃圾（CleanStaging 会清），
        // 不会留下"建了一半的题"；落库失败则把目录挪进暂存区的 failed-*，保留现场但不污染题库。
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
                *err = "代码检查失败（模板/测试代码必须能通过语法检查）：\n" + check_err;
                return false;
            }

            // 2) 在暂存区写完整
            const std::string staging = StagingDir("new-" + number + "-" + std::to_string(getpid()));
            ProblemLifecycle::RemoveTree(staging);
            if (!EnsureDir(kStagingDir) || !EnsureDir(staging))
            {
                *err = "创建暂存目录失败：" + staging;
                return false;
            }

            std::vector<std::string> written;
            if (!WriteAll(staging + "/", np, &written, err))
            {
                ProblemLifecycle::RemoveTree(staging);
                return false;
            }

            // 3) 整体搬进题库（同盘 rename；跨盘时 MoveTree 内部会退化成复制 + 删除）
            if (!ProblemLifecycle::MoveTree(staging, dir))
            {
                ProblemLifecycle::RemoveTree(staging);
                *err = "把题目目录搬进题库失败：questions/" + number + "/";
                return false;
            }

            // 4) 最后写库
            Problem p;
            p.number = number;
            p.title = np.title;
            p.star = np.star;
            p.cpu_limit = np.cpu_limit;
            p.mem_limit = np.mem_limit;
            p.mode = np.mode;
            p.tags = np.tags;
            p.status = 0;
            std::string db_err;
            if (!problem_model_.Insert(p, &db_err))
            {
                // 表里没有这道题：把目录挪到暂存区（不直接删，方便排查），题库里看不到它
                ProblemLifecycle::MoveTree(dir, StagingDir("failed-" + number + "-" + std::to_string(getpid())));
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
            np->tags = p.tags;

            const std::string dir = kQuestionsDir + number + "/";
            ns_util::FileUtil::ReadFile(dir + "desc.txt", &np->desc, true);
            ns_util::FileUtil::ReadFile(dir + "header.cpp", &np->header, true);
            if (p.mode != "acm")
            {
                ns_util::FileUtil::ReadFile(dir + "tail.cpp", &np->tail, true);
                // Python 模板是可选的；只回显实际存在的文件，缺失时保持空串。
                ns_util::FileUtil::ReadFile(dir + "header.py", &np->header_py, true);
                ns_util::FileUtil::ReadFile(dir + "tail.py", &np->tail_py, true);
            }
            else
                np->cases = CasesToText(dir + "cases/");
            return true;
        }

        // 编辑题目（P5）。题号不可变。
        // 事务化：先复制旧目录做快照，再把新内容完整写进暂存区，然后逐个 rename 覆盖正式文件
        //（读侧要么看到旧文件、要么看到新文件，不会读到半个文件），最后更新表；
        // 任何一步失败都用快照把"已经覆盖过的文件"还原回去。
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
                *err = "代码检查失败（模板/测试代码必须能通过语法检查）：\n" + check_err;
                return false;
            }

            const std::string dir = kQuestionsDir + number + "/";
            if (!EnsureDir(dir))
            {
                *err = "题目目录不存在且无法创建：questions/" + number + "/";
                return false;
            }

            const std::string stamp = ProblemLifecycle::TimeStamp() + "-" + std::to_string(getpid());
            const std::string staging = StagingDir("upd-" + number + "-" + stamp);
            const std::string backup = StagingDir("bak-" + number + "-" + stamp);
            ProblemLifecycle::RemoveTree(staging);
            ProblemLifecycle::RemoveTree(backup);
            if (!EnsureDir(kStagingDir) || !EnsureDir(staging))
            {
                *err = "创建暂存目录失败：" + staging;
                return false;
            }

            // 1) 旧目录完整快照：这是回滚的唯一依据，做不成就不往下走。
            //    先自己建一级目录（0755）：CopyTree 会沿用源目录权限，源目录若恰好是只读的，
            //    建出来的快照目录也写不进去，回滚就没得用了。
            if (!EnsureDir(backup) || !ProblemLifecycle::CopyTree(dir, backup))
            {
                ProblemLifecycle::RemoveTree(backup);
                *err = "备份题目目录失败（无法保证可回滚，已中止）";
                return false;
            }

            // 2) 新内容先写进暂存区
            std::vector<std::string> written;
            if (!WriteAll(staging + "/", np, &written, err))
            {
                ProblemLifecycle::RemoveTree(staging);
                ProblemLifecycle::RemoveTree(backup);
                return false;
            }

            // 3) 逐个原子覆盖，并记录"已经覆盖/删除哪些"（回滚只认这两个清单）
            std::vector<std::string> applied;
            std::vector<std::string> removed;
            auto apply = [&](const std::string &rel) -> bool
            {
                size_t pos = rel.rfind('/');
                if (pos != std::string::npos)
                {
                    std::string sub = dir + rel.substr(0, pos);
                    if (!EnsureDir(sub))
                    {
                        *err = "创建目录失败：" + sub;
                        return false;
                    }
                }
                std::string from = staging + "/" + rel;
                std::string to = dir + rel;
                if (!ProblemLifecycle::MoveFile(from, to))
                {
                    *err = "替换文件失败：" + to + "（" + from + "：" + std::strerror(errno) + "）";
                    return false;
                }
                applied.push_back(rel);
                return true;
            };
            auto remove = [&](const std::string &rel) -> bool
            {
                std::string path = dir + rel;
                struct stat st;
                if (stat(path.c_str(), &st) != 0)
                    return true; // 本来就没有，视为已清理
                if (unlink(path.c_str()) != 0)
                {
                    *err = "删除文件失败：" + path + "（" + std::strerror(errno) + "）";
                    return false;
                }
                removed.push_back(rel);
                return true;
            };

            auto rollback = [&]()
            {
                for (const auto &rel : applied)
                {
                    std::string src = backup + "/" + rel;
                    std::string dst = dir + rel;
                    struct stat bst;
                    if (stat(src.c_str(), &bst) == 0)
                        ProblemLifecycle::CopyFile(src, dst); // 原来有 -> 用快照覆盖回去
                    else
                        unlink(dst.c_str());                  // 原来没有（新增的用例）-> 删掉
                }
                for (const auto &rel : removed)
                {
                    std::string src = backup + "/" + rel;
                    std::string dst = dir + rel;
                    struct stat bst;
                    if (stat(src.c_str(), &bst) == 0)
                        ProblemLifecycle::CopyFile(src, dst); // 原来有但被删除 -> 从快照恢复
                }
                LOG(ERROR) << "题目 #" << number << " 更新失败，已回滚 " << (applied.size() + removed.size()) << " 个文件\n";
            };

            size_t case_count = 0;
            bool ok = apply("desc.txt") && apply("header.cpp");
            if (ok && np.mode == "acm")
            {
                auto cases = ParseCases(np.cases);
                if (cases.empty())
                {
                    rollback();
                    ProblemLifecycle::RemoveTree(staging);
                    ProblemLifecycle::RemoveTree(backup);
                    *err = "ACM 题至少需要一组用例";
                    return false;
                }
                case_count = cases.size();
                for (size_t i = 0; ok && i < cases.size(); i++)
                {
                    std::string idx = std::to_string(i + 1);
                    ok = apply("cases/" + idx + ".in") && apply("cases/" + idx + ".out");
                }
                if (ok)
                    ok = remove("header.py") && remove("tail.py");
            }
            else if (ok)
            {
                ok = apply("tail.cpp");
                const bool has_py = !np.header_py.empty() && !np.tail_py.empty();
                if (ok && has_py)
                    ok = apply("header.py") && apply("tail.py");
                else if (ok)
                    ok = remove("header.py") && remove("tail.py");
            }

            if (!ok)
            {
                rollback();
                ProblemLifecycle::RemoveTree(staging);
                ProblemLifecycle::RemoveTree(backup);
                return false;
            }

            // 4) 文件都替换成功后再更新表；表失败则回滚文件
            Problem p;
            p.number = number;
            p.title = np.title;
            p.star = np.star;
            p.cpu_limit = np.cpu_limit;
            p.mem_limit = np.mem_limit;
            p.mode = np.mode;
            p.tags = np.tags;
            std::string db_err;
            if (!problem_model_.Update(number, p, &db_err))
            {
                rollback();
                ProblemLifecycle::RemoveTree(staging);
                ProblemLifecycle::RemoveTree(backup);
                *err = "更新 problem 表失败：" + db_err;
                return false;
            }

            // 5) 表与文件都新了，再清掉本模式下用不到的东西（只是收尾，失败不影响正确性）
            if (np.mode == "acm")
            {
                unlink((dir + "tail.cpp").c_str());
                RemoveStaleCases(dir + "cases/", case_count);
            }
            else
            {
                RemoveCasesDir(dir + "cases/");
            }

            ProblemLifecycle::RemoveTree(staging);
            ProblemLifecycle::RemoveTree(backup);
            LOG(INFO) << "编辑题目 #" << number << " " << np.title << "\n";
            return true;
        }

        // 把"磁盘上有目录、problem 表里没有"的孤儿目录整体挪到 questions/_deleted/orphan-<时间戳>/。
        // 不直接删：万一是表里的数据被误删，还能从归档里翻回来。
        bool CleanOrphans(std::vector<std::string> *moved, std::string *err)
        {
            std::lock_guard<std::mutex> lock(create_mtx_);

            std::vector<AdminProblemRow> rows;
            std::vector<std::string> orphans;
            std::vector<std::string> legacy;
            if (!ListProblems(&rows, &orphans, &legacy))
            {
                *err = "读取题库清单失败";
                return false;
            }
            if (orphans.empty())
                return true;

            const std::string root = kQuestionsDir + "_deleted/";
            const std::string archive = root + "orphan-" + ProblemLifecycle::TimeStamp();
            if (!EnsureDir(kQuestionsDir + "_deleted") || !EnsureDir(archive))
            {
                *err = "创建归档目录失败：" + archive;
                return false;
            }

            for (const auto &n : orphans)
            {
                const std::string from = kQuestionsDir + n;
                const std::string to = archive + "/" + n;
                if (!ProblemLifecycle::MoveTree(from, to))
                {
                    *err = "归档孤儿目录失败：questions/" + n + "/";
                    return false;
                }
                moved->push_back(n);
                LOG(INFO) << "孤儿目录已归档：questions/" << n << " -> " << to << "\n";
            }
            return true;
        }

        // 清理暂存区里超过 older_than_sec 秒的残留（进程被 kill、磁盘写失败等留下的）
        int CleanStaging(int older_than_sec)
        {
            std::lock_guard<std::mutex> lock(create_mtx_);

            DIR *d = opendir(kStagingDir.c_str());
            if (d == nullptr)
                return 0;
            const time_t now = time(nullptr);
            std::vector<std::string> stale;
            struct dirent *entry = nullptr;
            while ((entry = readdir(d)) != nullptr)
            {
                std::string name = entry->d_name;
                if (name == "." || name == "..")
                    continue;
                std::string full = kStagingDir + name;
                struct stat st;
                if (stat(full.c_str(), &st) != 0)
                    continue;
                if (now - st.st_mtime < older_than_sec)
                    continue;
                stale.push_back(full);
            }
            closedir(d);

            int removed = 0;
            for (const auto &p : stale)
            {
                if (ProblemLifecycle::RemoveTree(p))
                {
                    ++removed;
                    LOG(INFO) << "清理暂存残留：" << p << "\n";
                }
            }
            return removed;
        }

        static std::string StagingDir(const std::string &name) { return name.empty() ? kStagingDir : kStagingDir + name; }

        static bool EnsureDir(const std::string &path)
        {
            struct stat st;
            if (stat(path.c_str(), &st) == 0)
                return S_ISDIR(st.st_mode);
            return mkdir(path.c_str(), 0755) == 0;
        }

        // 题库里的一道题在磁盘上是否齐全（P4 新增题目时也用同一套判定）
        static void CheckFiles(AdminProblemRow *row)
        {
            if (row->p.status != 0)
            {
                // 已下线：目录已经归档走，按"缺 desc/缺 tail"检查只会制造噪音
                return;
            }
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

                // Python 模板是可选的，但 header.py/tail.py 必须成对；两个都没有是合法状态。
                const bool has_header_py = Readable(dir + "header.py");
                const bool has_tail_py = Readable(dir + "tail.py");
                if (has_header_py != has_tail_py)
                    row->issues.push_back("Python 模板不完整（header.py/tail.py 必须成对）");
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

            // Python 模板只做语法检查，不执行测试代码（语义错误留给判题/回归暴露）。
            if (np.mode != "acm" && !np.header_py.empty() && !np.tail_py.empty())
            {
                const std::string py_src = np.header_py + "\n" + np.tail_py;
                char py_base[] = "/tmp/oj_new_py_XXXXXX";
                int py_fd = mkstemp(py_base);
                if (py_fd < 0)
                {
                    *out = "无法创建临时文件";
                    return false;
                }
                close(py_fd);
                std::string py = py_base;
                std::string py_log = py + ".log";
                if (!ns_util::FileUtil::WriteFile(py, py_src))
                {
                    unlink(py.c_str());
                    *out = "无法写入临时文件";
                    return false;
                }
                // 用 compile 只检查语法，不生成 .pyc，也不会执行模块顶层代码。
                std::string py_cmd =
                    "python3 -B -c 'import sys; compile(open(sys.argv[1], \"rb\").read(), sys.argv[1], \"exec\")' '" +
                    py + "' > '" + py_log + "' 2>&1";
                int py_rc = system(py_cmd.c_str());
                std::string py_detail;
                std::ifstream py_fin(py_log);
                if (py_fin.is_open())
                {
                    std::stringstream ss;
                    ss << py_fin.rdbuf();
                    py_detail = ss.str();
                }
                py_fin.close();
                unlink(py.c_str());
                unlink(py_log.c_str());
                if (py_rc != 0)
                {
                    const size_t kMaxShow = 4000;
                    if (py_detail.size() > kMaxShow)
                        py_detail = py_detail.substr(0, kMaxShow) + "\n...（编译输出过长，已截断）";
                    *out = "Python 模板语法错误：\n" + py_detail;
                    return false;
                }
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
            if (np.mode != "acm" && !np.header_py.empty() && !np.tail_py.empty())
            {
                if (!write("header.py", np.header_py))
                    return false;
                if (!write("tail.py", np.tail_py))
                    return false;
            }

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
        ProblemLifecycle life_;
        CaseManager cases_;
    };
}
