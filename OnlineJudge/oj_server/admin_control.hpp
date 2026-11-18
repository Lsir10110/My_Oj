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
#include <map>
#include <functional>
#include <cstdlib>
#include <cerrno>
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
        // reload：创建/修改题目后让 Control 里的题目缓存重新加载（走回调，避免 admin 层反向依赖 oj_control）
        explicit AdminControl(UserControl *user_ctrl, std::function<bool()> reload)
            : user_ctrl_(user_ctrl), reload_(std::move(reload)) {}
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

        // 手动触发题库重新加载（管理员在库里直接改过数据、或回归脚本清理测试题之后用）
        bool Reload() { return reload_(); }

        // P4：新增题目表单（vals 用于回填，error 非空时页面顶部显示红条）
        bool NewProblemForm(const std::map<std::string, std::string> &vals, const std::string &error, std::string *html)
        {
            return view_.AdminProblemFormExpandHtml(vals, error, false, "", html);
        }

        // P5：编辑表单（从库里 + 磁盘读出当前内容回填；error 非空时用提交上来的内容回填）
        bool EditProblemForm(const std::string &number, const std::map<std::string, std::string> &vals,
                             const std::string &error, std::string *html)
        {
            if (error.empty() && vals.empty())
            {
                ns_admin_model::NewProblem np;
                std::string err;
                if (!admin_model_.LoadForEdit(number, &np, &err))
                {
                    LOG(ERROR) << "读取题目 " << number << " 失败：" << err << "\n";
                    return false;
                }
                std::map<std::string, std::string> loaded;
                loaded["title"] = np.title;
                loaded["star"] = np.star;
                loaded["mode"] = np.mode;
                loaded["cpu_limit"] = std::to_string(np.cpu_limit);
                loaded["mem_limit"] = std::to_string(np.mem_limit);
                loaded["desc"] = np.desc;
                loaded["header"] = np.header;
                loaded["tail"] = np.tail;
                loaded["cases"] = np.cases;
                return view_.AdminProblemFormExpandHtml(loaded, "", true, number, html);
            }
            return view_.AdminProblemFormExpandHtml(vals, error, true, number, html);
        }

        // P5：保存编辑。题号不参与修改。
        bool UpdateProblem(const std::string &number, const std::map<std::string, std::string> &form, std::string *err)
        {
            ns_admin_model::NewProblem np;
            if (!BuildNewProblem(form, &np, err))
                return false;
            if (!admin_model_.UpdateProblem(number, np, err))
                return false;
            if (!reload_())
                LOG(ERROR) << "题目已更新，但重新加载题目缓存失败（重启 oj_server 后生效）\n";
            return true;
        }

        // P4/P5 公共：表单 -> NewProblem + 校验
        bool BuildNewProblem(const std::map<std::string, std::string> &form, ns_admin_model::NewProblem *np, std::string *err)
        {
            np->title = Trim(Field(form, "title"));
            np->star = Trim(Field(form, "star"));
            np->mode = Trim(Field(form, "mode"));
            np->desc = Field(form, "desc");
            np->header = Field(form, "header");
            np->tail = Field(form, "tail");
            np->cases = Field(form, "cases");

            if (np->title.empty())
                return Fail(err, "标题不能为空");
            if (np->title.size() > 64)
                return Fail(err, "标题过长（上限 64 字节）");
            if (np->star.size() > 16)
                return Fail(err, "难度字段过长（上限 16 字节）");
            if (np->mode != "func" && np->mode != "acm")
                return Fail(err, "判题模式只能选 func 或 acm");
            if (!ParseInt(Field(form, "cpu_limit"), 1, 60, &np->cpu_limit))
                return Fail(err, "时间限制必须是 1~60 之间的整数（秒）");
            if (!ParseInt(Field(form, "mem_limit"), 1, 1048576, &np->mem_limit))
                return Fail(err, "内存限制必须是 1~1048576 之间的整数（KB）");
            if (np->desc.empty())
                return Fail(err, "题面（desc.txt）不能为空");
            if (np->desc.size() > 60000)
                return Fail(err, "题面过长（上限 60000 字节）");
            if (np->header.empty())
                return Fail(err, "编辑区模板（header.cpp）不能为空");
            if (np->header.size() > 65536)
                return Fail(err, "模板过长（上限 65536 字节）");
            if (np->mode == "func")
            {
                if (np->tail.empty())
                    return Fail(err, "函数式题目必须提供测试代码（tail.cpp）");
                if (np->tail.size() > 65536)
                    return Fail(err, "测试代码过长（上限 65536 字节）");
            }
            else if (np->cases.size() > 256 * 1024)
            {
                return Fail(err, "用例文本过长（上限 256KB）");
            }
            return true;
        }

        // P4：校验并创建题目。返回 false 时 err 是可以直接展示给管理员的完整原因。
        bool CreateProblem(const std::map<std::string, std::string> &form, std::string *err, std::string *number)
        {
            ns_admin_model::NewProblem np;
            if (!BuildNewProblem(form, &np, err))
                return false;

            if (!admin_model_.CreateProblem(np, err, number))
                return false;

            if (!reload_())
                LOG(ERROR) << "题目已创建，但重新加载题目缓存失败（重启 oj_server 后生效）\n";
            return true;
        }

        // P6：下线题目（归档目录 + status=1），成功后刷新题库缓存
        bool OfflineProblem(const std::string &number, std::string *err)
        {
            if (!admin_model_.OfflineProblem(number, err))
                return false;
            if (!reload_())
                LOG(ERROR) << "题目已下线，但重新加载题目缓存失败（重启 oj_server 后生效）\n";
            return true;
        }

        // P6：恢复题目（把归档目录挪回来 + status=0）
        bool RestoreProblem(const std::string &number, std::string *err)
        {
            if (!admin_model_.RestoreProblem(number, err))
                return false;
            if (!reload_())
                LOG(ERROR) << "题目已恢复，但重新加载题目缓存失败（重启 oj_server 后生效）\n";
            return true;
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
        static std::string Field(const std::map<std::string, std::string> &m, const std::string &k)
        {
            auto it = m.find(k);
            return it == m.end() ? std::string() : it->second;
        }

        static bool Fail(std::string *err, const std::string &msg)
        {
            if (err)
                *err = msg;
            return false;
        }

        static std::string Trim(const std::string &s)
        {
            const char *ws = " \t\r\n";
            size_t b = s.find_first_not_of(ws);
            if (b == std::string::npos)
                return "";
            size_t e = s.find_last_not_of(ws);
            return s.substr(b, e - b + 1);
        }

        // 严格整数：不接受 "12abc"、空串、溢出
        static bool ParseInt(const std::string &s, int lo, int hi, int *out)
        {
            std::string t = Trim(s);
            if (t.empty())
                return false;
            errno = 0;
            char *end = nullptr;
            long v = std::strtol(t.c_str(), &end, 10);
            if (errno != 0 || end == nullptr || *end != '\0' || v < lo || v > hi)
                return false;
            *out = static_cast<int>(v);
            return true;
        }

        UserControl *user_ctrl_;
        View view_;
        std::function<bool()> reload_;
        ns_admin_model::AdminModel admin_model_;
    };
}
