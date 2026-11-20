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
> 当前回归：`test/judge_regression.sh` **77** 项、`test/admin_regression.sh` **140** 项、
> `test/async_regression.sh` **22** 项、`test/offline_regression.sh` **12** 项、`test/queue_model_test` **8** 项；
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

下一轮做 **N7 时区改造**（统一存 UTC、展示层换算）。
