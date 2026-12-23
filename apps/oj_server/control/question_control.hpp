#pragma once
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <chrono>
#include <random>
#include <utility>
#include "oj_model.hpp"
#include "oj_view.hpp"
#include "problem_status_model.hpp"

namespace ns_control
{
    using namespace ns_model;
    using namespace ns_view;
    // 题库目录/题目页面：只读模型缓存与题目状态，不参与判题和提交队列。
    class QuestionControl
    {
    public:
        static const int kAllPageSize = 20;

        QuestionControl(ns_model::Model *model, ns_view::View *view,
                        ns_problem_status_model::ProblemStatusModel *status_model)
            : model_(model), view_(view), status_model_(status_model) {}

        // 管理端改完题库后调用：把题目缓存整张换新（P4 新增题目、后续编辑/下线都要用）
        bool ReloadQuestions()
        {
            return model_->Reload();
        }
        // N5：题库页服务端筛选 + 分页。参数都来自查询串，非法值一律当"不过滤"，
        // 不要让用户随手改 URL 就 500。
        bool AllQuestions(const std::string &keyword, const std::string &star,
                          const std::string &tag, int page, uint64_t user_id, std::string *html)
        {
            std::vector<Question> rows;
            std::vector<std::string> tags;
            int total = 0;
            if (!model_->ListPageQuestions(keyword, star, tag, page, kAllPageSize, &rows, &total))
                return false;
            if (!model_->DistinctTags(&tags))
                tags.clear(); // 标签下拉取不到不影响列表本身

            // M4-4b：登录用户按题号批量取三态，匿名保持空 map（页面显示"—"）
            std::map<std::string, int> statuses;
            if (user_id != 0)
            {
                std::vector<std::string> numbers;
                for (size_t i = 0; i < rows.size(); i++)
                    numbers.push_back(rows[i].number);
                if (!status_model_->BatchStatus(user_id, numbers, &statuses))
                    return false;
            }

            const int max_page = total == 0 ? 1 : (total + kAllPageSize - 1) / kAllPageSize;
            int cur = page;
            if (cur < 1)
                cur = 1;
            if (cur > max_page)
                cur = max_page;
            view_->AllExpandHtml(rows, keyword, star, tag, cur, max_page, total, tags,
                                user_id != 0, statuses, html);
            return true;
        }
        // M4-4b：给首页推荐/每日一题等 JSON 接口批量取三态（匿名返回空 map）。
        bool QuestionStatuses(uint64_t user_id, const std::vector<std::string> &numbers,
                              std::map<std::string, int> *out)
        {
            out->clear();
            if (user_id == 0)
                return true;
            return status_model_->BatchStatus(user_id, numbers, out);
        }
        // 首页"热门标签"：题库内存快照里每道题的 tags 是逗号分隔串，
        // 这里聚合计数（不查库）。按出现次数降序，次数相同按标签名升序，取前 limit 个。
        bool HotTags(int limit, std::vector<std::pair<std::string, int>> *out)
        {
            out->clear();
            std::vector<Question> all;
            if (!model_->GeyAllQuestions(&all))
                return false;
            std::map<std::string, int> counts;
            for (size_t i = 0; i < all.size(); i++)
            {
                const std::string &tags = all[i].tags;
                size_t begin = 0;
                while (begin <= tags.size())
                {
                    size_t end = tags.find(',', begin);
                    std::string name = tags.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
                    // 去掉首尾空白，空标签直接丢弃（历史数据里出现过 ",,数组" 这种脏值）
                    size_t l = name.find_first_not_of(" \t");
                    size_t r = name.find_last_not_of(" \t");
                    if (l != std::string::npos)
                        counts[name.substr(l, r - l + 1)]++;
                    if (end == std::string::npos)
                        break;
                    begin = end + 1;
                }
            }
            for (std::map<std::string, int>::const_iterator it = counts.begin(); it != counts.end(); ++it)
                out->push_back(*it);
            std::sort(out->begin(), out->end(), [](const std::pair<std::string, int> &a,
                                                   const std::pair<std::string, int> &b) {
                if (a.second != b.second)
                    return a.second > b.second;
                return a.first < b.first;
            });
            if (limit > 0 && static_cast<int>(out->size()) > limit)
                out->resize(limit);
            return true;
        }
        // 首页"练习推荐"：随机挑几道题，尽量覆盖不同难度。
        // 每次请求都重新洗牌，所以首页会"换一批"；难度均衡是为了别一上来全是困难题。
        bool Recommend(int count, std::vector<Question> *out)
        {
            std::vector<Question> all;
            if (!model_->GeyAllQuestions(&all) || all.empty())
                return false;
            sort(all.begin(), all.end(), [](const Question &a, const Question &b)
                 { return std::atoi(a.number.c_str()) < std::atoi(b.number.c_str()); });

            static std::mt19937 rng(static_cast<unsigned>(
                std::chrono::steady_clock::now().time_since_epoch().count()));
            std::shuffle(all.begin(), all.end(), rng);

            // 先按难度轮转取：简单 -> 中等 -> 困难 -> 简单 ...，凑不满再按打乱后的顺序补齐
            const char *levels[] = {"简单", "中等", "困难"};
            for (int li = 0; li < 3 && static_cast<int>(out->size()) < count; li++)
            {
                for (size_t i = 0; i < all.size(); i++)
                {
                    if (all[i].star != levels[li])
                        continue;
                    bool dup = false;
                    for (size_t j = 0; j < out->size(); j++)
                        if (out->at(j).number == all[i].number)
                            dup = true;
                    if (!dup)
                    {
                        out->push_back(all[i]);
                        break;
                    }
                }
            }
            for (size_t i = 0; i < all.size() && static_cast<int>(out->size()) < count; i++)
            {
                bool dup = false;
                for (size_t j = 0; j < out->size(); j++)
                    if (out->at(j).number == all[i].number)
                        dup = true;
                if (!dup)
                    out->push_back(all[i]);
            }
            std::shuffle(out->begin(), out->end(), rng); // 难度顺序也打散，别固定成"简单中等困难"
            return !out->empty();
        }
        bool OneQuestion(std::string &number, uint64_t user_id, std::string *html)
        {
            bool ret = true;
            Question q;
            if (model_->GetOneQuestion(number, &q))
            {
                int status = ns_problem_status_model::kStatusNone;
                if (user_id != 0 && !status_model_->OneStatus(user_id, number, &status))
                    return false;
                view_->OneExpandHtml(q, user_id != 0, status, html);
            }
            else
            {
                ret = false;
            }
            return ret;
        }

    private:
        ns_model::Model *model_;
        ns_view::View *view_;
        ns_problem_status_model::ProblemStatusModel *status_model_;
    };
}
