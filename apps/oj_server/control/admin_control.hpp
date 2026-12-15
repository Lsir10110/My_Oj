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
#include <sstream>
#include <mutex>
#include <vector>
#include <jsoncpp/json/json.h>
#include "../../../libs/common/Log.hpp"
#include "user_control.hpp"
#include "oj_view.hpp"
#include "oj_model.hpp"
#include "admin_model.hpp"
#include "admin_log_model.hpp"
#include "forum_model.hpp"
#include "metric_model.hpp"
#include "metric_alert.hpp"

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
        // metrics_json：取一份运行指标（由 Control 提供）。同样走回调，
        // 管理端不需要知道队列/调度是怎么实现的，只负责把 JSON 渲染成页面。
        // rejudge：M3-1 的重判回调（由 Control 提供，避免 admin 层反向依赖 oj_control）。
        // 入参 scope = "submission" | "problem"，key = 提交 id 或题号；
        // 返回重置条数（0=被拒绝，detail/err 说明），-1=内部错误。
        explicit AdminControl(UserControl *user_ctrl, std::function<bool()> reload,
                              std::function<std::string()> metrics_json,
                              std::function<int(const std::string &, const std::string &, std::string *, std::string *)> rejudge)
            : user_ctrl_(user_ctrl), reload_(std::move(reload)),
              metrics_json_(std::move(metrics_json)), rejudge_(std::move(rejudge))
        {
            LoadMetricConfig();
            LOG(INFO) << "指标采样配置：interval=" << metric_interval_sec_ << "s，保留 "
                      << metric_retention_days_ << " 天，pending>=" << alert_config_.pending_threshold
                      << "，offline>=" << alert_config_.offline_threshold
                      << "，SE 率>=" << alert_config_.fail_rate_pct << "%（最少 "
                      << alert_config_.fail_min_done << " 条），持续提醒间隔 "
                      << alert_config_.remind_sec << " 秒\n";
        }
        // 返回值约定（配合 RequireAdmin 使用）：
        //    0  通过，out 填好当前管理员的用户信息
        //   -1  未登录 / token 失效 / token 指向的用户已不存在  → 401
        //   -2  已登录但不是管理员，或账号被停用（status != 0） → 403
        int CheckAdmin(const std::string &cookie_header, User *out)
        {
            Json::Value payload;
            if (!user_ctrl_->CheckToken(cookie_header, &payload, false))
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
                loaded["header_py"] = np.header_py;
                loaded["tail_py"] = np.tail_py;
                loaded["cases"] = np.cases;
                loaded["tags"] = np.tags;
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
            // 兼容 A3 之前只认识 C++ 模板的调用方：表单里完全没带 Python 字段时，
            // 保留磁盘上已有的 header.py/tail.py；显式提交（哪怕为空）才覆盖或清空。
            if (np.mode == "func" && form.find("header_py") == form.end() && form.find("tail_py") == form.end())
            {
                ns_admin_model::NewProblem old;
                std::string old_err;
                if (admin_model_.LoadForEdit(number, &old, &old_err))
                {
                    np.header_py = old.header_py;
                    np.tail_py = old.tail_py;
                    // 旧磁盘若是半套模板，不把不完整状态再写回去
                    if (np.header_py.empty() != np.tail_py.empty())
                    {
                        *err = "Python 模板 header.py 与 tail.py 必须同时填写";
                        return false;
                    }
                }
            }
            if (!admin_model_.UpdateProblem(number, np, err))
                return false;
            if (!reload_())
                LOG(ERROR) << "题目已更新，但重新加载题目缓存失败（重启 oj_server 后生效）\n";
            return true;
        }

        // 标签归一化：split 逗号 → trim → 去空/去重 → 拼回 "a,b,c"
        static bool NormalizeTags(const std::string &raw, std::string *out, std::string *err)
        {
            std::vector<std::string> parts;
            ns_util::StringUtil::SplitString(raw, &parts, ",");
            std::vector<std::string> kept;
            for (size_t i = 0; i < parts.size(); i++)
            {
                std::string t = Trim(parts[i]);
                if (t.empty())
                    continue;
                if (t.size() > 16)
                    return Fail(err, "标签「" + t + "」过长（单个上限 16 字节）");
                bool dup = false;
                for (size_t j = 0; j < kept.size(); j++)
                    if (kept[j] == t)
                        dup = true;
                if (!dup)
                    kept.push_back(t);
            }
            if (kept.size() > 8)
                return Fail(err, "标签最多 8 个");
            std::string joined;
            for (size_t i = 0; i < kept.size(); i++)
            {
                if (i)
                    joined += ",";
                joined += kept[i];
            }
            if (joined.size() > 120)
                return Fail(err, "标签总长度过大（上限 120 字节）");
            *out = joined;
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
            np->header_py = Field(form, "header_py");
            np->tail_py = Field(form, "tail_py");
            np->cases = Field(form, "cases");
            // 标签：逗号分隔，归一化成"无空格、去重、最多 8 个、每个 ≤16 字节"。
            // 存库形式必须规范，否则题库页的 FIND_IN_SET 筛选会漏掉带空格的写法。
            if (!NormalizeTags(Field(form, "tags"), &np->tags, err))
                return false;

            if (np->title.empty())
                return Fail(err, "标题不能为空");
            if (np->title.size() > 64)
                return Fail(err, "标题过长（上限 64 字节）");
            if (np->star.size() > 16)
                return Fail(err, "难度字段过长（上限 16 字节）");
            if (np->mode != "func" && np->mode != "acm")
                return Fail(err, "判题模式只能选 func 或 acm");
            // Python 函数式模板只对函数式题有意义；ACM 走通用模板，提交时忽略这两个字段。
            if (np->mode != "func")
            {
                np->header_py.clear();
                np->tail_py.clear();
            }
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
                if (np->header_py.empty() != np->tail_py.empty())
                    return Fail(err, "Python 模板 header.py 与 tail.py 必须同时填写");
                if (np->header_py.size() > 65536)
                    return Fail(err, "Python 模板 header.py 过长（上限 65536 字节）");
                if (np->tail_py.size() > 65536)
                    return Fail(err, "Python 测试代码 tail.py 过长（上限 65536 字节）");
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

        // === P9：用户管理 ===
        // 三条保护规则，都是"管理员最容易把自己锁在门外"的坑：
        //   1) 不能改自己的角色/状态（想降权就让另一个管理员来改）；
        //   2) 不能把这一个还在岗的管理员降成普通用户（防止系统里一个管理员都不剩）；
        //   3) 目标用户必须存在。
        bool UsersPage(const std::string &keyword, int status_filter, int page,
                       const std::string &error, std::string *html)
        {
            const int kPageSize = 50;
            // 搜索词只用于展示和 LIKE；超长输入在入口截断，避免进入 SQL 和页面。
            const std::string kw = keyword.size() > 128 ? keyword.substr(0, 128) : keyword;
            std::vector<ns_user_model::UserRow> rows;
            std::string err = error;
            int total = 0;
            if (!user_ctrl_->ListUsers(kw, status_filter, page, kPageSize, &rows, &total))
                err = "读取用户列表失败";
            int max_page = (total + kPageSize - 1) / kPageSize;
            if (max_page < 1)
                max_page = 1;
            int cur = page < 1 ? 1 : (page > max_page ? max_page : page);
            return view_.AdminUsersExpandHtml(rows, kw, status_filter, cur, max_page, total, err, html);
        }

        bool ChangeUserRole(uint64_t id, int role, const ns_user_model::User &admin, std::string *err)
        {
            User target;
            if (!user_ctrl_->GetUserById(id, &target))
                return Fail(err, "用户不存在");
            if (target.id == admin.id)
                return Fail(err, "不能修改自己的角色（请让另一个管理员操作）");
            if (role != 1 && target.role == 1 && user_ctrl_->CountActiveAdmins() <= 1)
                return Fail(err, "这是最后一个在岗的管理员，不能降权");
            if (!user_ctrl_->SetUserRole(id, role))
                return Fail(err, "更新角色失败");
            LOG(INFO) << "管理员 " << admin.username << " 将用户 " << target.username
                      << " 的角色改为 " << role << "\n";
            return true;
        }

        bool ChangeUserStatus(uint64_t id, int status, const ns_user_model::User &admin, std::string *err)
        {
            User target;
            if (!user_ctrl_->GetUserById(id, &target))
                return Fail(err, "用户不存在");
            if (target.id == admin.id)
                return Fail(err, "不能封禁自己");
            if (status != 0 && target.role == 1 && user_ctrl_->CountActiveAdmins() <= 1)
                return Fail(err, "这是最后一个在岗的管理员，不能封禁");
            if (!user_ctrl_->SetUserStatus(id, status))
                return Fail(err, "更新状态失败");
            LOG(INFO) << "管理员 " << admin.username << " 将用户 " << target.username
                      << " 的状态改为 " << status << "\n";
            return true;
        }

        // 管理员强制下线：只递增 token_version，不封号、不改角色；用户可立即重新登录。
        // 自己不能踢自己——那和"退出登录"等价，容易误操作，直接提示即可。
        bool KickUser(uint64_t id, const ns_user_model::User &admin, std::string *err)
        {
            User target;
            if (!user_ctrl_->GetUserById(id, &target))
                return Fail(err, "用户不存在");
            if (target.id == admin.id)
                return Fail(err, "不能强制自己下线（请直接退出登录）");
            if (!user_ctrl_->BumpTokenVersion(id))
                return Fail(err, "强制下线失败");
            LOG(INFO) << "管理员 " << admin.username << " 强制下线用户 " << target.username << "\n";
            return true;
        }

        // P7：用例列表页。题目不是 ACM 或没有 cases/ 时，把原因当成页面顶部的提示渲染出来。
        bool CasesPage(const std::string &number, const std::string &error, std::string *html)
        {
            std::vector<ns_admin_model::CaseManager::CaseData> cases;
            std::string err = error;
            if (err.empty())
            {
                std::string list_err;
                if (!admin_model_.ListCases(number, &cases, &list_err))
                    err = list_err;
            }
            else
            {
                admin_model_.ListCases(number, &cases, &err); // 仅为了展示已有用例
            }
            return view_.AdminCasesExpandHtml(number, cases, err, html);
        }

        bool AddCase(const std::string &number, const std::string &in, const std::string &out, std::string *err)
        {
            if (in.size() > ns_admin_model::kMaxCaseBytes || out.size() > ns_admin_model::kMaxCaseBytes)
                return Fail(err, "单组输入/输出不能超过 64KB");
            return admin_model_.AddCase(number, in, out, err);
        }

        bool UpdateCase(const std::string &number, int idx, const std::string &in, const std::string &out, std::string *err)
        {
            if (in.size() > ns_admin_model::kMaxCaseBytes || out.size() > ns_admin_model::kMaxCaseBytes)
                return Fail(err, "单组输入/输出不能超过 64KB");
            return admin_model_.UpdateCase(number, idx, in, out, err);
        }

        bool DeleteCase(const std::string &number, int idx, std::string *err)
        {
            return admin_model_.DeleteCase(number, idx, err);
        }

        // P7：记一条审计日志。失败只打日志，不影响管理操作本身。
        void Audit(const ns_user_model::User &admin, const std::string &action,
                   const std::string &target, const std::string &detail, const std::string &ip)
        {
            ns_admin_log_model::AdminLogEntry e;
            e.admin_id = admin.id;
            e.admin_name = admin.username;
            e.action = action;
            e.target = target;
            e.detail = detail;
            e.ip = ip;
            if (!log_model_.Insert(e))
                LOG(ERROR) << "审计日志写入失败（操作本身已生效）action=" << action << " target=" << target << "\n";
        }

        // M3-1：重判（单条/按题）。成功写一条审计日志（含原结论），失败不动数据。
        // scope = submission | problem；key = 提交 id 或题号。返回重置条数，0 表示被拒绝。
        int Rejudge(const User &admin, const std::string &scope, const std::string &key,
                    const std::string &ip, std::string *detail, std::string *err)
        {
            std::string d;
            int n = rejudge_(scope, key, &d, err);
            if (n > 0)
            {
                if (d.size() > 900) // detail 列 VARCHAR(1024)，留余量
                    d.resize(900);
                Audit(admin, "rejudge", scope + ":" + key, d, ip);
            }
            if (detail)
                *detail = d;
            return n;
        }

        // C-2：审计日志留存。返回删除条数，-1 表示失败。
        int CleanupLogs(int days, int *deleted)
        {
            int n = log_model_.DeleteBefore(days);
            if (deleted)
                *deleted = n;
            if (n > 0)
                LOG(INFO) << "清理审计日志 " << n << " 条（保留 " << days << " 天）\n";
            return n;
        }

        // P7/P10：审计日志页面（支持按动作/管理员/对象/日期过滤 + 分页）
        bool LogList(const ns_admin_log_model::LogQuery &q, std::string *html)
        {
            std::vector<ns_admin_log_model::AdminLogEntry> rows;
            int total = 0;
            if (!log_model_.ListFiltered(q, &rows, &total))
                return false;
            int page_size = q.page_size < 1 ? 1 : q.page_size;
            int max_page = (total + page_size - 1) / page_size;
            if (max_page < 1)
                max_page = 1;
            int page = q.page < 1 ? 1 : (q.page > max_page ? max_page : q.page);
            return view_.AdminLogsExpandHtml(rows, q, page, max_page, total, html);
        }

        // M2-2：按当前过滤条件导出审计 CSV。最多 10000 行，避免一次导出拖垮进程。
        bool LogExportCsv(const ns_admin_log_model::LogQuery &q, const ns_user_model::User &admin,
                          const std::string &ip, std::string *csv, int *count)
        {
            if (csv == nullptr || count == nullptr)
                return false;
            const int kPageSize = 200;
            const int kMaxRows = 10000;
            std::string out = "\xEF\xBB\xBFid,time,admin,action,target,detail,ip\n";
            auto csv_escape = [](const std::string &v) {
                bool need_quote = v.find_first_of(",\"\r\n") != std::string::npos;
                if (!need_quote)
                    return v;
                std::string r = "\"";
                for (size_t i = 0; i < v.size(); i++)
                {
                    if (v[i] == '\"')
                        r += "\"\"";
                    else
                        r += v[i];
                }
                r += "\"";
                return r;
            };
            ns_admin_log_model::LogQuery page_q = q;
            page_q.page = 1;
            page_q.page_size = kPageSize;
            int total = 0;
            int exported = 0;
            while (exported < kMaxRows)
            {
                std::vector<ns_admin_log_model::AdminLogEntry> rows;
                if (!log_model_.ListFiltered(page_q, &rows, &total))
                    return false;
                for (size_t i = 0; i < rows.size() && exported < kMaxRows; i++)
                {
                    const ns_admin_log_model::AdminLogEntry &e = rows[i];
                    out += std::to_string(e.id) + "," + csv_escape(e.create_time) + "," +
                           csv_escape(e.admin_name) + "," + csv_escape(e.action) + "," +
                           csv_escape(e.target) + "," + csv_escape(e.detail) + "," +
                           csv_escape(e.ip) + "\n";
                    exported++;
                }
                if (static_cast<int>(rows.size()) < kPageSize || exported >= total)
                    break;
                page_q.page++;
            }
            *csv = out;
            *count = exported;
            std::string detail = "导出 " + std::to_string(exported) + " 条";
            if (!q.action.empty())
                detail += "，动作=" + q.action;
            if (!q.from_date.empty() || !q.to_date.empty())
                detail += "，日期=" + q.from_date + "~" + q.to_date;
            Audit(admin, "log_export", "", detail, ip);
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

        // P3：题目列表 + 一致性自检（只读）；notice 用来回显"清理孤儿目录"的结果
        bool ProblemList(const std::string &notice, std::string *html)
        {
            std::vector<ns_admin_model::AdminProblemRow> rows;
            std::vector<std::string> orphan_dirs;
            std::vector<std::string> legacy_only;
            if (!admin_model_.ListProblems(&rows, &orphan_dirs, &legacy_only))
                return false;
            return view_.AdminProblemsExpandHtml(rows, orphan_dirs, legacy_only, notice, html);
        }

        // N2：把孤儿目录归档到 questions/_deleted/orphan-<时间戳>/，顺手清一次超龄暂存残留。
        // 只有真的动了盘才写审计，避免"点一下按钮一条日志"把日志刷满。
        bool CleanOrphans(const ns_user_model::User &admin, const std::string &ip, std::string *msg)
        {
            std::vector<std::string> moved;
            std::string err;
            if (!admin_model_.CleanOrphans(&moved, &err))
            {
                *msg = "清理失败：" + err;
                return false;
            }
            int staged = admin_model_.CleanStaging(24 * 60 * 60); // 1 天前的残留才清

            std::string detail;
            if (moved.empty())
                detail = "没有孤儿目录";
            else
            {
                detail = "归档 " + std::to_string(moved.size()) + " 个孤儿目录：";
                for (size_t i = 0; i < moved.size(); i++)
                    detail += (i ? "、" : "") + moved[i];
            }
            if (staged > 0)
                detail += "；清理暂存残留 " + std::to_string(staged) + " 项";
            *msg = detail;
            if (!moved.empty() || staged > 0)
                Audit(admin, "clean_orphans", "-", detail, ip);
            return true;
        }

        // 渲染管理端的一页（含导航栏，未登录也能打开，只是内容要看鉴权结果）
        // N4：运行指标页。数据由 Control 以 JSON 提供，这里只做解析 + 渲染，
        // 解析失败就返回 false（页面 500），不要渲染出一堆 0 让人误以为"队列空了"。
        // 邮件自检：只把 backend/url/from/base_url 和队列计数带到页面，授权码永远不出现在 HTML 里
        bool MailPage(const ns_user_model::User &admin, std::string *html,
                      const std::string &result = "", const std::string &error = "")
        {
            const MailInfo info = user_ctrl_->GetMailInfo();
            MailStatus m;
            m.backend = info.backend;
            m.url = info.url;
            m.from = info.from;
            m.base_url = info.base_url;
            m.pending = info.queue.pending;
            m.sent = info.queue.sent;
            m.retried = info.queue.retried;
            m.failed = info.queue.failed;
            m.last_error = info.queue.last_error;
            m.last_error_to = info.queue.last_error_to;
            m.last_error_at = info.queue.last_error_at;
            return view_.AdminMailExpandHtml(m, admin.email, result, error, html);
        }

        bool SendTestMail(const std::string &to, const ns_user_model::User &admin,
                          const std::string &ip, std::string *msg, std::string *err)
        {
            std::string e;
            if (!user_ctrl_->SendTestMail(to, &e))
            {
                *err = e.empty() ? "发送失败，请查看服务日志" : e;
                return false;
            }
            Audit(admin, "mail_test", to, "发送测试邮件", ip);
            const MailInfo info = user_ctrl_->GetMailInfo();
            *msg = "测试邮件已发送至 " + to;
            if (info.backend == "log")
                *msg += "（当前是 log 后端，正文在服务日志里）";
            return true;
        }

        // M2-1：取一份实时快照写入 metric_sample，并按阈值判断是否告警。
        // 由 main 的后台线程周期调用；任何异常只落日志，不抛、不影响请求。
        bool SampleMetrics()
        {
            const std::string raw = metrics_json_ ? metrics_json_() : std::string();
            MetricsData d;
            if (!ParseMetricsJson(raw, &d))
            {
                LOG(WARNING) << "指标采样：无法解析实时指标 JSON，本轮跳过\n";
                return false;
            }

            ns_metric_model::MetricSample s;
            s.pending = d.pending;
            s.judging = d.judging;
            s.done = d.done;
            s.total = d.total;
            s.online_machines = d.online_machines;
            s.total_machines = d.total_machines;
            s.recent_done = d.recent_count;
            s.recent_failed = d.recent_failed;
            s.avg_time_ms = d.avg_ms;
            s.max_time_ms = d.max_ms;
            s.avg_wait_ms = d.avg_wait_ms < 0 ? 0 : d.avg_wait_ms;
            s.max_wait_ms = d.max_wait_ms < 0 ? 0 : d.max_wait_ms;
            s.avg_compile_ms = d.avg_compile_ms < 0 ? 0 : d.avg_compile_ms;
            s.max_compile_ms = d.max_compile_ms < 0 ? 0 : d.max_compile_ms;
            s.avg_run_wall_ms = d.avg_run_wall_ms < 0 ? 0 : d.avg_run_wall_ms;
            s.max_run_wall_ms = d.max_run_wall_ms < 0 ? 0 : d.max_run_wall_ms;
            s.recent_requeues = d.recent_requeues < 0 ? 0 : d.recent_requeues;
            s.recent_backend_failures = d.recent_backend_failures < 0 ? 0 : d.recent_backend_failures;
            s.min_disk_free_mb = (int)(d.min_disk_free_mb < 0 ? 0 : d.min_disk_free_mb);
            s.sum_temp_bytes = d.sum_temp_bytes < 0 ? 0 : d.sum_temp_bytes;
            if (!metric_model_.Insert(s))
                LOG(WARNING) << "指标采样落库失败，本轮跳过（不影响判题）\n";

            ns_metric_alert::AlertInput in;
            in.pending = d.pending;
            in.online = d.online_machines;
            in.total = d.total_machines;
            in.recent_done = d.recent_count;
            in.recent_failed = d.recent_failed;
            in.now_sec = static_cast<long long>(time(nullptr));
            std::vector<ns_metric_alert::AlertEvent> events;
            {
                std::lock_guard<std::mutex> lock(alert_mtx_);
                events = ns_metric_alert::Evaluate(in, alert_config_, &alert_state_);
            }
            for (size_t i = 0; i < events.size(); i++)
                EmitMetricAlert(events[i], d);
            return true;
        }

        // M2-1a：按 OJ_METRIC_RETENTION_DAYS 清理采样；0 表示不清理。
        int CleanupMetricSamples()
        {
            if (metric_retention_days_ <= 0)
                return 0;
            int n = metric_model_.DeleteBefore(metric_retention_days_);
            if (n > 0)
                LOG(INFO) << "清理指标采样 " << n << " 条（保留 " << metric_retention_days_ << " 天）\n";
            return n;
        }

        static std::string FormatEpoch(long long sec)
        {
            if (sec <= 0)
                return "";
            time_t t = static_cast<time_t>(sec);
            struct tm tm_buf;
            localtime_r(&t, &tm_buf);
            char buf[32];
            strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm_buf);
            return buf;
        }

        static std::string PhaseLabel(const std::string &phase)
        {
            if (phase == "trigger")
                return "触发";
            if (phase == "reminder")
                return "持续";
            if (phase == "recover")
                return "恢复";
            return "告警";
        }

        bool MetricsPage(std::string *html)
        {
            const std::string raw = metrics_json_ ? metrics_json_() : std::string();
            MetricsData d;
            if (!ParseMetricsJson(raw, &d))
            {
                LOG(ERROR) << "获取运行指标失败：Control 没有返回可解析的 JSON\n";
                return false;
            }
            d.sample_interval_sec = metric_interval_sec_;

            // 趋势取最近 60 个采样点（默认约 1 小时）；表为空时页面显示占位。
            std::vector<ns_metric_model::MetricSample> samples;
            if (metric_model_.Recent(60, &samples))
            {
                for (size_t i = 0; i < samples.size(); i++)
                {
                    MetricsTrendRow r;
                    r.time = samples[i].sample_time;
                    r.pending = samples[i].pending;
                    r.online = samples[i].online_machines;
                    r.total = samples[i].total_machines;
                    r.recent_done = samples[i].recent_done;
                    r.recent_failed = samples[i].recent_failed;
                    r.fail_pct = ns_metric_alert::FailurePct(samples[i].recent_failed,
                                                             samples[i].recent_done);
                    r.avg_ms = samples[i].avg_time_ms;
                    r.max_ms = samples[i].max_time_ms;
                    r.avg_wait_ms = samples[i].avg_wait_ms;
                    r.avg_compile_ms = samples[i].avg_compile_ms;
                    d.trend.push_back(r);
                }
            }

            // 最近告警从审计日志取；和 /admin/logs 是同一份记录。
            std::vector<ns_admin_log_model::AdminLogEntry> logs;
            if (log_model_.ListRecent(60, &logs))
            {
                for (size_t i = 0; i < logs.size() && d.alerts.size() < 5; i++)
                {
                    if (logs[i].action != "metric_alert")
                        continue;
                    MetricsAlert a;
                    a.time = logs[i].create_time;
                    a.kind = logs[i].target;
                    a.detail = logs[i].detail;
                    d.alerts.push_back(a);
                }
            }

            // 活动告警与阈值配置（内存态，重启后重新触发）。
            ns_metric_alert::AlertState st;
            ns_metric_alert::AlertConfig cfg;
            {
                std::lock_guard<std::mutex> lock(alert_mtx_);
                st = alert_state_;
                cfg = alert_config_;
            }
            d.alert_pending_threshold = cfg.pending_threshold;
            d.alert_offline_threshold = cfg.offline_threshold;
            d.alert_fail_rate_pct = cfg.fail_rate_pct;
            d.alert_fail_min_done = cfg.fail_min_done;
            d.alert_remind_sec = cfg.remind_sec;
            auto add_active = [&d](const std::string &kind, const ns_metric_alert::AlertTrack &t) {
                if (!t.active)
                    return;
                MetricsActiveAlert a;
                a.kind = kind;
                a.since = FormatEpoch(t.since);
                a.last_notify = FormatEpoch(t.last_notify);
                a.detail = t.detail;
                d.active_alerts.push_back(a);
            };
            add_active("queue_backlog", st.queue);
            add_active("judge_machine_offline", st.machine);
            add_active("judge_failure_rate", st.failure);
            return view_.AdminMetricsExpandHtml(d, html);
        }

        // D3-b：/admin/metrics.json 的 Admin 包装：保留 Control 的基础字段，合并活动告警与只读配置。
        std::string MetricsJson()
        {
            const std::string base = metrics_json_ ? metrics_json_() : std::string();
            Json::Value root;
            Json::Reader reader;
            if (base.empty() || !reader.parse(base, root))
                return base;
            ns_metric_alert::AlertState st;
            ns_metric_alert::AlertConfig cfg;
            {
                std::lock_guard<std::mutex> lock(alert_mtx_);
                st = alert_state_;
                cfg = alert_config_;
            }
            Json::Value active(Json::arrayValue);
            auto add = [&active](const char *kind, const ns_metric_alert::AlertTrack &t) {
                if (!t.active)
                    return;
                Json::Value a;
                a["kind"] = kind;
                a["since"] = FormatEpoch(t.since);
                a["last_notify"] = FormatEpoch(t.last_notify);
                a["detail"] = t.detail;
                active.append(a);
            };
            add("queue_backlog", st.queue);
            add("judge_machine_offline", st.machine);
            add("judge_failure_rate", st.failure);
            root["alerts"]["active"] = active;
            root["alerts"]["config"]["pending_threshold"] = cfg.pending_threshold;
            root["alerts"]["config"]["offline_threshold"] = cfg.offline_threshold;
            root["alerts"]["config"]["fail_rate_pct"] = cfg.fail_rate_pct;
            root["alerts"]["config"]["fail_min_done"] = cfg.fail_min_done;
            root["alerts"]["config"]["remind_sec"] = (Json::Int64)cfg.remind_sec;
            Json::StreamWriterBuilder wb;
            wb["emitUTF8"] = true;
            wb["indentation"] = "";
            return Json::writeString(wb, root);
        }

        bool AdminPage(const std::string &title, const std::string &hint, std::string *html)
        {
            return view_.AdminExpandHtml(title, hint, html);
        }

        // 把任意文本编成 query 值（只保留 RFC 3986 的 unreserved，其余 %XX）。
        // 用于"清理结果"这种可能含中文的提示：直接拼进 Location 头会被浏览器/httplib 编坏。
        static std::string EncodeQuery(const std::string &in)
        {
            static const char *hex = "0123456789ABCDEF";
            std::string out;
            for (unsigned char c : in)
            {
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
                    out.push_back(static_cast<char>(c));
                else
                {
                    out.push_back('%');
                    out.push_back(hex[c >> 4]);
                    out.push_back(hex[c & 0x0F]);
                }
            }
            return out;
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

        // ==================== F4：论坛管理 ====================

        bool AdminForumPosts(const std::string &keyword, int status_filter, int page,
                             const std::string &error, std::string *html)
        {
            const int kPageSize = 20;
            std::vector<ns_forum_model::AdminPostRow> rows;
            int total = 0;
            if (!forum_model_.ListAdminPosts(keyword, status_filter, page < 1 ? 1 : page, kPageSize,
                                             &rows, &total))
                return view_.AdminForumPostsExpandHtml(rows, keyword, status_filter, 1, 1, 0,
                                                       "读取论坛主题失败", html);
            int max_page = (total + kPageSize - 1) / kPageSize;
            if (max_page < 1)
                max_page = 1;
            int cur = page < 1 ? 1 : (page > max_page ? max_page : page);
            if (cur != page && !rows.empty())
            {
                rows.clear();
                forum_model_.ListAdminPosts(keyword, status_filter, cur, kPageSize, &rows, &total);
            }
            return view_.AdminForumPostsExpandHtml(rows, keyword, status_filter, cur, max_page,
                                                   total, error, html);
        }

        bool AdminForumReports(int status_filter, int page,
                               const std::string &error, std::string *html)
        {
            const int kPageSize = 20;
            std::vector<ns_forum_model::ReportRow> rows;
            int total = 0;
            if (!forum_model_.ListAdminReports(status_filter, page < 1 ? 1 : page, kPageSize,
                                               &rows, &total))
                return view_.AdminForumReportsExpandHtml({}, status_filter, 1, 1, 0,
                                                         "读取举报队列失败", html);
            int max_page = (total + kPageSize - 1) / kPageSize;
            if (max_page < 1)
                max_page = 1;
            int cur = page < 1 ? 1 : (page > max_page ? max_page : page);
            if (cur != page && !rows.empty())
            {
                rows.clear();
                forum_model_.ListAdminReports(status_filter, cur, kPageSize, &rows, &total);
            }
            return view_.AdminForumReportsExpandHtml(rows, status_filter, cur, max_page, total,
                                                     error, html);
        }

        bool ModeratePost(uint64_t id, const std::string &action, const User &admin,
                          const std::string &ip, std::string *err)
        {
            std::string audit, detail;
            bool ok = false;
            if (action == "hide")
                ok = forum_model_.SetPostStatus(id, 1, err), audit = "forum_post_hide", detail = "隐藏主题";
            else if (action == "restore")
                ok = forum_model_.SetPostStatus(id, 0, err), audit = "forum_post_restore", detail = "恢复主题";
            else if (action == "pin")
                ok = forum_model_.SetPostFlag(id, true, err), audit = "forum_post_pin", detail = "置顶";
            else if (action == "unpin")
                ok = forum_model_.SetPostFlag(id, false, err), audit = "forum_post_unpin", detail = "取消置顶";
            else if (action == "feature")
                ok = forum_model_.SetPostFeatured(id, true, err), audit = "forum_post_feature", detail = "设为精华";
            else if (action == "unfeature")
                ok = forum_model_.SetPostFeatured(id, false, err), audit = "forum_post_unfeature", detail = "取消精华";
            else
                return Fail(err, "未知操作");
            if (!ok)
                return false;
            Audit(admin, audit, "post:" + std::to_string(id), detail, ip);
            return true;
        }

        bool ModerateReply(uint64_t id, bool hide, const User &admin,
                           const std::string &ip, std::string *err)
        {
            if (!forum_model_.SetReplyStatus(id, hide, err))
                return false;
            Audit(admin, hide ? "forum_reply_hide" : "forum_reply_restore",
                  "reply:" + std::to_string(id), hide ? "隐藏回复" : "恢复回复", ip);
            return true;
        }

        bool HandleReport(uint64_t id, const std::string &action, const std::string &note,
                          const User &admin, const std::string &ip, std::string *err)
        {
            const int status = action == "resolve" ? 1 : 2;
            const std::string audit = action == "resolve" ? "forum_report_resolve"
                                                          : "forum_report_dismiss";
            if (!forum_model_.ResolveReport(id, admin.id, status, note, err))
                return false;
            Audit(admin, audit, "report:" + std::to_string(id),
                  note.empty() ? (action == "resolve" ? "已处理" : "已驳回") : note, ip);
            return true;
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

        // ---- M2-1：指标采样/告警的配置与解析 ----
        static int EnvInt(const char *key, int def, int lo, int hi)
        {
            const char *v = std::getenv(key);
            if (v == nullptr || *v == '\0')
                return def;
            char *end = nullptr;
            long n = std::strtol(v, &end, 10);
            if (end == nullptr || *end != '\0' || n < lo || n > hi)
            {
                LOG(WARNING) << "环境变量 " << key << "=" << v << " 无效，使用默认值 " << def << "\n";
                return def;
            }
            return static_cast<int>(n);
        }

        static std::vector<std::string> SplitEmails(const std::string &raw)
        {
            std::vector<std::string> out;
            size_t begin = 0;
            while (begin < raw.size())
            {
                size_t end = raw.find_first_of(",;", begin);
                std::string item = Trim(raw.substr(begin, end == std::string::npos ? std::string::npos : end - begin));
                if (!item.empty())
                {
                    if (item.find('@') == std::string::npos || item.size() > 254)
                        LOG(WARNING) << "忽略无效的告警邮箱：" << item << "\n";
                    else
                        out.push_back(item);
                }
                if (end == std::string::npos)
                    break;
                begin = end + 1;
            }
            return out;
        }

        void LoadMetricConfig()
        {
            metric_interval_sec_ = EnvInt("OJ_METRIC_SAMPLE_INTERVAL_SEC", 60, 0, 86400);
            if (metric_interval_sec_ > 0 && metric_interval_sec_ < 10)
                metric_interval_sec_ = 10; // 与 main 的采样线程保持一致，避免页面显示 5 秒实际 10 秒
            metric_retention_days_ = EnvInt("OJ_METRIC_RETENTION_DAYS", 30, 0, 3650);
            alert_config_.pending_threshold = EnvInt("OJ_METRIC_PENDING_ALERT", 20, 0, 1000000);
            alert_config_.offline_threshold = EnvInt("OJ_METRIC_OFFLINE_ALERT", 1, 0, 1000);
            alert_config_.fail_rate_pct = EnvInt("OJ_METRIC_FAIL_RATE_PCT", 20, 0, 100);
            alert_config_.fail_min_done = EnvInt("OJ_METRIC_FAIL_MIN_DONE", 5, 1, 1000000);
            alert_config_.remind_sec = EnvInt("OJ_METRIC_ALERT_REMIND_SEC", 21600, 0, 86400 * 365);
            if (alert_config_.remind_sec > 0 && alert_config_.remind_sec < 60)
                alert_config_.remind_sec = 60;
            const char *emails = std::getenv("OJ_METRIC_ALERT_EMAILS");
            alert_emails_ = emails ? SplitEmails(emails) : std::vector<std::string>();
        }

        bool ParseMetricsJson(const std::string &raw, MetricsData *d)
        {
            Json::Value root;
            Json::Reader reader;
            if (raw.empty() || !reader.parse(raw, root))
                return false;

            d->pending = root["queue"]["pending"].asInt();
            d->judging = root["queue"]["judging"].asInt();
            d->done = root["queue"]["done"].asInt();
            d->total = root["queue"]["total"].asInt();
            const Json::Value &recent = root["recent"];
            d->recent_count = recent["count"].asInt();
            d->avg_ms = recent["avg_time_ms"].asInt();
            d->avg_mem_kb = recent["avg_memory_kb"].asInt();
            d->max_ms = recent["max_time_ms"].asInt();
            d->recent_failed = recent.isMember("failed") ? recent["failed"].asInt() : 0;
            d->recent_fail_pct = recent.isMember("fail_pct") ? recent["fail_pct"].asInt() : 0;
            auto recent_int = [&recent](const char *key) {
                return recent.isMember(key) ? recent[key].asInt() : 0;
            };
            d->avg_wait_ms = recent_int("avg_wait_ms");
            d->max_wait_ms = recent_int("max_wait_ms");
            d->avg_compile_ms = recent_int("avg_compile_ms");
            d->max_compile_ms = recent_int("max_compile_ms");
            d->avg_run_wall_ms = recent_int("avg_run_wall_ms");
            d->max_run_wall_ms = recent_int("max_run_wall_ms");
            d->recent_requeues = recent_int("requeues");
            d->recent_backend_failures = recent_int("backend_failures");
            d->online_machines = root.isMember("machines_online") ? root["machines_online"].asInt() : 0;
            d->total_machines = root.isMember("machines_total") ? root["machines_total"].asInt() : 0;
            d->server_time = root["server_time"].asString();

            auto parse_dist = [](const Json::Value &arr, std::vector<MetricsDistItem> *out) {
                out->clear();
                if (!arr.isArray())
                    return;
                for (Json::ArrayIndex i = 0; i < arr.size(); i++)
                {
                    MetricsDistItem item;
                    item.key = arr[i].isMember("key") ? arr[i]["key"].asString() : "";
                    item.label = arr[i].isMember("label") ? arr[i]["label"].asString() : item.key;
                    item.count = arr[i].isMember("count") ? arr[i]["count"].asInt() : 0;
                    item.pct = arr[i].isMember("pct") ? arr[i]["pct"].asInt() : 0;
                    out->push_back(item);
                }
            };
            if (root["distributions"].isObject())
            {
                parse_dist(root["distributions"]["language"], &d->dist_language);
                parse_dist(root["distributions"]["mode"], &d->dist_mode);
                parse_dist(root["distributions"]["verdict"], &d->dist_verdict);
                parse_dist(root["distributions"]["termination"], &d->dist_termination);
            }

            d->failures_total = root["failures"].isMember("total") ? root["failures"]["total"].asInt() : 0;
            d->failures.clear();
            if (root["failures"].isMember("events") && root["failures"]["events"].isArray())
            {
                const Json::Value &arr = root["failures"]["events"];
                for (Json::ArrayIndex i = 0; i < arr.size(); i++)
                {
                    MetricsFailure f;
                    f.time = arr[i].isMember("time") ? arr[i]["time"].asString() : "";
                    f.submission_id = arr[i].isMember("submission_id")
                                          ? arr[i]["submission_id"].asUInt64()
                                          : 0;
                    f.attempt = arr[i].isMember("attempt") ? arr[i]["attempt"].asInt() : 0;
                    f.machine = arr[i].isMember("machine") ? arr[i]["machine"].asString() : "";
                    f.code = arr[i].isMember("code") ? arr[i]["code"].asString() : "";
                    f.detail = arr[i].isMember("detail") ? arr[i]["detail"].asString() : "";
                    d->failures.push_back(f);
                }
            }

            const Json::Value &ms = root["machines"];
            d->machines.clear();
            bool any_stats = false;
            long long min_disk = 0;
            long long sum_temp = 0;
            for (Json::ArrayIndex i = 0; i < ms.size(); i++)
            {
                MetricsMachine m;
                m.addr = ms[i]["addr"].asString();
                m.online = ms[i]["online"].asBool();
                m.load = ms[i]["load"].asUInt64();
                m.fail_streak = ms[i]["fail_streak"].asInt();
                m.has_stats = ms[i].isMember("has_stats") ? ms[i]["has_stats"].asBool() : false;
                m.disk_free_mb = ms[i].isMember("disk_free_mb") ? (long long)ms[i]["disk_free_mb"].asUInt64() : 0;
                m.temp_bytes = ms[i].isMember("temp_bytes") ? (long long)ms[i]["temp_bytes"].asUInt64() : 0;
                m.running = ms[i].isMember("running") ? ms[i]["running"].asInt() : 0;
                m.max_concurrent = ms[i].isMember("max_concurrent") ? ms[i]["max_concurrent"].asInt() : 0;
                if (m.online && m.has_stats)
                {
                    if (!any_stats || m.disk_free_mb < min_disk)
                        min_disk = m.disk_free_mb;
                    any_stats = true;
                    sum_temp += m.temp_bytes;
                }
                d->machines.push_back(m);
            }
            d->min_disk_free_mb = any_stats ? min_disk : 0;
            d->sum_temp_bytes = sum_temp;
            if (!root.isMember("machines_online"))
            {
                int online = 0;
                for (size_t i = 0; i < d->machines.size(); i++)
                    if (d->machines[i].online)
                        online++;
                d->online_machines = online;
                d->total_machines = static_cast<int>(d->machines.size());
            }
            return true;
        }

        static std::string AlertLabel(const std::string &kind)
        {
            if (kind == "queue_backlog")
                return "待判题堆积";
            if (kind == "judge_machine_offline")
                return "判题机离线";
            if (kind == "judge_failure_rate")
                return "判题失败率";
            return kind;
        }

        void EmitMetricAlert(const ns_metric_alert::AlertEvent &e, const MetricsData &d)
        {
            const std::string phase = PhaseLabel(e.phase);
            const std::string detail = "【" + phase + "】" + e.detail;
            ns_admin_log_model::AdminLogEntry log;
            log.admin_id = 0;
            log.admin_name = "system";
            log.action = "metric_alert";
            log.target = e.kind;
            log.detail = detail;
            log.ip = "system";
            if (!log_model_.Insert(log))
                LOG(ERROR) << "指标告警写入审计失败：" << detail << "\n";

            LOG(WARNING) << "[" << AlertLabel(e.kind) << "][" << phase << "] " << e.detail << "\n";
            if (alert_emails_.empty())
            {
                LOG(INFO) << "未配置 OJ_METRIC_ALERT_EMAILS，本次告警只写审计/日志\n";
                return;
            }
            const std::string subject = "【OnlineJudge】[" + phase + "]" + AlertLabel(e.kind);
            const std::string body = detail + "\n\n采集时间：" + d.server_time +
                                     "\n待判题：" + std::to_string(d.pending) +
                                     "，判题机：" + std::to_string(d.online_machines) + "/" +
                                     std::to_string(d.total_machines) +
                                     "，近 1 小时 SE：" + std::to_string(d.recent_failed) + "/" +
                                     std::to_string(d.recent_count) + "\n";
            for (size_t i = 0; i < alert_emails_.size(); i++)
            {
                std::string err;
                if (!user_ctrl_->SendAlertMail(alert_emails_[i], subject, body, &err))
                    LOG(WARNING) << "告警邮件入队失败 to=" << alert_emails_[i] << " err=" << err << "\n";
            }
        }

        UserControl *user_ctrl_;
        View view_;
        std::function<bool()> reload_;
        std::function<std::string()> metrics_json_;
        std::function<int(const std::string &, const std::string &, std::string *, std::string *)> rejudge_;
        ns_admin_model::AdminModel admin_model_;
        ns_admin_log_model::AdminLogModel log_model_;
        ns_forum_model::ForumModel forum_model_;
        ns_metric_model::MetricModel metric_model_;
        int metric_interval_sec_ = 60;
        int metric_retention_days_ = 30;
        ns_metric_alert::AlertConfig alert_config_;
        ns_metric_alert::AlertState alert_state_;
        std::mutex alert_mtx_;
        std::vector<std::string> alert_emails_;
    };
}
