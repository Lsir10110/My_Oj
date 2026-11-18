#pragma once
// 管理端鉴权与页面编排（P1）
//
// 设计要点（见 PLAN_USER_ADMIN.md 第四节）：
//   1. 角色现查库：CheckToken() 只验签名和黑名单，JWT 里的 role 是"签发那一刻"的快照。
//      如果直接信它，管理员被降权后还要等 token 过期才失效。这里拿到 sub 后再查一次 user 表，
//      改库立刻生效——管理接口调用频率极低，这次查询的成本可以忽略。
//   2. 守卫放在每个 handler 的第一行，前端隐藏入口只是"看不见"，不是权限。
//   3. 状态码分层：未登录 401（去登录）、已登录但无权限 403（给个说明页），便于前端区分。
//
// P1 只做"地基"：鉴权 + 一个占位页。题目管理（列表/新增/编辑/删除）在后续阶段接进来。

#include <string>
#include <jsoncpp/json/json.h>
#include "../comm/Log.hpp"
#include "user_control.hpp"
#include "oj_view.hpp"
#include "oj_model.hpp"
#include "admin_model.hpp"

namespace ns_admin_control
{
    using namespace ns_user_model;
    using namespace ns_user_control;
    using namespace ns_view;
    using namespace ns_log;

    class AdminControl
    {
    public:
        // user_ctrl 必须是进程里那一个全局实例：它带着注销黑名单和登录限流状态，
        // 自己 new 一个的话，用户在管理端就能用一个"已经注销"的 token。
        explicit AdminControl(UserControl *user_ctrl) : user_ctrl_(user_ctrl) {}
        // 返回值约定（配合 RequireAdmin 使用）：
        //    0  通过，out 填好当前管理员的用户信息
        //   -1  未登录 / token 失效 / token 指向的用户已不存在  → 401
        //   -2  已登录但不是管理员，或账号被停用（status != 0） → 403
        int CheckAdmin(const std::string &cookie_header, User *out)
        {
            Json::Value payload;
            if (!user_ctrl_->CheckToken(cookie_header, &payload))
                return -1;

            uint64_t uid = static_cast<uint64_t>(payload["sub"].asInt64());
            User u;
            if (!user_ctrl_->GetUserById(uid, &u))
                return -1; // 用户被删了：token 还没过期，但人已经不存在，按未登录处理

            if (u.role != 1)
                return -2; // 普通用户
            if (u.status != 0)
                return -2; // 已停用（顺带把 status 字段用起来，不再只是个摆设）

            if (out)
                *out = u;
            return 0;
        }

        // P3：题目列表 + 一致性自检（只读）
        bool ProblemList(std::string *html)
        {
            std::vector<ns_admin_model::AdminProblemRow> rows;
            std::vector<std::string> orphan_dirs;
            std::vector<std::string> legacy_only;
            if (!admin_model_.ListProblems(&rows, &orphan_dirs, &legacy_only))
                return false;
            return view_.AdminProblemsExpandHtml(rows, orphan_dirs, legacy_only, html);
        }

        // 渲染管理端的一页（含导航栏，未登录也能打开，只是内容要看鉴权结果）
        bool AdminPage(const std::string &title, const std::string &hint, std::string *html)
        {
            return view_.AdminExpandHtml(title, hint, html);
        }

        // 401 / 403 的错误页。不套 ctemplate：这两页要在"模板文件本身坏了"时也能渲染出来。
        static std::string ErrorPage(int status)
        {
            const bool unauth = (status == 401);
            std::string title = unauth ? "请先登录" : "无权访问";
            std::string hint = unauth
                                   ? "管理后台需要登录后使用。"
                                   : "当前账号不是管理员，无法进入管理后台。";
            std::string action = unauth
                                     ? "<a class=\"btn\" href=\"/login.html\">去登录</a>"
                                     : "<a class=\"btn\" href=\"/all_questions\">返回题库</a>";
            std::string html;
            html.reserve(1200);
            html += "<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"UTF-8\">";
            html += "<title>" + title + " - 在线OJ</title><style>";
            html += "body{margin:0;font-family:-apple-system,BlinkMacSystemFont,'PingFang SC',sans-serif;"
                    "background:#f1f5f9;color:#1e293b;display:flex;align-items:center;"
                    "justify-content:center;min-height:100vh}";
            html += ".box{background:#fff;border:1px solid #e2e8f0;border-radius:16px;padding:40px 48px;"
                    "box-shadow:0 12px 32px rgba(15,23,42,.08);text-align:center;max-width:420px}";
            html += "h1{font-size:20px;margin:0 0 12px}p{color:#64748b;font-size:14px;margin:0 0 24px}";
            html += ".btn{display:inline-block;background:#1d4ed8;color:#fff!important;text-decoration:none;"
                    "padding:10px 22px;border-radius:8px;font-size:14px}";
            html += "</style></head><body><div class=\"box\"><h1>" + title + "</h1><p>" + hint + "</p>";
            html += action + "</div></body></html>";
            return html;
        }

    private:
        UserControl *user_ctrl_;
        View view_;
        ns_admin_model::AdminModel admin_model_;
    };
}
