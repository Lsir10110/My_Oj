#pragma once
// M4-1：用户主页控制层。只做"查用户 → 取统计/最近提交 → 交给 view"的组装，
// 不拼 HTML、不写 SQL（SQL 在 submission_model.hpp）。
#include <string>
#include <vector>
#include "../../../libs/common/Log.hpp"
#include "user_model.hpp"
#include "submission_model.hpp"
#include "user_home_view.hpp"

namespace ns_user_home_control
{
    using namespace ns_log;

    class UserHomeControl
    {
    public:
        // 返回 false 表示"没有这个用户/用户被封禁"，由路由统一按 404 处理。
        // 查询/模板内部错误也返回 false（与 OneSubmission 等现有简化风格一致），并记日志。
        bool OneUserHome(const std::string &username, std::string *html)
        {
            ns_user_model::User user;
            if (!user_model_.SelectByName(username, &user))
                return false;
            // 封禁状态不对外暴露：与"用户不存在"一致返回 404
            if (user.status != 0)
                return false;

            ns_submission_model::UserHomeStats stats;
            if (!submission_model_.HomeStats(user.id, &stats))
            {
                LOG(ERROR) << "加载用户主页统计失败: " << username << "\n";
                return false;
            }
            std::vector<ns_submission_model::UserRecentRow> recent;
            if (!submission_model_.ListRecentByUser(user.id, 10, &recent))
            {
                LOG(ERROR) << "加载用户最近提交失败: " << username << "\n";
                return false;
            }

            // 热力图：窗口为"含今天往前 365 天"，起点按本地时区算好后交给 SQL（不依赖 MySQL 时区）。
            const std::vector<std::string> dates = ns_view::UserHomeView::WindowDates();
            std::vector<ns_submission_model::DailyCount> daily;
            if (!submission_model_.ListDailyCounts(user.id, dates.front() + " 00:00:00", &daily))
            {
                LOG(ERROR) << "加载用户热力图失败: " << username << "\n";
                return false;
            }
            for (const auto &d : daily)
            {
                if (d.count > 0 && d.date >= dates.front() && d.date <= dates.back())
                    ++stats.active_days;
            }
            return view_.UserHomeExpandHtml(user, stats, recent, daily, dates, html);
        }

    private:
        // 独立连接：与主 Control 的 model 不共享连接，避免主页查询和判题线程互相等锁
        ns_user_model::UserModel user_model_;
        ns_submission_model::SubmissionModel submission_model_;
        ns_view::UserHomeView view_;
    };
} // namespace ns_user_home_control
