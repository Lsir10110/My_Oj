#pragma once
// M4-1：用户主页视图（hero + 统计卡 + 热力图 + 最近提交）。
// 只接收 model 的只读结构体，不访问数据库/不依赖 control。
#include <string>
#include <vector>
#include <map>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctemplate/template.h>
#include "../../../libs/common/Log.hpp"
#include "submission_model.hpp"
#include "user_model.hpp"
#include "oj_view.hpp"      // HtmlEscape / template_path
#include "common_view.hpp"  // ArenaNavHtml

namespace ns_view
{
    class UserHomeView
    {
    public:
        // 热力图窗口：含今天往前共 365 天，升序（dates.front() 是窗口第一天）。
        // 站点时区为 Asia/Shanghai（无夏令时）；跨时区部署需先统一时区（设计文档 R2）。
        static std::vector<std::string> WindowDates()
        {
            std::vector<std::string> dates;
            dates.reserve(365);
            std::time_t now = std::time(nullptr);
            std::tm day;
            localtime_r(&now, &day);
            day.tm_hour = 0;
            day.tm_min = 0;
            day.tm_sec = 0;
            day.tm_mday -= 364; // mktime 自动跨月/跨年
            std::time_t t = std::mktime(&day);
            for (int i = 0; i < 365; ++i)
            {
                std::tm d;
                localtime_r(&t, &d);
                char buf[16];
                std::strftime(buf, sizeof(buf), "%Y-%m-%d", &d);
                dates.push_back(buf);
                d.tm_mday += 1;
                t = std::mktime(&d);
            }
            return dates;
        }

        // 服务端生成热力图 SVG（53 列 × 7 行，首列对齐周日；补位格只占位、无 tooltip）。
        static std::string BuildHeatmap(const std::string &username,
                                        const std::vector<std::string> &dates,
                                        const std::vector<ns_submission_model::DailyCount> &daily)
        {
            std::map<std::string, int> counts;
            for (const auto &d : daily)
            {
                if (d.count > 0)
                    counts[d.date] = d.count;
            }

            // 窗口第一天是周几（0=周日），决定首列补几格
            int y = 0, m = 0, dd = 0;
            std::sscanf(dates.front().c_str(), "%d-%d-%d", &y, &m, &dd);
            std::tm first;
            std::memset(&first, 0, sizeof(first));
            first.tm_year = y - 1900;
            first.tm_mon = m - 1;
            first.tm_mday = dd;
            first.tm_hour = 12;
            std::mktime(&first);
            const int lead = first.tm_wday;
            const int kCols = 53, kRows = 7, kCell = 11, kGap = 3;
            const int kLeft = 26, kTop = 20;
            const int kWidth = kLeft + kCols * (kCell + kGap);
            const int kHeight = kTop + kRows * (kCell + kGap);

            std::string svg;
            svg.reserve(365 * 180);
            svg += "<svg class=\"heatmap-svg\" role=\"img\" aria-label=\"";
            svg += HtmlEscape(username);
            svg += " 最近 365 天提交热力图\" width=\"" + std::to_string(kWidth) +
                   "\" height=\"" + std::to_string(kHeight) + "\" viewBox=\"0 0 " +
                   std::to_string(kWidth) + " " + std::to_string(kHeight) + "\">";

            // 月份标签：某月第一天所在列；跨年时带上年份，避免首尾两个"12月"无法区分。
            // 长标签（带年份）与上一个标签至少隔 6 列，普通月份隔 3 列。
            std::string prev_month;
            std::string prev_label_year;
            int last_label_col = -100;
            for (int i = 0; i < 365; ++i)
            {
                const std::string month = dates[i].substr(5, 2);
                const std::string year = dates[i].substr(0, 4);
                if (i == 0 || month != prev_month)
                {
                    const int col = (lead + i) / 7;
                    const bool need_year = (i == 0 || year != prev_label_year);
                    const int min_gap = need_year ? 6 : 3;
                    if (i == 0 || col - last_label_col >= min_gap)
                    {
                        const std::string label = (need_year ? (year + "年") : std::string()) +
                                                  std::to_string(std::atoi(month.c_str())) + "月";
                        svg += "<text class=\"hm-label\" x=\"" + std::to_string(kLeft + col * (kCell + kGap)) +
                               "\" y=\"10\">" + label + "</text>";
                        last_label_col = col;
                        prev_label_year = year;
                    }
                    prev_month = month;
                }
            }

            // 星期标签（日/一/三/五；行 0 是周日）
            static const char *kWeekText[7] = {"日", "一", "", "三", "", "五", ""};
            for (int row = 0; row < 6; ++row)
            {
                if (kWeekText[row][0] == '\0')
                    continue;
                svg += "<text class=\"hm-label\" x=\"" + std::to_string(kLeft - 8) +
                       "\" y=\"" + std::to_string(kTop + row * (kCell + kGap) + kCell - 1) +
                       "\" text-anchor=\"end\">" + kWeekText[row] + "</text>";
            }

            // 补位格：首列不足 7 天的部分 + 最后一列不足 7 天的部分
            for (int i = 0; i < lead; ++i)
            {
                svg += "<rect class=\"h-pad\" data-pad=\"1\" x=\"" + std::to_string(kLeft) +
                       "\" y=\"" + std::to_string(kTop + i * (kCell + kGap)) +
                       "\" width=\"" + std::to_string(kCell) + "\" height=\"" + std::to_string(kCell) +
                       "\" rx=\"2\"/>";
            }
            for (int idx = lead + 365; idx < kCols * kRows; ++idx)
            {
                const int col = idx / 7, row = idx % 7;
                svg += "<rect class=\"h-pad\" data-pad=\"1\" x=\"" +
                       std::to_string(kLeft + col * (kCell + kGap)) +
                       "\" y=\"" + std::to_string(kTop + row * (kCell + kGap)) +
                       "\" width=\"" + std::to_string(kCell) + "\" height=\"" + std::to_string(kCell) +
                       "\" rx=\"2\"/>";
            }

            // 有效日格子：0 / 1–2 / 3–5 / 6–9 / ≥10 五级
            for (int i = 0; i < 365; ++i)
            {
                const int slot = lead + i;
                const int col = slot / 7, row = slot % 7;
                auto it = counts.find(dates[i]);
                const int n = (it == counts.end()) ? 0 : it->second;
                int level = 0;
                if (n >= 10)
                    level = 4;
                else if (n >= 6)
                    level = 3;
                else if (n >= 3)
                    level = 2;
                else if (n >= 1)
                    level = 1;
                svg += "<rect class=\"h-l" + std::to_string(level) + "\" x=\"" +
                       std::to_string(kLeft + col * (kCell + kGap)) + "\" y=\"" +
                       std::to_string(kTop + row * (kCell + kGap)) + "\" width=\"" +
                       std::to_string(kCell) + "\" height=\"" + std::to_string(kCell) +
                       "\" rx=\"2\" data-date=\"" + dates[i] + "\" data-count=\"" +
                       std::to_string(n) + "\"><title>" + dates[i] + "：" +
                       std::to_string(n) + " 次提交</title></rect>";
            }
            svg += "</svg>";
            return svg;
        }

        bool UserHomeExpandHtml(const ns_user_model::User &u,
                                const ns_submission_model::UserHomeStats &stats,
                                const std::vector<ns_submission_model::UserRecentRow> &recent,
                                const std::vector<ns_submission_model::DailyCount> &daily,
                                const std::vector<std::string> &dates,
                                std::string *html)
        {
            const std::string src_html = template_path + "user_home.html";
            ctemplate::TemplateDictionary root("user_home");
            root.SetValue("NAV", ArenaNavHtml());
            root.SetValue("FOOT", ArenaFootHtml());
            root.SetValue("username", HtmlEscape(u.username));
            root.SetValue("role_text", u.role == 1 ? "管理员" : "普通用户");
            root.SetValue("joined", u.create_time.size() >= 10 ? u.create_time.substr(0, 10)
                                                               : u.create_time);
            root.SetValue("total", std::to_string(stats.total));
            root.SetValue("solved", std::to_string(stats.solved));
            root.SetValue("attempted", std::to_string(stats.attempted));
            root.SetValue("ac", std::to_string(stats.ac));
            root.SetValue("active_days", std::to_string(stats.active_days));
            root.SetValue("heatmap_svg", BuildHeatmap(u.username, dates, daily));
            if (stats.attempted > 0)
            {
                // 题维度通过率，四舍五入到整数百分比
                const unsigned long long pct =
                    (stats.solved * 100 + stats.attempted / 2) / stats.attempted;
                root.SetValue("pass_rate", std::to_string(pct) + "%");
            }
            else
            {
                root.SetValue("pass_rate", "—");
            }

            if (!recent.empty())
            {
                root.AddSectionDictionary("has_recent");
                root.AddSectionDictionary("has_last_submit")->SetValue("last_submit", recent.front().create_time);
                for (const auto &r : recent)
                {
                    ctemplate::TemplateDictionary *sub = root.AddSectionDictionary("recent_list");
                    sub->SetValue("id", std::to_string(r.id));
                    sub->SetValue("number", HtmlEscape(r.question_number));
                    const bool judged = (r.state == "done");
                    sub->SetValue("verdict", judged ? HtmlEscape(r.verdict) : std::string("判题中"));
                    sub->SetValue("verdict_class", judged ? ("v-" + r.verdict) : std::string("v-PENDING"));
                    sub->SetValue("runtime", (r.time_ms > 0 || r.memory_kb > 0)
                                                 ? std::to_string(r.time_ms) + " ms / " +
                                                       MemoryText(r.memory_kb)
                                                 : std::string("—"));
                    sub->SetValue("time", HtmlEscape(r.create_time));
                    if (!r.title.empty())
                    {
                        sub->AddSectionDictionary("has_title")->SetValue("title", HtmlEscape(r.title));
                    }
                    else
                    {
                        sub->AddSectionDictionary("no_title");
                    }
                }
            }
            else
            {
                root.AddSectionDictionary("empty_recent");
            }

            ctemplate::Template *tpl = ctemplate::Template::GetTemplate(src_html, ctemplate::DO_NOT_STRIP);
            if (tpl == nullptr)
            {
                LOG(ERROR) << "模板加载失败：" << src_html << "\n";
                return false;
            }
            tpl->Expand(html, &root);
            return true;
        }
    };
} // namespace ns_view
