# OnlineJudge 慢速拓展路线图

> 制定时间：2026-11-13
> 基线版本：master `b652387`（`comm/CryptoUtil.hpp`、`comm/JwtUtil.hpp`、`oj_server/user_model.hpp`、`.vscode/settings.json` 有未提交改动）
> 核心约束：**一次只加一个小模块**，单步改动面 ≤ 2~4 个文件、≤ 150 行，不新增独立服务、不改动 `comm / compile_server / oj_server` 三模块分层、不重写已有代码。
>
> **版本控制**：从 S7 起，每完成一个模块就提交一次并推送到 `git@gitee.com:lsir0206/my-oj.git`（`master`）。
> 已提交：`68bf5c5` = S1–S6，`d6453a5` = S7，`d4ef8f0` = 提交约定，`9e28a5d` = S8，`1775f4c` = S9，`d2382d0` = S10-1，`de77a13` = S10-2，`f13437e` = S10-3，`30c84fd` = S10d，`5ae47aa` = S10c，`056a13a` = 改为 ojr run 启动，`38f5ede` = 部署路径权限。仓库根是 `/home/lsir/MyOnlineJudge`（`OnlineJudge` 是其子目录）。

> **进度**：S0–S10、异步判题（默认开启）、管理端 P1–P7、判题机自动恢复、前端设计系统（第 34/35 节）均已完成；
> 第 36 轮修好作答页「提交/恢复」按钮（ACE 的 SRI 校验失败导致脚本整段不执行）、提交记录改为服务端分页与筛选；
> 第 37 轮把编辑器改为宽高固定、ACE 升级到 1.43.2（本地托管）、修正时间戳慢 8 小时的时区问题。
> 第 46 轮回收了四条文档里记的遗留：提交详情页显示 `reason`、输出截断有提示、`MEDIUMTEXT` 里的 `\0` 不再截断、
> 探活新增受 token 保护的 `/ping`（token 配错只告警不摘除）。
> 第 47–48 轮完成账号闭环：E0 身份模型（`user_identity` + `token_version`）、E1 邮箱验证（6 位验证码注册、
> 未验证禁提交、补验证链接）、E2 找回密码与改密（验证码重置 / 旧密码改密 / 旧会话立即失效）。
> 第 47 轮进入账号闭环：**E0 身份模型**（`user_identity` + `token_version`，登录支持用户名或邮箱，改密/重置后旧会话立即失效）
> 与 **E1 邮箱验证**（注册收邮箱、`Conf` 可配 log/curl 发信、验证链接一次性、未验证禁止提交）已完成。
> 当前回归：`test/judge_regression.sh` **77** 项、`test/admin_regression.sh` **140** 项、
> `test/async_regression.sh` **22** 项、`test/offline_regression.sh` **12** 项、`test/email_regression.sh` **22** 项、
> `test/queue_model_test` **8** 项；
> 改动细节与踩坑见 [`DEVLOG.md`](DEVLOG.md)，前端风格见 [`FRONTEND_STYLE.md`](FRONTEND_STYLE.md)。
> 第 39 轮完成 **N1 判题机横向扩容演练**：两台分担 6 并发、单台挂掉自动摘除重试、恢复后 5 秒回到调度池，
> 容量从 4 个名额翻到 8；新增 `deploy/compile_server@.service` 与 `test/scale_check.sh`。
> 第 40 轮完成 **N2 题目一致性事务化**：新增题目走「暂存区写完整 → 整体搬入题库 → 落库」，
> 编辑题目走「快照 → 逐个原子替换 → 落库，失败按清单回滚」，孤儿目录可一键归档到 `_deleted/orphan-*/`。
> 第 41 轮完成 **N3 判题机 Landlock 沙箱**（读 `/proc`、写 `/tmp`、读题库与 `oj_server` 源码一律 EACCES）；
> 第 42 轮完成 **N4 观测性**（`/admin/metrics` + 全量周期探活 + 负载并列轮转）；
> 第 43 轮完成 **N5 题库服务端筛选/分页 + 标签体系**（`?q=&star=&tag=&p=`，标签写入归一化）；
> 第 44 轮做了一轮文档回归（把 ROADMAP/README/FRONTEND_STYLE/PLAN 与实际状态对齐），并修掉 N5 带出的两处 UI 回归。
> 第 45 轮把题库从 13 题扩到 **140 题**（127 道 ACM 题、`tools/gen_bank/` 批量生成、端到端 127/127 AC），
> 并完成 **N6 离线判题回归**（`test/fake_compile_server.py` + `test/offline_regression.sh`，不需要真机）。
> 当前断言数：`test/judge_regression.sh` **75** 项 · `test/admin_regression.sh` **138** 项 ·
> `test/async_regression.sh` **22** 项 · `test/queue_model_test` **8** 项 · `test/scale_check.sh` **12** 项 ·
> `test/offline_regression.sh` **12** 项 · `tools/gen_bank/bank_verify.py` **127** 题。
> 阶段总结（已完成能力 / 遗留问题 / 后续 N1–N7 方向）见本文第八节。

---

## 一、现状体检

### 1.1 已经跑通的能力

| 模块 | 能力 | 状态 |
| --- | --- | --- |
| `comm` | `Log` / `Util`（路径、文件、字符串、时间）/ `CryptoUtil`（PBKDF2-HMAC-SHA256 + 常量时间比较）/ `JwtUtil`（HS256 最小实现） | 完整，质量不错 |
| `compile_server` | 接收 JSON → 写源码 → `g++` 编译 → `fork` + `RLIMIT_CPU/RLIMIT_AS` 运行 → 回传 `stdout/stderr/status` | 可用 |
| `oj_server` 题库 | `questions.list` + `questions/N/{desc,header,tail}`，`ctemplate` 渲染列表页/详情页 | 可用 |
| `oj_server` 用户 | 注册、登录（JWT 写 HttpOnly Cookie）、注销（jti 内存黑名单）、登录失败限流、"用户不存在"也走一次哈希防时序枚举 | 完成度较高 |
| `oj_server` 调度 | 最小负载选择 + 故障摘除 + `SIGQUIT` 全量恢复 | 可用 |
| 前端 | 首页 / 题库页 / 题目页（ACE 编辑器）/ 登录 / 注册 / 共用 `navbar.js` | 可用，风格统一 |

### 1.2 基线问题清单（2026-11-13 快照，仅作对照）

> 下面这份清单是**开工当天的诊断快照**，不是当前状态。除个别标注外，P0/P1 各项已在前面的轮次里逐条解决
> （S1/S2 修死循环与结果语义、S6 修 stdin、S7 引入答案比对、S10 加固编译服务、S11 异步判题、N1–N5 见第八节）。
> 保留原文是为了能看到"当时的判断依据"，新增问题请记到第八节的遗留里，不要再往这里追加。

**P0 — 正确性，会影响后续所有功能**

1. **`input` 字段完全没生效**。`compile_server/compile_run.hpp:96` 读出了 `input` 但从未写入文件；`compile_server/run.hpp:46` 打开了 `.stdin` 却没有 `dup2(_stdin_fd, 0)`。→ 目前所有需要读输入的程序都拿不到数据。
2. **没有标准输出比对**。程序只要正常退出就返回"编译运行成功"，没有 WA 概念；对错完全依赖 `tail.cpp` 里手写的 `Test1()/Test2()` 打印。
3. **`/judge` 可能死循环**。`oj_server/oj_control.hpp:249-280` 是 `while(true)`，后端返回非 200 时只 `DecLoad()` 就重试同一台机器，没有重试上限也不摘除；`httplib::Client` 也没设超时，后端挂住会永久阻塞工作线程。
4. **题目不存在时会拿空 `Question` 判题**。`oj_server/oj_control.hpp:231` 忽略 `GetOneQuestion` 返回值，`q.tail` 为空仍继续。
5. **前端结果渲染判断用错变量**。`oj_server/templatehtml/one_question.html:608` 写的是 `if (status == 0)`，`status` 解析成 `window.status`（`""`），`"" == 0` 为 `true`，所以永远渲染两个输出块；应改为 `_status`。

**P1 — 安全与稳定性**

6. `compile_server` 无鉴权、无请求体上限、无代码长度上限、无并发上限、无输出大小上限（`RLIMIT_FSIZE` 未设）→ 可被刷爆或写满磁盘。
7. 判题子进程未降权、未隔离（未 `setuid`、未 `chdir`、未 namespace），可读机器任意文件、可 fork 炸弹、可联网。
8. 判题是同步阻塞的，HTTP 线程被占满期间整个服务不可用，并发上限 ≈ 判题机数量。
9. `oj_server/oj_model.hpp:76` 每次 `GeyAllQuestions` 都拷贝整份题库，题目多了会有不必要的开销（目前 12 题，无感）。

**P2 — 体验与功能缺口**

10. 没有提交记录：用户提交完什么都留不下，刷新即失忆。
11. 题目没有标签、搜索、分页；难度只有 `简单/中等/困难` 文本。
12. 题库 12 题，测试用例全部硬编码在 `tail.cpp`，加题等于改代码。
13. 没有个人主页、通过数、通过率、错题本。

### 1.3 一个需要你确认的异常

`oj` 数据库里除了本项目用的 `user` 表，还存在**另一套完整 schema**，当前仓库代码完全没用到：

```
problems(30 行)  submissions(32 行)  sheets(4)  sheet_problems(27)
bookmarks(1)     wrong_book(1)        users(4)   tokens(9)
```

其中 `problems` 自带 `judge_cases`、`samples`、`submit_count/ac_count`；`submissions` 是 `Pending/Compiling/Running/Finished` + `AC/WA/TLE/MLE/OLE/RE/CE/SE` 的完整设计。而本项目 `dp/init.sql` 里只有 `user` 一张表。

→ 这说明 `oj` 这个库被另一套实现（可能是你之前的另一个版本）共用过，而且那套的用户表叫 `users`（4 人），本项目的叫 `user`（1 人），**用户 id 不在同一个命名空间**。后续做提交记录时如果直接复用 `submissions`，会踩 id 冲突和语义不一致的坑。这是路线图里第一个要你拍板的点（见第六节 D1）。

---

## 二、拓展原则

1. **先补正确性，再加功能。** 判题链路本身有洞时，上面叠的每个功能都是假的。
2. **每步都能独立编译、独立验收、独立回滚。** 不允许"改到一半才能跑"的中间态。
3. **不引入新基础设施。** 不加 Redis、不加消息队列、不拆服务、不引入前端框架。用现成的 MySQL、现成的 httplib、现成的 ctemplate。
4. **新功能优先"只加不改"**：加字段、加路由、加表、加模板；老接口保持向后兼容，前端不被牵连。
5. **一个里程碑内允许 2~4 步连续做，但每步单独提交一次**，方便出问题时二分定位。

---

## 三、路线图总览

三个里程碑：**可追溯 → 可判对 → 可运营**。

| 里程碑 | 步骤 | 内容 | 主要改动面 | 预估 |
| --- | --- | --- | --- | --- |
| **M1 可追溯** | S1 | 清障：重试上限 + 客户端超时 + 题目判空 + 前端判断 | `oj_control.hpp`、`one_question.html` | 0.5h |
| | S2 | 判题结果规范化，新增 `verdict` 字段 | `oj_control.hpp` | 0.5h |
| | S3 | 提交记录落库（只写） | 新 `submission_model.hpp`、新 `dp/001_*.sql`、`oj_server.cc`、`oj_control.hpp` | 2h |
| | S4 | 提交记录列表页 + 导航入口 | 新 `submissions.html`、`oj_view.hpp`、`oj_control.hpp`、`oj_server.cc`、4 个 html | 2h |
| | S5 | 单次提交详情页 | 新 `submission_detail.html`、同上三处 | 1.5h |
| **M2 可判对** | S6 | 修通 stdin 通路（判题链路补全） | `compile_run.hpp`、`run.hpp` | 0.5h |
| | S7 | 题目支持 ACM 模式 + 逐组比对（单题试点） | `oj_model.hpp`、`oj_control.hpp`、新题目录 | 3h |
| | S8 | `compile_server` 一次编译、多次运行 | `compile_run.hpp`、`oj_control.hpp` | 2h |
| | S9 | 时间/内存度量并落库 | `run.hpp`、`compile_run.hpp`、`oj_control.hpp`、表加列 | 2h |
| **M3 可运营** | S10 | 编译服务加固（4 个可拆的小子步） | `compile_run.hpp`、`run.hpp`、`compile_server.cc` | 3~4h |
| | S11 | 异步判题队列（唯一涉及架构的一步） | `oj_control.hpp`、`oj_server.cc`、前端 | 4h+ |
| | S12 | 可选功能池（不排期，按兴趣挑） | — | — |

> 每一步都是"能停下来"的：做完 S1~S5 你有一个能查历史的 OJ；做完 S1~S9 你有一个判题结果可信的 OJ。

---

## 四、分步详述

### S1 — 清障（先让现有链路不骗人）

**目标**：后端挂掉时用户 5 秒内看到错误，而不是页面卡住或显示空白结果。

**改动**
- `oj_server/oj_control.hpp:249`
  - 加 `const int kMaxRetry = 3;`，循环改为带计数，超过就跳出。
  - 非 200 或连接失败累计到上限后，返回 `{"status":-2,"reason":"所有判题机不可用，请稍后重试","stdout":"","stderr":""}`。
  - 所有判题机离线时同样返回上述 JSON，而不是空字符串。
  - `httplib::Client` 加 `cli.set_connection_timeout(2, 0); cli.set_read_timeout(15, 0);`（`comm/httplib.h:874` 已确认有该 API）。
  - `oj_server/oj_control.hpp:231` 检查 `GetOneQuestion` 返回值，失败返回 `{"status":-1,"reason":"题目不存在"}`。
- `oj_server/templatehtml/one_question.html:608`：`status == 0` → `_status === 0`；`else` 分支不渲染空的输出块。

**验收**
1. `kill` 掉 `compile_server` 后提交代码，前端 5 秒内出现"所有判题机不可用"。
2. 提交有语法错误的代码，只显示编译错误文本，不出现两个空白块。
3. 访问 `/question/999` 返回明确的错误，而不是崩溃。

**风险**：低。只改控制流与前端一个条件。

---

### S2 — 判题结果规范化（引入 `verdict`）

**目标**：把 `compile_server` 的"退出码语义"翻译成后续数据库和 UI 都能直接用的稳定枚举。

**改动**：`oj_server/oj_control.hpp`
- 新增 `static std::string ToVerdict(int status)`：
  - `0` → `AC`
  - `-1` → `SE`（代码为空）
  - `-2` → `SE`（内部错误）
  - `-3` → `CE`（编译错误）
  - `SIGXCPU` → `TLE`
  - `SIGABRT` → `MLE`（`std::bad_alloc` → `abort`）
  - `SIGFPE` → `RE`
  - 其他信号 → `RE`
- `Judge` 输出的 JSON **追加** `"verdict"` 字段，`status/reason/stdout/stderr` 全部保留。

**注意**：这一步的 `AC` 只是"程序正常退出"，不是"答案正确"。真正的 AC 要等 S7 的输出比对。文档和代码注释里都要写清楚，避免以后误读历史数据。

**验收**：`curl` 一次 `/judge/1`，返回体里同时有 `status` 和 `verdict`；前端行为不变。

**风险**：低。纯新增字段。

---

### S3 — 提交记录落库（只写不读）

**目标**：每一次提交都留痕，包括失败和内部错误。

**改动**
- 新增 `dp/001_submission.sql`：

```sql
CREATE TABLE IF NOT EXISTS submission (
    id              BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    user_id         BIGINT UNSIGNED NOT NULL,
    question_number VARCHAR(16)     NOT NULL,
    code            MEDIUMTEXT      NOT NULL,
    verdict         VARCHAR(8)      NOT NULL DEFAULT 'SE',
    status_code     INT             NOT NULL DEFAULT 0,
    reason          VARCHAR(512)    NOT NULL DEFAULT '',
    stdout          MEDIUMTEXT,
    stderr          MEDIUMTEXT,
    created_at      DATETIME        NOT NULL DEFAULT CURRENT_TIMESTAMP,
    KEY idx_user (user_id, id),
    KEY idx_question (question_number, id),
    KEY idx_created (created_at)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

- 新增 `oj_server/submission_model.hpp`：风格对齐 `user_model.hpp`（自带 `MYSQL` 连接 + `std::mutex`），本步只实现 `int Insert(const Submission &)`。
- `oj_server/oj_server.cc:91` 的 `/judge` 路由：把已解析出的 `user["sub"]`、`user["username"]` 一并传给 `ctrl.Judge(...)`。
- `oj_server/oj_control.hpp`：`Judge` 签名增加 `uint64_t user_id`，在拿到结果后调用 `submission_model_.Insert(...)`；落库失败只打 `LOG(ERROR)`，**绝不影响返回给前端的判题结果**。

**验收**
1. 正常提交后 `select id,user_id,question_number,verdict,created_at from submission;` 有新行。
2. 把 `compile_server` 杀掉再提交，仍然写入一条 `verdict='SE'` 的记录。
3. 数据库连接断开时，判题结果照常返回前端（只多一条错误日志）。

**风险**：中低。新增一个 Model 和一张表；`Judge` 签名变化需要同步改唯一调用点。

---

### S4 — 提交记录列表页

**目标**：`/submissions` 能看到最近 50 条提交。

**改动**
- `oj_server/submission_model.hpp`：新增 `bool ListRecent(int limit, std::vector<SubmissionRow> *out)`，`LEFT JOIN user` 取用户名（用本项目自己的 `user` 表）。
- `oj_server/oj_control.hpp`：新增 `bool AllSubmissions(std::string *html)`。
- `oj_server/oj_view.hpp`：新增 `void SubmissionsExpandHtml(const std::vector<SubmissionRow> &, std::string *html)`。
- 新增 `oj_server/templatehtml/submissions.html`：直接复用 `all_questions.html` 的 CSS 变量和表格样式，保证观感一致；`verdict` 用颜色区分（AC 绿 / CE 黄 / TLE、MLE 橙 / RE、SE 红 / WA 蓝）。
- `oj_server/oj_server.cc`：新增 `svr.Get("/submissions", ...)`。
- 导航栏加"提交记录"入口：`all_questions.html:416`、`one_question.html:516`、`index.html:362`。

**验收**：浏览器打开 `/submissions`，看到刚才几条提交，用户名、题号、结果、时间都正确；未登录也能看（公开榜单语义）。

**风险**：低。纯读路径。

---

### S5 — 单次提交详情页

**目标**：从列表点进去看到完整代码和完整判题输出。

**改动**
- `submission_model.hpp`：`bool SelectById(uint64_t id, Submission *out)`。
- `oj_control.hpp` / `oj_view.hpp`：各加一个方法。
- 新增 `templatehtml/submission_detail.html`：左侧只读 ACE 编辑器展示代码（复用题目页的初始化方式，`editor.setReadOnly(true)`），右侧展示 verdict、reason、stdout/stderr。
- `oj_server.cc`：`svr.Get(R"(/submission/(\d+))"...)`。

**验收**：从 `/submissions` 点任意一条，能看到当时的代码原文和判题输出。

**风险**：低。

---

### S6 — 修通 stdin 通路（判题链路补全）

**目标**：`/judge` 请求里的 `input` 字段真正喂给被测程序。

**改动**（总计约 15 行）
- `compile_server/compile_run.hpp:96` 之后：`FileUtil::WriteFile(PathUtil::StdIn(file_name), input);`
- `compile_server/run.hpp:62` 子进程分支：在 `dup2(_stderr_fd, 2)` 前加 `dup2(_stdin_fd, 0);`

**验收**：`curl -X POST /judge/13 -d '{"code":"int main(){int a,b;std::cin>>a>>b;std::cout<<a+b;}","input":"1 2"}'` 返回的 `stdout` 为 `3`。

**风险**：极低，但**注意顺序**：`_stdin_fd` 当前是 `O_CREAT|O_RDONLY` 打开、父进程随后 `close`，`dup2` 必须在 `close` 之前完成，且父进程的 `close` 发生在 `else` 分支，子进程走 `pid == 0` 分支，时序上是安全的。

---

### S7 — 题目支持 ACM 模式 + 逐组比对（单题试点）

**目标**：第一次出现真正的 `WA`，第一次做到"改测试数据不用改代码"。

这是 M2 里唯一需要设计的一步，但依然不碰架构：只是给 `Question` 加两个字段、给 `questions.list` 加一列。

**改动**
- `oj_server/questions/questions.list`：增加可选第 6 列 `mode`（`func` / `acm`，缺省 `func`）。解析处 `oj_model.hpp:47` 的 `tokens.size() != 5` 改为 `tokens.size() < 5`，兼容老题库。
- `oj_server/oj_model.hpp`：`Question` 增加 `std::string mode;` 与 `std::vector<std::pair<std::string,std::string>> cases;`；`mode == "acm"` 时扫描 `questions/N/*.in`，配对同名 `.out`。
- `oj_server/oj_control.hpp`：`Judge` 按 `mode` 分流
  - `func`：完全走现在的逻辑（拼 `q.tail`，不比对）。
  - `acm`：不拼 `tail`；对每组用例调用一次 `/compile_and_run`（S8 再优化成一次编译）；比对规则——**逐行去掉行尾空白后比较，忽略文件末尾多余空行**；第一组不匹配即返回 `WA` 并带上该组的 `input/expected/actual`。
- 新增试点题 `questions/13/`：`desc.txt`、`header.cpp`（空模板）、`1.in`、`1.out`、`2.in`、`2.out`，内容用 A+B。

**验收**
1. 提交正确的 A+B → `verdict = AC`。
2. 把 `1.out` 改错一个字符 → `verdict = WA`，详情页能看到期望值和实际值。
3. 老题（1~12）行为完全不变。

**风险**：中。`func`/`acm` 两条分支必须严格隔离，老题不能受影响。建议先只加 13 号一题，跑通后再考虑迁移老题。

---

### S8 — `compile_server` 一次编译、多次运行

**目标**：5 组用例的总耗时从"5 次编译 + 5 次运行"降到"1 次编译 + 5 次运行"。

**改动**
- `compile_server/compile_run.hpp`：入参支持 `inputs: ["...", "..."]`；编译一次后循环 `Runner::Run`，输出 `cases: [{status, stdout}]`。单 `input` 的旧请求保持兼容。
- `oj_server/oj_control.hpp`：ACM 模式改成一次请求拿回全部用例输出，比对逻辑留在 oj_server 不变。

**验收**：13 号题 5 组用例耗时明显下降；`func` 模式行为不变。

**风险**：中低。`Runner::Run` 需要为每组生成不同的 `.stdin` 文件名（或在每次运行前覆写同一个 `.stdin`，但要注意 `O_TRUNC`）。

---

### S9 — 时间与内存度量

**目标**：提交记录里出现真实的 `exec_time_ms` 和 `mem_kb`。

**改动**
- `compile_server/run.hpp`：`waitpid(pid, &status, 0)` 改为 `wait4(pid, &status, 0, &ru)`，读 `ru_utime + ru_stime` 换算毫秒、`ru_maxrss`（Linux 单位 KB）。
- `compile_server/compile_run.hpp`：输出追加 `exec_time_ms`、`mem_kb`（多组取最大值）。
- `dp/002_submission_metrics.sql`：`ALTER TABLE submission ADD COLUMN exec_time_ms INT NULL, ADD COLUMN mem_kb INT NULL;`
- `submission_model.hpp` / `oj_control.hpp` / 两个模板：展示耗时和内存。

**验收**：TLE 题显示接近 `cpu_limit` 的耗时；AC 题显示几十毫秒和几千 KB。

**风险**：低。

---

### S10 — 编译服务加固（可拆 4 个小步）

按"一行改动一个风险"的顺序做，每步单独验收：

| 子步 | 内容 | 落点 |
| --- | --- | --- |
| 10a | `svr.set_payload_max_length(64 * 1024)`；代码长度超过 32KB 直接拒绝 | `compile_server.cc`、`compile_run.hpp` |
| 10b | 子进程加 `RLIMIT_FSIZE`（如 16MB）；回传前截断 stdout，超限判 `OLE` | `run.hpp`、`compile_run.hpp` |
| 10c | 子进程 `setgid/setuid` 到低权限用户 + `chdir` 到临时目录 | `run.hpp` |
| 10d | `compile_server` 只监听 `127.0.0.1`，或与 `oj_server` 约定共享 token 校验 | `compile_server.cc`、`oj_control.hpp` |

**风险**：10c 需要建一个 `nobody` 之类的运行用户并保证它对 `temp/` 有写权限，是本里程碑唯一需要动系统的步骤；如果暂时不想碰，可以先只做 10a / 10b / 10d。

---

### S11 — 异步判题（唯一涉及架构的一步，建议最后做）

**目标**：提交后立即返回 `submission_id`，前端轮询结果，HTTP 线程不再被长时间占用。

**改动**
- `submission` 增加 `status`（`Pending/Running/Finished`）与 `result`，S3 里的 `verdict` 挪到 `result`。
- `Judge` 拆成 `Submit()`（写 Pending + 入队，立即返回 id）和 `worker` 线程（消费队列、更新结果）。
- 前端改成提交后轮询 `/submission/{id}/status`。

**为什么最后做**：它会把"同步判题"这个假设从 control 层一路推到前端，属于真正的架构调整。前面的步骤都稳定、`verdict` 语义也经过验证之后再做，返工成本最低。

---

### S12 — 可选功能池（不排期，按兴趣挑）

每项都相对独立，可以随时插入到任意两个 S 之间：

- ~~管理端题目 CRUD~~（P3–P7 已实现）
- ~~题目搜索 / 标签 / 分页~~（N5 已实现，服务端）
- 个人主页：AC 数、提交数、最近提交
- 通过率统计、题目列表上的"我的状态"
- 题单 / 收藏 / 错题本（DB 里已有 `sheets`、`bookmarks`、`wrong_book` 可参考字段设计）
- 多语言支持（当前只 C++，需要给 `Question` 加语言维度）
- 编辑器草稿自动保存（`localStorage`，纯前端，零后端改动）

---

## 五、暂时不做（避免架构漂移）

| 不做 | 原因 |
| --- | --- |
| 把题库从文件系统迁到 `problems` 表 | 会同时改 Model、View、判题入参三处，属于架构级迁移；等 ACM 模式稳定后再单独评估 |
| 引入 Redis / 消息队列 | 当前单机、低并发，MySQL + 内存态完全够用 |
| 拆微服务、独立判题 Worker 进程池 | S11 的线程队列已能解决同步阻塞，拆服务是过度设计 |
| 引入 Vue/React 重写前端 | 现有页面观感已经统一，重写收益低于成本 |
| Docker / seccomp 级沙箱 | 学习成本高、部署复杂；S10c 的降权 + 资源限制已能挡住大部分误用 |

---

## 六、需要你拍板的决策点

**D1｜数据库表命名。** `oj` 库里已有一套别人的 `submissions`（32 行，用户体系是 `users` 表）。本路线图建议**新建单数表 `submission`**，与现有 `user` 表保持同一命名空间，完全不复用那套。你确认一下那套 schema 是不是废弃的？如果它还在被别的程序使用，我需要换一个库名或加前缀。

**D2｜判题模式。** 现在是"函数式"（用户只写 `Solution`，`tail.cpp` 里硬编码测试）。S7 会引入 `acm` 模式（用户写 `main`，平台喂 stdin 比 stdout）并**只对新题生效**。要不要这么做？还是坚持所有题都用函数式、只把 `tail.cpp` 里的测试换成读文件？

**D3｜先做哪个里程碑。** 默认按 S1 → S2 → S3 走（先有"可追溯"）。如果你想优先把判题做扎实，可以把 S6 → S7 提到 S3 之前——代价是提交记录上线更晚。

**D4｜每一步的粒度。** 我按"一个 S 一次提交、一次验收"来规划。如果你觉得单步还是偏大（尤其 S7），我可以再拆成"S7a 只支持单组用例 / S7b 再扩展多组"。

---

## 七、建议的起点

先做 **S1 + S2**。理由：

- 加起来不到 1 小时，改动只在 `oj_control.hpp` 和一个前端条件判断。
- 做完之后，判题结果第一次有了稳定的、可落库的语义，S3 才不会返工。
- 顺带把"后端挂了页面卡死"这个最影响体验的坑填掉，后续调试会舒服很多。

如果你审阅后同意，我就以"S1 + S2"作为下一个目标开始动手。

---

## 八、当前阶段总结与后续方向（2026-11-18 第 37 轮后）

### 8.1 已经落地的能力

| 方向 | 状态 |
|---|---|
| 判题链路 | 编译/运行拆分、批量用例一次编译、AC/WA/CE/TLE/MLE/RE/SE 七类结论、CPU 时间与峰值内存 |
| 数据 | 独立库 `l_oj`（`user` / `problem` / `submission` / `admin_log` / `schema_migration`），提交记录服务端分页与筛选 |
| 服务化 | 异步判题默认开启（入队约 15ms）、worker 认领/回填/超时重置、判题机摘除与自动恢复、token 鉴权、`ojrun` 降权 + systemd |
| 管理端 | 鉴权地基（角色现查库）、题目 CRUD、ACM 用例管理、下线归档/恢复、用户角色与封禁、操作日志与筛选分页 |
| 前端 | 统一设计系统（`oj.css` + `FRONTEND_STYLE.md`）、13 页重做、练习推荐动态取题、编辑器本地托管并升级到 ACE 1.43.2 |
| 扩容与容灾 | N1 横向扩容演练（两台分担、摘除重试、5 秒回池）、N4 全量周期探活 + 负载并列轮转 |
| 数据一致性 | N2 题目写入走暂存区 + 快照回滚，孤儿目录一键归档 |
| 隔离 | N3 运行/编译子进程都上 Landlock 白名单（只读系统目录、只写本次 temp） |
| 可观测 | N4 `/admin/metrics` 页面与 JSON：队列积压、近 1 小时耗时/内存、判题机 `fail_streak` |
| 题库组织 | N5 服务端筛选/分页（`q/star/tag/p`）+ 标签体系（归一化、可点回题库） |
| 质量 | 同步 75 / 异步 22 / 管理端 138 / 队列模型 8 / 扩容自检 12 项断言，另有 jsdom 无头 UI 验证 |

### 8.2 遗留问题（按影响排序）

1. **离线覆盖仍偏窄**：N6 的假判题机（`test/fake_compile_server.py`）覆盖的是结论映射、落库、
   调度摘除这几段；编译与运行本身仍要靠真机回归（`judge_regression.sh`）。
2. **时区**：代码里已无硬编码（第 38 轮撤掉了 `SET time_zone`，依赖主机 Asia/Shanghai）；
   历史数据是一次性 +8 小时换算过的，将来若做"存 UTC、展示层换算"，得按 N7 整批迁移，不能只改一半。
3. **指标不落库**：`/admin/metrics` 是即时查询，没有曲线、没有 Prometheus 格式；
   `Stats()` 按 `create_time` 过滤，长队列会把排队时长算进判题耗时（精确需在 `Finish()` 记完成时间）。
4. **题库查询没有缓存**：每次请求两次查库（COUNT + 列表）+ 一次标签；13 题无感，上千题要给
   `DistinctTags` 加缓存或单开 tag 表。标签仍是自由文本，没有字典，错别字会多出标签。
5. **探活 token 只告警**：`/ping` 不匹配时打一条告警（5 分钟节流），不摘除机器——配错 token 不是机器死。
   生产 `compile_server` 需重启才有 `/ping`。
6. **搜索只匹配题名与题号**，不搜题面正文；分页固定 20，没有"每页 N 条"。
7. **判题机隔离仍是白名单级**（Landlock），没有按题目的资源配额、没有 seccomp 系统调用过滤。

### 8.3 后续方向（建议顺序）

| 阶段 | 目标 | 为什么放在这个位置 |
|---|---|---|
| N1 ✅ | 判题机横向扩容演练（起 8082，验证摘除/恢复/负载分摊） | 现成代码，最小代价验证"服务化"是否真的成立 |
| N2 ✅ | 题目一致性事务化（暂存区 + 快照回滚、孤儿目录一键清理） | 管理端已经在写生产数据，先把数据安全补上 |
| N3 ✅ | 判题机隔离加固（Landlock 白名单，按需上 seccomp） | 用户代码是最大的不可信输入，越早收口越好 |
| N4 ✅ | 观测性（`/admin/metrics`：队列长度、平均耗时、判题机状态） | 有数据才谈得上调优，也为 N1 的扩容效果提供证据 |
| N5 ✅ | 题库服务端筛选/分页 + 标签体系（`problem.tags` 已预留） | 题目数量上来后的自然需求 |
| N6 ✅ | 离线可跑的判题回归（假 compile_server 指令集） | 让测试不再依赖真实机器，方便 CI |
| N7 | 时区改造（统一存 UTC，展示层换算） | 现阶段单地区够用，属于"正确但不必急" |

**N1 已完成**（见 `DEVLOG.md` 第 39 节）：两台分担、故障摘除、恢复回池、容量 4→8。

**N2 已完成**（见 `DEVLOG.md` 第 40 节）：新增/编辑题目改为"暂存区 + 快照 + 清单回滚"，
管理端「清理孤儿目录」把孤儿目录归档到 `questions/_deleted/orphan-<时间戳>/`，暂存区残留 1 天后自动清。

**N3 已完成**（见 `DEVLOG.md` 第 41 节）：运行与编译两个子进程都上了 Landlock 文件系统白名单
（只读系统目录、只写本次 temp），`/proc`、`/tmp`、题库、`oj_server` 源码与 token 一律 `EACCES`；
内核不支持时打 `[WARN]` 并退化到 uid/目录权限隔离，`OJ_LANDLOCK=0` 可显式关闭。
**部署注意**：需 `sudo systemctl restart compile_server` 让新二进制生效，启动日志应出现
`[INFO] 文件系统沙箱: landlock(abi=1)`。
**N4 已完成**（见 `DEVLOG.md` 第 42 节）：新增 `/admin/metrics` 页面与 `/admin/metrics.json`
（队列积压、近 1 小时耗时/内存、判题机在线状态与 `fail_streak`）；后台每 5 秒探活**全部**机器
（在线连续失败 2 次才摘除），修掉 N1 的"死机仍显示 online"；`SmartChoice` 在负载并列时轮转，
不再永远压第一台。
**N5 已完成**（见 `DEVLOG.md` 第 43 节）：题库页改为服务端筛选 + 分页
（`?q=&star=&tag=&p=`，翻页保留条件）；标签落地到 `problem.tags`
（写入归一化成"逗号分隔、无空格、去重、≤8 个"，题库页可按标签筛、题目页标签可点回题库）；
`dp/008_seed_tags.sql` 给已有 13 题补了初始标签。
**N6 已完成**（见 `DEVLOG.md` 第 45 节）：新增 `test/fake_compile_server.py`（按代码注释指令返回预设的
status/stdout/reason/HTTP 码）与 `test/offline_regression.sh`（12 项：结论映射、503 摘除、落库、快速失败），
跑完自动还原 `service_machine.conf` 并切回异步模式；不需要 g++、root 或真实判题机。

**题库扩充**（同一轮）：题库从 13 题扩到 **140 题**，新增 127 道 ACM 题（#14–#140），
由 `tools/gen_bank/`（`SPEC.md` + `check_batch.py` + `build_bank.py` + `bank_verify.py`）批量生成与校验，
端到端提交参考答案 **127/127 AC**。

**N7 延期**（单机东八区、无跨时区需求，见第 47 轮评估）。
下一轮建议从 §9.3 的 P0 里挑；邮箱验证的技术评估见 [`§十`](#十邮箱验证技术评估2026-11-21)。


## 九、成熟度评估（2026-11-21 第 47 轮）

> 目的：对照成熟商用/社区 OJ（Codeforces、Luogu、LeetCode、POJ/vjudge 一类），回答"现在的 OJ 还差什么、
> 完善到什么程度、下一轮该不该继续投人"。结论先行，能力矩阵在后，缺口按 P0/P1/P2 分级，最后给节奏建议。

### 9.1 一句话结论

**判题内核与题库管理已经到"可对外小规模使用"的水准，账号体系与运维保障还停在"内网自用"的水准。**
按成熟 OJ 的六块能力打分（10 分制，主观对照）：

| 能力块 | 自评 | 依据 | 离"成熟"差什么 |
|---|---|---|---|
| 判题内核 | **8** | 编译/运行分离、1 次编译多次运行、逐组比对、7 种结论、CPU 时间与峰值内存、输出/代码/请求体上限、超时与信号处理 | 只支持 C++11；无 SPJ/交互题；特殊题型（多解题、浮点容差）只能靠人写 tail |
| 并发与容错 | **7** | 异步队列（pending/judging/done）、原子认领、stale 重置、多判题机最少负载 + 轮转、周期探活、自动恢复、手动恢复接口 | 单 MySQL 单点；worker 只有 1 个（吞吐受限于单线程认领）；无优先级/重判队列 |
| 安全隔离 | **7** | ojr run 降权、Landlock 白名单（读 /usr /bin /lib /etc，只写本次 temp）、关闭继承 fd、umask、NO_NEW_PRIVS、token 鉴权 | 无 seccomp；无 cgroup 级 CPU/内存硬隔离；无网络命名空间 |
| 题库与后台 | **8** | 140 题、服务端筛选/分页/标签、新增/编辑/下线/恢复、用例逐条管理、一致性自检与孤儿目录归档、审计日志筛选分页、用户管理 | 题面无 Markdown/公式/图片；无批量导入导出；标签无字典；搜索不覆盖题面正文 |
| 账号体系 | **4** | 注册/登录/注销、PBKDF2 哈希、JWT + 黑名单、失败锁定限流、角色与封禁即时生效 | 无邮箱验证、无找回密码、无改密码、无登录设备管理；`token_secret` 硬编码；黑名单在内存（重启失效） |
| 运维与可观测 | **4** | systemd 单元 + 部署脚本、`/admin/metrics` 与 JSON、判题机探活与 `fail_streak`、6 套回归脚本 | 指标不落库（无曲线/无历史）、无告警、无备份脚本、无 CI、日志靠文件；无 HTTPS |
| 社区与竞赛 | **1** | 只有题库、提交记录、个人提交详情 | 无比赛/榜单/题解/讨论/公告/用户主页/通过率统计 |

**总体判断**：作为"教学/自用 + 小团队内测"的 OJ，已经够用且质量不错；作为"公网对外开放"的 OJ，
**账号体系（P0-1）与 HTTPS/部署安全（P0-2）是硬门槛**，其余可以按需长。

### 9.2 功能清单核对（"成熟 OJ 默认有、我们没有"的全列一遍）

| 类别 | 成熟 OJ 常见能力 | 本项目 | 备注 |
|---|---|---|---|
| 账号 | 邮箱/手机验证、找回密码、改密码、改昵称 | **全缺** | 注册页甚至没有邮箱输入框 |
| 账号 | 角色区分（用户/管理员）、封禁 | 有 | role/status 现查库，封禁 5 秒生效 |
| 账号 | 登录设备/会话管理、2FA | 缺 | JWT 2 小时，注销靠内存黑名单 |
| 判题 | 多语言（C++/Python/Java…） | 仅 C++11 | `compile.hpp` 写死 `g++` |
| 判题 | 特判（SPJ）、交互题、多解题 | 缺 | 函数式题靠 tail 里的 assert，ACM 靠逐字比对 |
| 判题 | 重判（单条/批量）、榜单刷新 | 缺 | 只能手写 SQL 改 `state` |
| 判题 | 提交频率限制、防刷 | **缺** | `/judge` 无每用户频控 |
| 题库 | Markdown/公式/图片题面 | 缺（纯文本） | 设计决策 D2，短期够用 |
| 题库 | 批量导入导出、题单/合集 | 缺 | 现有 `tools/gen_bank` 是开发侧脚本，不是后台功能 |
| 题库 | 标签字典、难度曲线 | 部分（自由标签） | 无字典，错别字会分裂标签 |
| 题库 | 全文搜索（题面正文） | 缺 | 只搜题号/题名 |
| 社区 | 题解、讨论、评论、点赞 | 缺 | — |
| 社区 | 用户主页、通过率、提交热力图 | 缺 | 只有"我的提交"列表 |
| 竞赛 | 比赛、报名、榜单、封榜 | 缺 | 工作量最大的一块 |
| 运维 | HTTPS、Secure Cookie、CSRF token | 缺 | 现为 HTTP + SameSite=Lax |
| 运维 | 数据备份/恢复脚本 | 缺 | 只有 `dp/*.sql` 迁移 |
| 运维 | 指标历史/告警/日志轮转 | 缺 | 指标是实时快照，日志在 `/tmp` |
| 运维 | CI、静态检查、单元测试框架 | 部分 | 6 套 shell 回归 + 1 个 C++ 单测，无 CI |

### 9.3 缺口分级（建议按此顺序推进）

**P0 — 对外可用前必须做（不做会留下真实事故面）**

1. **账号闭环**：邮箱验证 + 找回密码 + 改密码。现在用户忘记密码只能找管理员手改库；
   任意人可注册任意用户名的账号（含冒用他人在别处的 ID）。→ 详见 §十。
2. **HTTPS 与 Cookie 安全**：公网明文传输密码与 JWT。最低成本是 Nginx/Caddy 反代终止 TLS，
   应用侧把 Cookie 加 `Secure`、登录接口限流已有、补 `CSRF` 双提交或 SameSite=Strict 评估。
3. **提交频控**：`/judge` 每用户 N 秒 1 次 + 同时在判上限（现在一个人可以瞬间把队列打满，
   异步模式下表现为别人排队变慢，同步模式下直接打满 4 个并发位）。
4. **数据备份**：`mysqldump` 每日 + `questions/` 目录打包，保留 7 天；一条 cron + 一个恢复手册即可。

**P1 — 决定"像不像一个成熟 OJ"的体验项**

5. **`token_secret` 外置**：改成环境变量/配置文件（现在是硬编码字符串，泄露即可伪造任意用户 JWT）。
6. **黑名单持久化**：注销后的 token 落到库或 Redis，避免重启后 2 小时内旧 token 复活。
7. **重判能力**：管理端"重判这条/这批"，把 `submission.state` 改回 `pending` 即可复用现有 worker。
8. **多语言判题**：至少加 Python3（编译脚本化，运行上限单独配），这是很多 OJ 的门槛功能。
9. **指标落库 + 简单告警**：把 `metrics.json` 每 30 秒采样一条进表，配一个"队列积压 > N 或 判题机全离线"
   的 webhook/邮件告警。

**P2 — 有更好、没有也能活**

10. 题面 Markdown（含公式），需要富文本渲染与 XSS 白名单。
11. 题目合集/题单、每日一题、推荐算法升级（现在按难度轮转随机）。
12. 用户主页、通过率、提交热力图。
13. 题解/讨论（需要内容审核与举报）。
14. 比赛系统（报名、赛题、榜单、封榜、赛后补题）——独立子系统，建议单独立项。

### 9.4 节奏建议（与"慢速拓展"一致）

- 下一轮：**P0-1 邮箱验证**（§十 已给技术评估），做完账号闭环的第一步；
- 再下一轮：**P0-2 HTTPS/反代** + **P0-4 备份**（都是部署层，一天内可完成，收益立竿见影）；
- 之后：**P0-3 提交频控** → **P1-5/6 安全项** → **P1-7 重判** → **P1-8 多语言**；
- P2/社区/竞赛：除非有明确使用场景，否则不建议现在投入——它们是"另一个产品的体量"。

### 9.5 明确不建议做的（避免架构漂移）

- 不要为了"上云"重写判题链路（现有 8081/8082 多机 + 队列已经够用）；
- 不要引入 Redis/MQ 只为"看起来架构先进"（MySQL 队列在 140 题、个位数并发的量级下完全够）；
- 不要在没做 HTTPS/频控前把服务暴露到公网。

## 十、邮箱验证技术评估（2026-11-21）

> 用户指令：注册登录"不够完善"，先做**邮箱验证**；本轮只做技术评估与边界考虑，**不动手实现**。

### 10.1 结论与推荐

- **该做，且建议作为 P0-1 的第一步**：现在注册不需要邮箱，用户名可任意占用，忘记密码没有任何自助路径
  （只能管理员手改库）。邮箱验证同时解决"账号可找回"和"注册可信度"两件事。
- **推荐发信方式：`curl` CLI（`smtps://`）起步**，外面包一层 `MailSender` 抽象（`log` 后端给测试用）。
  理由：`curl` 已带 TLS，不需要改 `httplib` 编译选项；注册/找回是低频操作，fork+exec 的成本可以忽略；
  C++ 直连 SMTP 要自己处理 STARTTLS/编码/重试，投入产出比差。
- **建议同批设计、分两步交付**：先"注册验证 + 重发"，再"找回密码 + 改密码"。两者共用
  `email_token` 表与发信通道，一起设计能避免二次改表。
- **验证策略建议：未验证账号可浏览题库、不可提交**（顶部横幅提示"去邮箱完成验证"），
  避免"注册完发现收不到信就彻底不能用"。

> **2026-11-21 二次评估**：账号模型改为"用户名 + 注册手段（邮箱，预留手机号）+ 密码"，
> 登录支持"用户名或邮箱 + 密码"。因此 §10.4 的"`user.email` 列方案"与 §10.5 的对应流程**已被 §10.8 取代**，
> 保留作对照；发信方式（§10.3）与令牌表思路仍然有效。

### 10.2 现状核查（已逐项确认）

| 项 | 现状 | 影响 |
|---|---|---|
| `l_oj.user.email` | `varchar(64) NOT NULL DEFAULT ''`，**无唯一索引**，线上全为空串 | 加唯一索引前必须先把空串改 `NULL` |
| 注册页 | **没有邮箱输入框** | `Register` 里读的 `email` 永远是空 |
| `Register` | 读可选 `email`，但不校验格式、不查重 | 可写入重复/非法邮箱 |
| 邮件发送 | `httplib.h` **未定义 `CPPHTTPLIB_OPENSSL_SUPPORT`**；`libcurl` 只有运行时、**无开发头文件**；无 `sendmail`/`msmtp`；有 `curl` CLI 与 `python3`（含 `smtplib`） | 只能用 curl CLI 或 python3 发信 |
| 令牌表 | 无 | 需要新表 `email_token` |
| 限流设施 | 内存限流（登录失败锁定） | 发信冷却可复用同一套内存计数，重启清零可接受 |
| 迁移机制 | `dp/*.sql` + `schema_migration` 幂等记账 | 新迁移沿用该模式 |

### 10.3 发信方案对比

| 方案 | 做法 | 优点 | 缺点 | 建议 |
|---|---|---|---|---|
| A | C++ 直连 SMTP（socket + STARTTLS） | 无外部进程 | 要自己实现 TLS/编码/重试，坑多 | 不做 |
| **B** | `popen`/`fork+exec` 调 `curl --url smtps://... --mail-from --mail-rcpt --upload-file -` | 简单、TLS 由 curl 负责、退出码可判断 | 每条信一个进程（低频可接受）；密码要经 `-u` 或配置文件 | **推荐起步** |
| C | `python3` 小脚本（`smtplib` + `ssl`），stdin 收 JSON、stdout 回结果 | 模板/编码处理方便、易测 | 多一个运行时依赖，错误信息要约定 | 备选 |
| D | 编译时开 `CPPHTTPLIB_OPENSSL_SUPPORT`，调云厂商 HTTP API | 可规模化、有投递统计 | 需要 OpenSSL 开发包、改构建、要账号与签名 | 规模化后再上 |

### 10.4 数据模型（v1：仅邮箱列，**已被 §10.8 取代**）

```sql
-- 1) 空串先改 NULL，否则多行 '' 会撞唯一键
UPDATE user SET email = NULL WHERE email = '';
-- 2) 邮箱列扩容 + 唯一
ALTER TABLE user
  MODIFY email VARCHAR(128) NULL,
  ADD UNIQUE KEY uk_email (email);
-- 3) 验证状态
ALTER TABLE user ADD COLUMN email_verified TINYINT NOT NULL DEFAULT 0 AFTER email;
-- 4) 令牌表（只存 sha256，不存明文）
CREATE TABLE IF NOT EXISTS email_token (
  id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
  user_id BIGINT UNSIGNED NOT NULL,
  email VARCHAR(128) NOT NULL,
  token_hash CHAR(64) NOT NULL,
  purpose VARCHAR(16) NOT NULL,         -- 'verify' | 'reset'
  expire_time DATETIME NOT NULL,
  used TINYINT NOT NULL DEFAULT 0,
  create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
  UNIQUE KEY uk_hash (token_hash),
  KEY idx_user_purpose (user_id, purpose)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

- 存量 5 个账号 `email_verified=0`；`admin01`/`lsir` 由管理员手工置 1，避免被自己的策略挡在后台外。
- 令牌 32 字节随机 → `sha256` 入库；`verify` 有效期 24 小时，`reset` 30–60 分钟，一次性（`used=1`）。

### 10.5 流程边界（实现时必须逐条守住）

1. **注册**：仍允许注册成功（否则老用户流程全变），写入 `email` + `email_verified=0`，随即发验证信；
   邮箱必填 + 格式校验（单个 `@`、长度 ≤128、**禁止 `\r\n`** 防邮件头注入）+ 归一化（trim + 小写）+ 唯一性检查。
2. **未验证账号**：可浏览、看题、看自己的提交；**禁止提交**（`/judge` 返回 403 `"请先完成邮箱验证"`），
   顶部横幅提示 + 重发入口。管理员不受限。
3. **验证**：`GET /verify-email?token=<明文>`；三种失败（不存在/已用/过期）**统一提示"链接无效或已过期"**，
   不泄漏哪个邮箱注册过；成功后置 `email_verified=1` 并跳登录页。
4. **重发**：60 秒冷却 + 每账号每天 5 次 + 同一邮箱每天 20 次（防被用来轰炸别人）。
5. **找回密码**：`POST /forgot` 接收用户名或邮箱，**无论是否存在都返回同一句**"如果该账号存在，我们已发送邮件"；
   重置成功后使该用户**所有旧 JWT 失效**（需要 `user.token_version` 或黑名单入库，与 P1-6 一起做）。
6. **改密码（登录态）**：校验旧密码 → 更新 → 踢掉其他会话；与找回共用密码强度校验。
7. **链接域名**：从配置读 `OJ_BASE_URL`（反代后 `Host` 不可信）；scheme 取 `X-Forwarded-Proto` 或配置。
8. **凭据**：SMTP 账号/密码只从环境变量或 `conf/mail.conf`（600，进 `.gitignore`）读，**不写库、不写日志**。
9. **邮件内容**：纯文本 + 一个链接，不拼接任何用户输入；超时 10s、失败重试 1 次、失败只记 `user_id` 与邮箱域名。
10. **并发/滥用**：同一用户并发请求用唯一键 + `INSERT IGNORE` 兜底；发信失败不影响注册主流程（后置重发）。

### 10.6 工作量与阶段（建议 3 步，每步独立提交）

| 步骤 | 内容 | 预估 |
|---|---|---|
| E1 | `dp/010` 迁移 + `MailSender`（log/curl 两个后端）+ 注册页加邮箱 + 格式/唯一性校验 | 0.5–1 天 |
| E2 | 发信 + `GET /verify-email` + 重发冷却 + 未验证禁提交 + 横幅 | 1 天 |
| E3 | 找回密码 + 改密码 + 旧 JWT 失效（依赖 P1-6 的黑名单持久化） | 1–1.5 天 |

测试：新增 `test/email_regression.sh`，用 `log` 后端（把邮件正文打到日志）取 token 直跑链路；
覆盖 正常验证 / 重复使用 / 过期 / 冷却 / 不存在邮箱不泄漏 / 未验证禁提交；四套既有回归不得回归。

### 10.7 需要你拍板（D1–D7）

| 编号 | 问题 | 我的建议 |
|---|---|---|
| D1 | 发信方式 A/B/C/D | **B（curl）**，包 `MailSender` 抽象 |
| D2 | 未验证账号是否禁止提交 | **禁止提交、允许浏览** |
| D3 | 邮箱是否必填 | **必填**（老账号登录后引导补填） |
| D4 | 找回密码是否同批做 | **同批设计、分两步实现** |
| D5 | 是否加"改密码"页 | **要**，与找回共用表单 |
| D6 | 是否顺手把 `token_secret` 外置 | **一起做**（成本低、收益高） |
| D7 | SMTP 账号来源 | 自有邮箱/企业邮箱/云 SES，你定 |

### 10.8 身份与登录模型（二次评估，2026-11-21）

**需求**（用户表述）：账号 = 注册手段（邮箱，未来可扩展手机号）+ 用户名 + 密码；**用户名唯一不可重复**；
登录可选择"用户名 + 密码"或"注册手段 + 密码"。

#### 10.8.1 模型：把"身份凭据"从 `user` 表拆出来

```sql
-- 账号本体：不再持有 email
-- user(id, username UNIQUE, password_hash, role, status, token_version, create_time)

CREATE TABLE IF NOT EXISTS user_identity (
  id BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
  user_id BIGINT UNSIGNED NOT NULL,
  type VARCHAR(16) NOT NULL,            -- 'email'；未来 'phone'
  value VARCHAR(128) NOT NULL,          -- 归一化：邮箱 lower+trim；手机 E.164
  verified TINYINT NOT NULL DEFAULT 0,
  is_primary TINYINT NOT NULL DEFAULT 1,
  create_time DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
  UNIQUE KEY uk_type_value (type, value),
  KEY idx_user (user_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

理由：邮箱在这里不是"资料字段"，而是**登录凭据**。把它独立成表后，加手机号只是多一行 `type='phone'`，
`user` 表、登录判定、唯一性规则都不用动；也避免"email 一列 + phone 一列"各自带索引、各自维护验证位的碎片化。

#### 10.8.2 登录判定（保持旧兼容）

- 表单字段名继续沿用 `username`（前端与 6 套回归脚本都不改），标签文案改成"用户名或邮箱"；
  同时接受 `account` 作为别名。
- 判定规则：值里**含 `@`** → 按邮箱走 `user_identity(type='email', value=lower(trim(x)))` 找 `user_id`；
  否则按 `user.username` 查。现用户名规则是 `[A-Za-z0-9_]{4,32}`，**天然不含 `@`**，无歧义、无需用户选"登录方式"。
- 两种失败统一"账号或密码错误"，且"用户不存在"也跑一次完整 PBKDF2（现有实现已如此），防时序枚举。
- 限流键从 `username@ip` 改为 `归一化账号@ip`，避免"用邮箱撞、用用户名也被绕过"。

#### 10.8.3 注册

- 必填三项：`username` + `email` + `password`（+确认框）。
- 先查用户名、再查邮箱：**分别明确提示**"用户名已被占用"/"邮箱已被注册"——注册接口本身无法隐藏占用情况，
  靠频率限制（同 IP 每小时 N 次）+ 后续验证码缓解；登录/找回才用统一话术防枚举。
- 事务：`INSERT user` + `INSERT user_identity(verified=0)` 同事务；随后发验证信；发信失败不回滚注册，
  只记录并允许重发。

#### 10.8.4 验证、找回、改密

| 场景 | 行为 |
|---|---|
| 未验证账号 | 可登录、可浏览、**禁提交**（`/judge` 403 `"请先完成邮箱验证"`）；顶部横幅 + 重发按钮；管理员不受限 |
| 验证接口 | `GET /verify-email?token=`，三种失败统一"链接无效或已过期"；成功置 `verified=1` |
| 重发 | 60 秒冷却 + 每账号每天 5 次 + 同邮箱每天 20 次 |
| 找回密码 | `POST /forgot` 按邮箱查 identity，无论存在与否都回同一句；`token` 30–60 分钟一次性 |
| 改密码（登录态） | 校验旧密码 → 更新 → 其他会话失效 |
| 失效手段 | `user.token_version`；JWT 增加 `tv` 声明；`CheckToken` 取用户比对 `tv`，不一致即 401 |

**代价**：`CheckToken` 从"纯验签"变成"验签 + 一次主键查询"。当前 QPS 极低，直接查库即可；
若以后扛不住，再加 30–60 秒的 `user_id → tv` 缓存（代价是撤权最多晚 1 分钟生效）。

#### 10.8.5 边界（在 §10.5 基础上补充）

1. 用户名**唯一且大小写不敏感**（当前 collation 已如此），展示保留注册时写法；邮箱统一小写、唯一。
2. 同一 `(type, value)` 全局唯一 → 一个邮箱只能绑一个账号；同一用户同类型只允许一个 `is_primary`。
3. 换绑邮箱 = 新增 identity（verified=0）→ 验证 → 切 primary → 通知旧邮箱；**本轮不做**，但表结构支持。
4. 存量 5 个账号没有邮箱：登录后强制补填并验证；`admin01`/`lsir` 由管理员手工置 `verified=1` 兜底，
   避免被自己定的策略锁在后台外。
5. 管理员账号与普通账号同一套模型，`role` 仍单独判定（现查库），不与邮箱验证耦合。
6. 手机号本轮不做；`type` 字段与 `MailSender` 抽象留好扩展位（将来短信走同类 `Notifier`）。
7. 邮箱长度 ≤128（表里已扩到 128）、禁止 `\r\n`（防邮件头注入）；链接域名取配置，不信 `Host`。
8. 未验证账号**可以**登录、注销、看自己的提交，但提交、改密、找回都要求已验证（改密可放宽为"登录态即可"）。

#### 10.8.6 迁移（`dp/010_add_identity.sql`）

```sql
-- 1) 令牌版本（旧 token 一次性失效用）
ALTER TABLE user ADD COLUMN token_version INT NOT NULL DEFAULT 0 AFTER status;
-- 2) 身份表（见 10.8.1）
CREATE TABLE IF NOT EXISTS user_identity ( ... );
-- 3) 把存量非空邮箱搬进身份表（本机目前全为空串，仅形式）
INSERT IGNORE INTO user_identity (user_id, type, value, verified, is_primary)
SELECT id, 'email', LOWER(TRIM(email)), 0, 1 FROM user WHERE email <> '';
-- 4) 去掉 user.email，避免双写漂移
ALTER TABLE user DROP COLUMN email;
```

影响面：`user_model.hpp`（`User`/`UserRow` 去掉 email）、`ListUsers` 改 `LEFT JOIN user_identity`
（`type='email' AND is_primary=1`），管理端用户列表仍显示邮箱；`Register`/`Login` 改走身份表。

#### 10.8.7 工程量修订

| 步骤 | 内容 | 预估 |
|---|---|---|
| E0 | `dp/010` + `user_identity` 模型 + 登录支持用户名/邮箱 + `token_version` | 0.5–1 天 |
| E1 | 注册收邮箱 + `MailSender`（log/curl）+ 验证/重发 + 未验证禁提交 + 横幅 | 1 天 |
| E2 | 找回密码 + 改密码 + 旧 token 失效 | 1–1.5 天 |
| E3 | 前端三页（注册补邮箱、登录改"用户名或邮箱"、忘记/重置密码） | 0.5 天 |

测试：`test/email_regression.sh`（log 后端取 token）：用户名登录、邮箱登录、大小写邮箱、错误统一话术、
未验证禁提交、验证成功、重发冷却、找回不泄漏、重置后旧 Cookie 立即 401。四套既有回归不得回归。

#### 10.8.8 实施记录（2026-11-21，E0 + E1 已完成）

| 阶段 | 状态 | 落地内容 |
|---|---|---|
| E0 身份模型 | ✅ | `dp/010_add_identity.sql`；`user` 去 `email` 加 `token_version`；`user_model` 的 `Register` 改事务、单行查询收敛到 `FetchOneLocked`（LEFT JOIN `user_identity`）、新增 `SelectByAccount/EmailExists/BumpTokenVersion`；`user_control` 登录支持用户名或邮箱、JWT 带 `tv`、`CheckToken` 现查库比对 `token_version` |
| E1 发信与验证 | ✅ | `comm/CryptoUtil::Sha256Hex`；`oj_server/mail_sender.hpp`（`log`/`curl` 两个后端，配置 环境变量 > `conf/mail.conf` > 默认）；`oj_server/email_model.hpp`（只存 sha256、`Consume` 原子防双花、`RecentCount` 冷却）；`dp/011_create_email_token.sql`；注册必填邮箱 + 验证邮件；`GET /verify-email`、`POST /resend-verify`；`/judge` 未验证 403 `4004`；`/me` 返回 `email/verified`；注册/登录页与导航栏提示 |
| E2 找回/改密 | ✅ | `email_model` 五个验证码接口加 `purpose` 参数；`user_model.SetPassword`；`user_control` 的 `SendResetCode`（未知邮箱静默 200 防枚举）/`ResetPassword`/`ChangePassword`（旧密码校验 + 重签 Cookie + 拉黑旧 jti）；`POST /reset/send-code`、`POST /reset`、`POST /account/password`；重置/改密后 `token_version+1` 旧会话立即失效 |
| E3 前端三页 | ✅ | `wwwroot/reset.html`（邮箱验证码 + 新密码 + 60s 倒计时）、`wwwroot/account_password.html`（旧密码 + 新密码）；`login.html` 加"忘记密码？"、`navbar.js` 下拉加"修改密码"；注册补邮箱、登录改文案已在 E1 完成 |

提交闸门放行规则（务必保持）：`email.empty() || verified || role == 1` —— 存量无邮箱账号与管理员不被锁死，
新注册账号必有邮箱，不存在绕过口子。

#### 10.8.10 设计变更：验证码注册（2026-11-22，取代 E1 的"先注册后验证"）

用户决定：注册改为**填表 + 邮箱验证码，验证码正确才创建账号**，发信先用个人 QQ 邮箱 + 授权码。
这比 E1 的链接流程更适合"注册即闭环"——不产生未验证账号，也就不需要"未验证禁止提交"这条闸门兜底。

**流程（一次提交，不落半成品账号）**
1. 用户在注册页填 用户名 / 邮箱 / 密码，点"发送验证码"；
2. `POST /register/send-code {email}`：校验格式 → 查邮箱是否已注册（已注册直接 1006）→ 60 秒冷却 →
   生成 6 位数字码，`sha256(code + email + 随机盐)` 入库（`email_token`，`purpose='register'`，10 分钟有效）→ 发信；
3. 用户填验证码 → `POST /register {username,password,email,code}`：校验码（最多 5 次错误，超限作废）→
   **一次事务**创建 `user` + `user_identity(type='email', verified=1)`；
4. 不自动登录（与现状一致，注册成功回登录页）。

**为什么不在"发码"时先建账号**：待验证账号会成为"半成品"（占用户名、占邮箱、需要清理），
并发下还要处理"同一邮箱两张票"；而"码只绑定邮箱、注册时一次建号"没有中间态，用户名/邮箱冲突
交给事务 + `UNIQUE` 约束兜底。

**数据模型**：复用 `email_token`，`dp/012` 增加 `attempts TINYINT NOT NULL DEFAULT 0`、`ip VARCHAR(64) NOT NULL DEFAULT ''`；
不新增表。`purpose`：`register`（新注册）、`verify`（存量账号补验证，链接流程保留）、`reset`（E2）。

**边界与硬约束**
- 码：6 位数字、10 分钟有效、单票 5 次错误即作废；重发冷却 60 秒；
  同邮箱 10 封/天、同 IP 20 封/小时（按 `email_token.ip` 统计，超限 429）。
- 不泄漏"码是否正确"之外的内部信息；错误统一话术"验证码无效或已过期"。
- 发码接口未鉴权，是**发信成本与信誉风险**的入口：限流必须落库（多实例/重启都有效），并记日志便于追。
- 邮件正文只含 6 位码与有效期，不含链接；`From` 必须等于认证邮箱。
- QQ 邮箱：`smtps://smtp.qq.com:465` + **授权码**（不是登录密码），有日发信量上限；
  授权码只进 `oj_server/conf/mail.conf`（已 gitignore，`chmod 600`），不进代码、不进日志、不进提交。
- 存量未验证账号（如 E0 测试的 `emailuser1`）继续用 `/verify-email` 链接补验证；新流程上线后
  `/register` 必须带 `code`，旧调用方（含测试脚本）同步改。
- 保留"未验证禁止提交"闸门（管理员/无邮箱账号豁免），作为兜底：历史数据与将来换绑邮箱仍可能出现未验证态。

**工作量（E1.5，约半天）**
1. `dp/012_add_token_attempts.sql`；
2. `email_model`：`InsertCode(email, code_hash, ip, ttl)`、`VerifyCode(email, code_hash, ip, *ok, *retry)`（原子 `attempts+1` 与作废）、`CountByEmail/CountByIp`；
3. `user_control`：`SendRegisterCode(email, ip)`、`Register` 增加 `code` 必填并复用事务；`CheckEmail` 已有的格式/头注入防护沿用；
4. 路由 `POST /register/send-code`；前端注册页加验证码输入 + "发送验证码（60s）"按钮 + 倒计时；
5. 测试：`email_regression.sh` 改为 OTP 主流程（发送→错码 5 次作废→正确码注册→重复邮箱/冷却/超限），
   保留链接流程用例给存量账号；补"码不可重放"。
6. 配置自检：加 `POST /admin/mail-test`（管理员）发一封测试信，便于配 QQ 邮箱时立刻确认通不通。

**待用户确认**：①6 位/10 分钟/5 次是否接受；②是否需要"注册成功自动登录"；③QQ 邮箱是否专用一个（
建议专号，避免触发个人邮箱风控）；④`base_url` 与站点对外地址是否就是 `http://192.168.175.129:8080`。

#### 10.8.9 待拍板（承接 §10.7，替换 D1–D4）

| 编号 | 问题 | 建议 |
|---|---|---|
| D1' | 用 `user_identity` 表还是继续 `user.email` 单列 | **身份表**（手机号/换绑都能接住） |
| D2' | 用户名大小写是否敏感 | **不敏感**（避免 Alice/alice 双号） |
| D3' | 注册时是否直接提示"邮箱已被注册" | **直接提示 + 频率限制** |
| D4' | 旧 token 失效是否上 `token_version` | **上**（否则重置密码后 2 小时内旧 token 仍能提交） |
| D5' | 存量账号补邮箱 | 登录后强制补填，管理员可手工 verified |
| D6' | 找回密码/改密码是否同批 | **同批设计、分两步做**（E2） |

#### 10.8.11 实施记录（E1.5 验证码注册，2026-11-22）

用户对 §10.8.10 的答复（m05638）：①6 位 / 10 分钟 / 5 次**接受**；②注册成功回登录页，但**先出提示**
（约 1 秒，提示框与全站风格统一）再跳转；③先用个人 QQ 邮箱小范围试，配置由我填好并删除明文；
④`base_url` 暂用 `http://192.168.175.129:8080`，后续换公网地址。

| 项 | 状态 | 说明 |
|---|---|---|
| 数据层 | ✅ | `dp/012_add_token_attempts.sql`（`attempts`、`ip`）；码只存 `sha256(pepper\|email\|code)` |
| 发码 | ✅ | `POST /register/send-code`；60 秒冷却、单邮箱 10 封/天、单 IP 20 封/小时；发信失败即作废 |
| 校验 | ✅ | 最新一条未用未过期；错 5 次作废；命中即置 `used=1`（一次性） |
| 注册 | ✅ | 验证通过才建账号，直接 `verified=1`（不产生未验证账号）；用户名/邮箱唯一 |
| 前端 | ✅ | 验证码行 + 60s 倒计时 + toast；注册成功 toast 后 **1s** 跳登录页 |
| 测试 | ✅ | `email_regression.sh` **27/27**；`async` 22/22、`admin` 140/140、`judge` 77/77 |

**发信现状（未真正发信）**：`oj_server/conf/mail.conf`（0600，已 gitignore）已填 QQ 账号与授权码，
但实测 **IMAP 可登录、SMTP 报 `curl: (67) Login denied`**（465/587 都试过）——该邮箱的 **SMTP 服务未开启**。
因此当前 `backend = log`（验证码进日志，站点注册可用）；用户在 QQ 邮箱设置里开启 SMTP 后，
把 `backend` 改成 `curl` 即可真实发信。授权码已从 `mail.conf.example` 移除，模板只剩占位。

**顺带修正**：`OnlineJudge/.gitignore` 之前把路径写成 `OnlineJudge/...`（相对该目录变成
`OnlineJudge/OnlineJudge/...`，实际没生效），已改为相对路径，`conf/mail.conf`、`_deleted/`、`.staging/` 现在真被忽略。

**E2 + E3 已完成（2026-11-24）**：找回密码（邮箱 6 位码，600 秒 / 5 次 / 一次性，未知邮箱同话术不落库）、
登录态改密（校验旧密码、新旧不得相同、成功后 `token_version+1` 并重签当前 Cookie）；前端新增
`reset.html`、`account_password.html`。回归：`account_regression.sh` 32 项、`email_regression.sh` 34 项
（补回 E1 链接流程 7 项）、异步 22、管理端 140、同步判题 77 全绿。

**管理员强制下线已完成（2026-11-24）**：`POST /admin/users/{id}/kick` 递增 `token_version`，旧 JWT 立即 401，
账号状态与角色不变、可立即重新登录；不能踢自己；写 `user_kick` 审计。**仍在 backlog**：换绑邮箱、手机号、
发信重试队列、`/admin/mail-test` 配置自检。

**2026-11-22 补充：SMTP 已打通。** 之前 `Login denied` 的根因不是授权码，而是 QQ 只接受
`AUTH LOGIN`，curl 默认先试 `AUTH PLAIN` 且不降级。`mail_sender.hpp` 的 curl 配置固定加
`login-options = "AUTH=LOGIN"` 后真实发信成功：用 `392460746@qq.com` 完成"发码 → 注册 → 登录 → 提交"
全链路（验证完已删除该测试账号）；`conf/mail.conf` 现在 `backend = curl`。
