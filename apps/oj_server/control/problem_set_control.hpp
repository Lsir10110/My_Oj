#pragma once
// 题单（M4-2）业务编排：
//   - 管理端：题单 CRUD、题目增删/上下移（写操作只做校验，审计在 admin_routes 里补）
//   - 公开端：题单列表/详情、当前用户完成度（匿名也能看，只是不显示进度）
//   - 每日一题：按本地日期确定性选一道在架题，不落库（全站同一天同一题）
#include <string>
#include <vector>
#include <ctime>
#include <jsoncpp/json/json.h>
#include "problem_set_model.hpp"
#include "problem_set_view.hpp"

namespace ns_problem_set_control
{
    using namespace ns_problem_set_model;
    using namespace ns_problem_set_view;

    class ProblemSetControl
    {
    public:
        ProblemSetControl() = default;

        // ---------------- 管理端 ----------------
        bool AdminList(const std::string &keyword, int page, std::string *html)
        {
            const int kPageSize = 20;
            std::vector<ProblemSet> rows;
            int total = 0;
            if (!model_.ListAll(keyword, page, kPageSize, &rows, &total))
                return false;
            const int max_page = total == 0 ? 1 : (total + kPageSize - 1) / kPageSize;
            int cur = page < 1 ? 1 : (page > max_page ? max_page : page);
            return view_.AdminListExpandHtml(rows, keyword, cur, max_page, total, html);
        }

        bool AdminForm(uint64_t id, const std::string &error, std::string *html)
        {
            ProblemSet s;
            if (id != 0 && !model_.Get(id, &s))
                return false;
            return view_.AdminFormExpandHtml(s, id != 0, error, html);
        }

        bool Create(const std::string &title, const std::string &description, int is_public,
                    uint64_t created_by, std::string *err, uint64_t *id)
        {
            if (!Validate(title, description, err))
                return false;
            if (!model_.Create(title, description, is_public, created_by, err, id))
                return false;
            return true;
        }

        bool Update(uint64_t id, const std::string &title, const std::string &description, int is_public,
                    std::string *err)
        {
            if (!Validate(title, description, err))
                return false;
            ProblemSet old;
            if (!model_.Get(id, &old))
            {
                *err = "题单不存在";
                return false;
            }
            return model_.Update(id, title, description, is_public);
        }

        bool Delete(uint64_t id)
        {
            return model_.Delete(id);
        }

        bool Items(uint64_t id, const std::string &error, std::string *html)
        {
            ProblemSet s;
            if (!model_.Get(id, &s))
                return false;
            std::vector<SetItem> items;
            if (!model_.Items(id, &items))
                return false;
            return view_.AdminItemsExpandHtml(s, items, error, html);
        }

        // 返回 1 成功 / 0 业务失败（err 可展示）/ -1 内部错误
        int AddItem(uint64_t set_id, int number, std::string *err)
        {
            ProblemSet s;
            if (!model_.Get(set_id, &s))
            {
                *err = "题单不存在";
                return 0;
            }
            std::string why;
            if (!model_.AddItem(set_id, number, &why))
                return -1;
            if (!why.empty())
            {
                *err = why;
                return 0;
            }
            return 1;
        }

        bool RemoveItem(uint64_t set_id, int number) { return model_.RemoveItem(set_id, number); }
        bool MoveItem(uint64_t set_id, int number, int direction) { return model_.MoveItem(set_id, number, direction); }

        // ---------------- 公开端 ----------------
        bool ProblemSets(uint64_t user_id, std::string *html)
        {
            std::vector<ProblemSet> rows;
            if (!model_.ListPublic(100, &rows))
                return false;
            return view_.SetsExpandHtml(rows, user_id != 0, html);
        }

        // 返回 false 且 *not_found=true 表示题单不存在或未公开
        bool OneSet(uint64_t id, uint64_t user_id, std::string *html, bool *not_found)
        {
            *not_found = false;
            ProblemSet s;
            if (!model_.Get(id, &s) || s.is_public != 1)
            {
                *not_found = true;
                return false;
            }
            std::vector<SetItem> items;
            if (!model_.Items(id, &items))
                return false;
            std::vector<std::string> solved;
            if (user_id != 0 && !model_.SolvedNumbers(user_id, id, &solved))
                return false;
            return view_.SetDetailExpandHtml(s, items, user_id != 0, solved, html);
        }

        // 每日一题：按本地日期取模在架题号；done=当前用户今天是否已 AC 这道题。
        bool Daily(uint64_t user_id, int *number, std::string *title, std::string *star, bool *done)
        {
            std::vector<int> numbers;
            if (!model_.PublishedNumbers(&numbers) || numbers.empty())
                return false;
            const std::time_t now = std::time(nullptr);
            const std::time_t local = now + static_cast<std::time_t>(LocalOffsetSeconds());
            const long long days = static_cast<long long>(local / 86400);
            const size_t idx = static_cast<size_t>(days % static_cast<long long>(numbers.size()));
            *number = numbers[idx];
            *title = "";
            *star = "";
            *done = false;
            ProblemSet dummy;
            (void)dummy;
            // 标题/难度直接从 problem 表取（题号已确定）
            if (!TitleOf(*number, title, star))
                return false;
            if (user_id != 0 && !SolvedToday(user_id, *number, done))
                return false;
            return true;
        }

        // 首页入口用：最新公开题单（不含条目明细）
        bool RecentSets(int limit, std::vector<ProblemSet> *out) { return model_.ListPublic(limit, out); }

    private:
        static int LocalOffsetSeconds()
        {
            std::time_t t = std::time(nullptr);
            std::tm local_tm;
            localtime_r(&t, &local_tm);
            return static_cast<int>(local_tm.tm_gmtoff);
        }

        bool TitleOf(int number, std::string *title, std::string *star)
        {
            // 复用 model 的 items 查询太重；这里单独查一次 problem
            return model_.ProblemTitle(number, title, star);
        }

        bool SolvedToday(uint64_t user_id, int number, bool *done)
        {
            return model_.SolvedNumber(user_id, number, done);
        }

        bool Validate(const std::string &title, const std::string &description, std::string *err)
        {
            if (title.empty())
            {
                *err = "题单标题不能为空";
                return false;
            }
            if (title.size() > 64)
            {
                *err = "题单标题过长（上限 64 字节）";
                return false;
            }
            if (description.size() > 512)
            {
                *err = "题单简介过长（上限 512 字节）";
                return false;
            }
            return true;
        }

        ProblemSetModel model_;
        ProblemSetView view_;
    };
}
