#pragma once
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>
#include <fstream>
#include <mutex>
#include <algorithm>
#include "../../../libs/common/Log.hpp"
#include "../../../libs/common/Util.hpp"
#include "problem_model.hpp"
#include "markdown.hpp"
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
        // K2：题面渲染好的 HTML（Markdown 子集，服务端渲染一次、随题库缓存）
        std::string desc_html;
        std::string hander;
        std::string tail;
        // Python 函数式模板：header.py 是编辑器初始内容，tail.py 是测试用例；
        // ACM 题不走这两个文件，前端使用通用 Python 模板。
        std::string header_py;
        std::string tail_py;
        bool supports_python = false;
        // 判题模式：func（函数式，默认，尾部拼 tail.cpp 里的测试）/ acm（程序式，读 stdin、比标准输出）
        std::string mode;
        // 标签，逗号分隔（存库是同样的规范形式），空串表示没有标签
        std::string tags;
    };
    // P2 起：题目"有哪些、什么参数"来自 problem 表；正文与用例仍然在文件里
    const std::string questions_path = "./questions/";
    class Model
    {
    public:
        Model()
        {
            if (!Reload())
            {
                LOG(FATAL) << "题库加载失败：请检查 problem 表是否已迁移（db/migrations/005_create_problem.sql）\n";
                exit(1);
            }
        }
        // 重新加载题库：元数据查库 + 正文读文件，整体替换内存快照。
        // 管理端改完题（P4 起）调它一次即可，读请求不用重建 Model。
        bool Reload()
        {
            std::vector<ns_problem_model::Problem> problems;
            if (!problem_model_.List(&problems, false))
            {
                LOG(ERROR) << "从 problem 表读取题目失败\n";
                return false;
            }

            std::unordered_map<std::string, Question> fresh;
            for (const auto &p : problems)
            {
                Question q;
                q.number = p.number;
                q.title = p.title;
                q.star = p.star;
                q.cpu_limit = p.cpu_limit;
                q.mem_limit = p.mem_limit;
                q.mode = p.mode;
                q.tags = p.tags;
                std::string path = questions_path + q.number + "/";
                // 库里有题、目录却没文件：不让启动失败（否则一个坏目录拖垮整个站点），
                // 但要把日志打出来，管理端 P3 的一致性自检也会标红。
                if (!FileUtil::ReadFile(path + "desc.txt", &(q.desc), true))
                    LOG(WARNING) << "题面缺失: " << path << "desc.txt\n";
                q.desc_html = ns_markdown::Renderer::ToHtml(q.desc);
                if (!FileUtil::ReadFile(path + "header.cpp", &(q.hander), true))
                    LOG(WARNING) << "模板 header 缺失: " << path << "header.cpp\n";
                // 只有函数式判题才拼 tail；ACM 题没有 tail.cpp 是正常的，不该刷警告
                if (q.mode != "acm" && !FileUtil::ReadFile(path + "tail.cpp", &(q.tail), true))
                    LOG(WARNING) << "模板 tail 缺失: " << path << "tail.cpp\n";
                if (q.mode == "acm")
                {
                    // ACM 的 Python 走 stdin/stdout，前端用通用 PY_INIT，不依赖 header.py
                    q.supports_python = true;
                }
                else
                {
                    // Python 函数式：header.py 与 tail.py 必须成对存在；
                    // 只有半套时视为不支持，避免前端展示 Python 后判题拼出空 tail。
                    bool has_header_py = FileUtil::ReadFile(path + "header.py", &(q.header_py), true);
                    bool has_tail_py = FileUtil::ReadFile(path + "tail.py", &(q.tail_py), true);
                    q.supports_python = has_header_py && has_tail_py;
                    if (has_header_py != has_tail_py)
                        LOG(WARNING) << "题目 " << q.number << " 的 Python 模板不完整（header.py/tail.py 必须成对）\n";
                    if (!q.supports_python)
                    {
                        q.header_py.clear();
                        q.tail_py.clear();
                    }
                }
                fresh.insert({q.number, q});
            }
            {
                std::lock_guard<std::mutex> lock(mtx_);
                questions.swap(fresh);
            }
            LOG(INFO) << "加载题库成功，共 " << problems.size() << " 题（元数据来自 MySQL）\n";
            return true;
        }
        bool GeyAllQuestions(std::vector<Question> *out)
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (questions.size() == 0)
            {
                LOG(ERROR) << "用户获取题库失败\n";
                return false;
            }
            out->reserve(questions.size());
            for (const auto &q : questions)
            {
                out->push_back(q.second);
            }
            // 题号排序，保证列表顺序稳定（unordered_map 的遍历顺序不保证）
            std::sort(out->begin(), out->end(),
                      [](const Question &a, const Question &b)
                      {
                          return std::atoi(a.number.c_str()) < std::atoi(b.number.c_str());
                      });
            return true;
        }
        // N5：题库列表走数据库分页（不读文件），返回的 Question 只有列表需要的字段
        bool ListPageQuestions(const std::string &keyword, const std::string &star,
                               const std::string &tag, int page, int page_size,
                               std::vector<Question> *out, int *total)
        {
            std::vector<ns_problem_model::Problem> ps;
            if (!problem_model_.ListPage(keyword, star, tag, page, page_size, &ps, total))
                return false;
            out->clear();
            out->reserve(ps.size());
            for (size_t i = 0; i < ps.size(); i++)
            {
                Question q;
                q.number = ps[i].number;
                q.title = ps[i].title;
                q.star = ps[i].star;
                q.mode = ps[i].mode;
                q.tags = ps[i].tags;
                q.cpu_limit = ps[i].cpu_limit;
                q.mem_limit = ps[i].mem_limit;
                out->push_back(q);
            }
            return true;
        }

        bool DistinctTags(std::vector<std::string> *out)
        {
            return problem_model_.DistinctTags(out);
        }

        bool GetOneQuestion(const std::string &number, Question *q)
        {
            std::lock_guard<std::mutex> lock(mtx_);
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
        std::mutex mtx_;
        ns_problem_model::ProblemModel problem_model_;
    };
}
