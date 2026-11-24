# 代码推进记录（DEVLOG）

> 这份文档只记录**已经落地**的改动，计划和待办在 `ROADMAP.md`。
> 约定（按你的要求）：
> 1. 每个条目写清：**为什么改 / 改了哪 / 关键函数怎么读 / 怎么测的 / 结论**；
> 2. 一次改动 = 一个条目，改完立刻跑一次**简单回归**；
> 3. 每 3~4 次改动跑一次更完整的**单元 / 集成测试**（统一用 `test/` 下的脚本，可重复执行）。

## 进度索引

| 编号 | 日期 | 内容 | 回归方式 | 状态 |
|------|------|------|----------|------|
| S1 | 2026-11-14 | 判题链路清障（题目判空 / 重试上限 / 超时 / 前端判断） | 手工 5 例 + 脚本 | 完成 |
| S2 | 2026-11-14 | 判题结果规范化，新增 `verdict` 字段 | 脚本 7 例矩阵 | 完成 |
| S0 | 2026-11-14 | 数据库隔离（新建 `l_oj`、代码切库） | 注册新账号只落新库 + 脚本 | 完成 |
| S3 | 2026-11-14 | 提交记录落库（新表 + `submission_model.hpp`，只写不读） | 脚本 17 项断言 | 完成 |
| S4 | 2026-11-14 | 提交记录列表页 `/submissions` | 脚本 18 项断言 + 空态手工验证 | 完成 |
| S4.1 | 2026-11-14 | 判题结论修正：退出码没传出来，全被判成 AC | 脚本 19 项断言 | 完成 |
| S5 | 2026-11-14 | 单次提交详情页 `/submission/{id}` | 脚本 24 项断言（含 XSS） | 完成 |
| S6 | 2026-11-14 | 修通标准输入通路（input -> stdin） | 脚本 26 项断言 | 完成 |
| S7 | 2026-11-14 | 题目支持 ACM 模式 + 逐组比对（第 13 题试点） | 脚本 36 项断言 | 完成 |
| S8 | 2026-11-14 | compile_server 编译一次跑多组（`/compile_and_run_batch`） | 脚本 38 项断言 | 完成 |
| S9 | 2026-11-14 | 时间/内存度量（`wait4` + `rusage`），详情页展示耗时与峰值内存 | 脚本 42 项断言 | 完成 |
| S10-1 | 2026-11-14 | 请求体上限 4MB + 代码上限 64KB（状态码 -4 = 代码过长） | 脚本 44 项断言 | 完成 |
| S10-2 | 2026-11-14 | 并发上限 4（原子计数 + RAII 归还，忙时返回 status=-2 而非 503） | 脚本 45 项断言 | 完成 |
| S10-3 | 2026-11-14 | 输出上限（RLIMIT_FSIZE 4MB + 回传 1MB 截断 + truncated 标记）、模板渲染判空、耗时显示判据、并发数可配 | 脚本 48 项断言 | 完成 |
| S10d | 2026-11-14 | 判题机 token 校验（`X-Judge-Token`，env 或 `./conf/judge_token`，未配置则不校验） | 脚本 52 项断言 | 完成 |
| S10c | 2026-11-14 | 子进程沙箱：关继承 fd、切工作目录到 temp、umask 0600、NO_NEW_PRIVS；改为以 `ojrun` 直接启动（删除 setuid），附 systemd 单元与切换脚本 | 脚本 59 项断言 | 完成 |
| S10c-补 | 2026-11-14 | 部署形态真正落地并验证：修 systemd `200/CHDIR`、沙箱断言改为"用户程序自报"、`--offline` 无权停止时跳过 | 脚本 59 项断言（systemd 形态） | 完成 |
| S11a | 2026-11-14 | 提交表加判题状态（`state`/`judge_time`）、模型层加认领/回填/超时重置 | `test/queue_model_test.cc` 8 项 + 全量回归 59 项 | 完成 |
| S11b | 2026-11-14 | 异步判题 worker + `OJ_ASYNC_JUDGE` 开关；`Judge` 支持"回填已有记录" | `test/async_regression.sh` 13 项（异步）+ 全量回归 59 项（同步） | 完成 |
| S11c | 2026-11-14 | 前端轮询"判题中"：轻量状态接口 + 题目页/详情页/列表页三处展示；重写 README | `test/async_regression.sh` 22 项 + 同步回归 59 项 | 完成 |
| 前端 | 2026-11-18 | 统一导航栏 + 首页/题库页按设计稿重做 + 管理子导航下移 | 异步 22 / 管理端 114 / 同步 60 | 完成 |
| S12 | 2026-11-18 | 异步判题改为**默认开启**（`OJ_ASYNC_JUDGE=0` 退回同步）；抽出同步/异步共用的请求校验 | 异步 22 项 + 同步 60 项 | 完成 |
| 41 | 2026-11-20 | N3 判题机隔离加固（Landlock 文件系统白名单） | 临时实例 67/67 + 异步 22/22 | 完成 |
| 42 | 2026-11-20 | N4 观测性（/admin/metrics、周期探活、并列轮转） | 管理端 131/131、扩容 12/12、同步 67/67、异步 22/22 | 完成 |
| 43 | 2026-11-20 | N5 题库服务端筛选/分页 + 标签体系 | 管理端 138/138、同步 75/75、异步 22/22 | 完成 |
| 44 | 2026-11-20 | 文档阶段回归 + 题库工具条按钮/标签胶囊 UI 修正 | 同步 75/75、异步 22/22、管理端 138/138 | 完成 |
| P1 | 2026-11-18 | 管理端**鉴权地基**：角色现查库、`/admin` 路由守卫（401/403/200）、导航栏"管理"入口、占位页 | `test/admin_regression.sh` 21 项 + 异步 22 项 | 完成 |
| P11 | 2026-11-18 | 用户列表分页（每页 50）+ 按状态筛选（全部/正常/已封禁） | admin 114 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P10 | 2026-11-18 | 审计日志筛选（动作/管理员/对象/日期区间）+ 分页（每页 50，页码越界夹回） | admin 111 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P9 | 2026-11-18 | 用户管理页：列表/搜索、设为管理员/降权、封禁/解封（封禁对已登录会话立即生效）；入口挂在管理后台 | admin 105 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P8 | 2026-11-18 | 判题机自动恢复：探活线程每 5 秒把离线的捞回在线；提交时全离线先探一轮；`/admin/machines`、`/admin/recovery` | admin 91 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P7 | 2026-11-18 | 用例管理（ACM 逐组增改删，保持 1..N 连续）+ 管理操作审计（`admin_log` 表 + `/admin/logs`） | admin 81 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P6 | 2026-11-18 | 下线与归档：status=1 + 目录移到 `_deleted/<题号>-<时间戳>/` + 恢复；顺带修 `/question` 空 body 200 | admin 68 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P5 | 2026-11-18 | 编辑题目：表单复用 + 原子写 + 语法检查 + 模式切换（func↔acm）的连带清理 | admin 54 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P4 | 2026-11-18 | 新增题目：表单 + 校验 + 先落文件后落库 + `g++ -fsyntax-only` 前置检查 + `/admin/reload` | admin 39 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P3 | 2026-11-18 | 题目管理**只读列表 + 一致性自检**：`admin_model.hpp` 三方核对（problem 表 / questions.list / 目录），`/admin/problems` 真实列表 | admin 31 项 + 同步 60 项 + 异步 22 项 | 完成 |
| P2 | 2026-11-18 | 题目**元数据入库**（`problem` 表 + 迁移脚本 + `problem_model.hpp` + `oj_model` 改查库、正文仍读文件） | 同步 60 项 + 异步 22 项 + 管理 25 项 | 完成 |

---

## 0. 先记住的几个环境事实

**编译 / 启动**

```bash
cd oj_server     && make && ./oj_server            # 监听 8080
cd compile_server && make && ./compile_server 8081 # 监听 8081
```

**⚠️ Makefile 的坑**：`oj_server/Makefile` 的依赖只写了 `oj_server: oj_server.cc`，
**头文件不在依赖里**。所以改了 `.hpp` 之后直接 `make` 会提示 `'oj_server' is up to date`，
拿到的是旧二进制。必须：

```bash
make clean && make
```

**⚠️ 重启服务的坑**：`httplib` 在 Linux 上给监听 socket 设了 `SO_REUSEPORT`，
所以**两个 oj_server 能同时绑 8080**，内核把请求分给两边。如果重启时旧进程没被真正杀掉，
你会看到"两个进程都在 listen"，然后表现出一堆莫名其妙的随机失败——因为两边各自维护一份
`LoadBlance` 状态（一边认为 8081 在线、另一边认为已摘除），同一个请求打到不同进程结果不同。

重启后**必须确认只有一个 listener**：

```bash
ss -lntp | grep ':8080'     # 只能有一行
pgrep -x oj_server          # 只能有一个 pid
```

这个坑真的踩到了：S6 收尾跑 `--offline` 时"恢复后再判"偶发失败，最后查出来是 09:15 和 09:22
各留了一个 oj_server，一个的机器表是坏的。

**测试账号**：回归脚本会自动注册 `regress01 / Test12345`（已存在则忽略）。

---

## S1. 判题链路清障

### 为什么改

上一步通读代码时发现 4 个"会让判题结果不可信"的硬伤，先修它们，不改任何架构：

1. `oj_control.hpp` 里 `model_.GetOneQuestion(number, &q)` 的返回值被忽略。
   题目号不存在时 `q` 是空对象，`q.tail` 为空 → 相当于把用户代码**不做任何测试**直接编译运行，
   还会返回"编译运行成功"。这是"假 AC"。
2. 判题重试是 `while (true)`，后端返回非 200 时只 `DecLoad()` 就重试**同一台**机器，
   没有上限、不摘除。后端一旦半死不活，这个请求线程就永远卡住。
3. `httplib::Client` 没设超时，后端 TCP 能连上但不回包时，请求线程会无限期阻塞。
4. `one_question.html` 里写的是 `if (status == 0)`。`status` 不是局部变量，
   会解析成 `window.status`（字符串 `""`），而 `"" == 0` 在 JS 里是 `true`，
   于是无论判题结果如何都会渲染空的 stdout/stderr 区块。

### 改了哪

**文件：`oj_server/oj_control.hpp`**

| 位置 | 改动 |
|------|------|
| `oj_control.hpp:229` | 新增 `status` 取值约定注释（0 / -1 / -2 / -3 / >0），后面所有代码都按这个约定读 |
| `oj_control.hpp:259` `MakeJudgeError()` | 新增。构造一条"判题失败"的 JSON，字段和 compile_server 正常返回保持一致（`status/reason/stdout/stderr`），前端拿到的结构永远是同一种 |
| `oj_control.hpp:288` `Judge()` | 函数体重写（签名不变，调用方无感知） |
| `oj_control.hpp:290-296` | 题目判空：`if (!model_.GetOneQuestion(number, &q))` → 直接返回 `status=-1`，不再往下走 |
| `oj_control.hpp:300-305` | 请求体校验：`reader.parse` 失败或没有 `code` 字段 → `status=-1` |
| `oj_control.hpp:319` | `const int kMaxRetry = 3;` 重试上限 |
| `oj_control.hpp:321` | `while(true)` 换成 `for (retry = 1; retry <= kMaxRetry && !done; retry++)` |
| `oj_control.hpp:334-335` | `cli.set_connection_timeout(2, 0)` / `cli.set_read_timeout(15, 0)` |
| `oj_control.hpp:367` | 重试用尽 → `MakeJudgeError(-2, ...)`，保证 `out_json` 永远不是空串 |

**文件：`oj_server/templatehtml/one_question.html:608`**

```diff
-                if (status == 0) {
+                if (_status === 0) {
```

### 关键函数怎么读

`Judge()` 现在是一条直线，分 4 段，建议对照源码按段读：

```cpp
void Judge(const std::string &number, const std::string in_json, std::string *out_json)
{
    // 0. 题目必须存在                      -> oj_control.hpp:290
    // 1. 反序列化请求、拼完整代码            -> oj_control.hpp:299
    // 2. 选机器 + 发请求（最多 3 次）        -> oj_control.hpp:319
    // 3. 没结果就返回一条明确的错误          -> oj_control.hpp:366
}
```

三个值得记的点：

1. **`done` 标志 + `for` 条件里的 `&& !done`**：把"最多试 3 次"和"成功就退出"写在循环头上，
   比在循环体里到处 `break` 更好读，也保证了循环后能区分"成功"和"用完次数"。
2. **`auto res = cli.Post(...)`**：httplib 的 `Result` 有 `operator bool()`，`if (res)` 成立表示
   网络层成功（`res->status` 才是 HTTP 状态码）；不成立时 `res.error()` 给的是底层错误码
   （2 = 连接被拒绝）。**旧代码的 `if (auto res = ...)` 写法在 `else` 分支里访问 `res.error()`
   是合法的**，但容易看错，所以拆成了 `auto res = ...; if (res) {...} else {...}`。
3. **`set_read_timeout` 的单位是秒**，签名 `(time_t sec, time_t usec)`。15s 是给"编译 + 运行"留的余量；
   等 S9 做了时间/内存度量后，这个值应该按题目的 `cpu_limit` 动态算。

### 回归测试（改动后立即执行）

手工 5 例，观察点分别是"状态码/耗时/是否卡死"：

| 用例 | 期望 | 实测 |
|------|------|------|
| 正常提交（题目 1，回文数） | `status=0`，stdout 有两条"通过测试用例" | ✅ 1.1s |
| 题目 999 不存在 | `status=-1`，reason 含"不存在" | ✅ 立即返回 |
| 语法错误代码 | `status=-3`，stderr 带 g++ 报错 | ✅ 1.0s |
| 杀掉 compile_server 后提交 | `status=-2`，**不能卡住** | ✅ 10ms 返回 |
| 重启 compile_server + `kill -QUIT oj_server` 恢复后再提交 | `status=0` | ✅ |

第 4 例是这次改动的核心验收点：改之前这里会无限重试。日志里能看到完整过程
（`/tmp/oj.log`）：

```
[ERROR] 请求主机：192.168.175.129:8081 失败，底层错误码(Error Code): 2
当前在线主机：1
当前离线主机：0
[ERROR] 请求主机：192.168.175.129:8082 失败，底层错误码(Error Code): 2
当前在线主机：
当前离线主机：0 1
```

即：8081 连不上 → 摘除；换 8082 → 也连不上 → 摘除；没有在线机器 → 跳出循环 → 返回 -2。

第 5 例里的 `kill -QUIT` 是 `oj_server.cc:22` 注册的信号：`signal(SIGQUIT, Recovery)`，
收到后调用 `loadblance_.OnlineMachine()` 把所有机器重新标记为在线。
**这是个隐藏的运维接口**，没有 HTTP 入口，S10 加固时应该把它改成带鉴权的 `/admin/recovery`。

### 遗留

- 前端只修了判断条件，没有展示 `verdict`（S2 加了字段但 UI 还没用上，留到 S4/S5 做提交记录页时一起做）。
- 重试策略仍然是"同一台机器可被重选"，最坏情况会连续打同一台 3 次。等 S10 再考虑"失败即摘除 + 退避"。

---

## S2. 判题结果规范化：新增 `verdict`

### 为什么改

现在"判题结论"散落在 `reason` 这句中文里（"编译运行成功" / "超出时间限制"），
前端没法据此染色，将来写提交记录也没法统计。所以：**保留原有字段不动，只加一个机器可读的 `verdict`**。
这一步刻意不改前端，属于"只加不改"的兼容性改动。

### 改了哪

**文件：`oj_server/oj_control.hpp`**

| 位置 | 改动 |
|------|------|
| `oj_control.hpp:8` | `#include <signal.h>`（要用 `SIGXCPU` / `SIGABRT`） |
| `oj_control.hpp:237-257` | `ToVerdict(int status)`：status → 结论字符串 |
| `oj_control.hpp:259` `MakeJudgeError()` | 多写一个 `value["verdict"]`，保证错误分支也有结论 |
| `oj_control.hpp:273` `AddVerdict()` | 解析 compile_server 的返回体，补上 `verdict` 后重新序列化 |
| `oj_control.hpp:343` | `*out_json = res->body;` → `*out_json = AddVerdict(res->body);` |

`ToVerdict` 的映射：

```cpp
static std::string ToVerdict(int status)
{
    if (status == 0)       return "AC";   // 正常结束（注意：还不是"答案正确"，见下）
    if (status == -3)      return "CE";   // 编译错误
    if (status < 0)        return "SE";   // 请求/系统错误
    if (status == SIGXCPU) return "TLE";  // 24
    if (status == SIGABRT) return "MLE";  // 6
    return "RE";                          // 其他信号（段错误、除零……）
}
```

### 关键函数怎么读

- **`AddVerdict` 为什么放在 oj_server 而不是 compile_server？**
  compile_server 的职责是"编译 + 跑"，它连题目是什么都不知道（它只收到一段拼好的代码），
  所以"这次提交算什么结论"属于调度侧（oj_server）的语义。
  放在这边还有个好处：compile_server 的返回结构一个字节都不用动，已有客户端不受影响。
- **`value.get("status", -2)`**：jsoncpp 的带默认值取法。返回体里没有 `status` 时给 -2，
  这样 `ToVerdict` 会落到 `SE`，不会因为缺字段而崩。
- **`Json::StreamWriterBuilder` + `builder["emitUTF8"] = true`**：jsoncpp 默认会把中文转成
  `\uXXXX`，前端 `text()` 虽然也能显示，但日志和 curl 里全是转义不好读。
  加上 `emitUTF8` 后直接输出 UTF-8，`indentation = ""` 表示紧凑输出。
- **`SIGABRT → MLE` 是近似**：`RLIMIT_AS` 触顶后 `new` 抛 `bad_alloc`，未捕获就 `abort()`。
  但用户代码自己 `abort()` 也会落到这个分支。要精确区分，得等 S9 用 `wait4` 拿 `rusage`
  看峰值内存。**当前先接受这个近似**，`reason` 里仍然写的是"超出内存限制"。
- **`AC` 目前只代表"正常退出"**，不代表"答案对"——因为还没有输出比对（S6/S7 才做）。
  这一点在 S7 之前不能对外宣传成"通过了"。

### 回归测试（脚本化，7 例矩阵）

```bash
cd OnlineJudge && ./test/judge_regression.sh
```

| 用例 | 期望 verdict / status | 实测 |
|------|----------------------|------|
| 正常提交 | AC / 0 | ✅ |
| 编译错误 | CE / -3 | ✅ |
| 死循环（cpu_limit=1s） | TLE / 24 | ✅ |
| 申请 100MB（内存上限 30MB） | MLE / 6 | ✅ |
| 除零 | RE / 8 | ✅ |
| 题目 999 不存在 | SE / -1 | ✅ |
| 请求体不是 JSON | SE / -1 | ✅ |

> 测 AC 时踩过一个坑：第一版测试代码写的是
> `string(to_string(x).rbegin(), to_string(x).rend())`，
> 两个 `to_string(x)` 是**不同的临时对象**，迭代器区间无效（UB），运行时直接 abort，
> 于是被判成 MLE。这不是判题器的问题，是测试用例写错了——顺手记下来当反面教材。

---

## 3. 测试资产：`test/judge_regression.sh`

这是后面每一步都要复用的"简单回归 + 单测"入口。

```bash
./test/judge_regression.sh            # 常规：7 个判题矩阵用例（不动服务）
./test/judge_regression.sh --offline  # 额外：杀掉 compile_server 验证快速失败，然后自动拉起
```

设计上的几个点（读脚本时可以对照）：

1. `check <用例名> <题号> <payload文件> <期望verdict> <期望status>`：所有用例走同一个函数，
   期望值写在一行里，读起来就是一张表。
2. 断言用 `python3 -c` 解析 JSON 比较 `verdict|status` 组合，避免用 `grep` 匹配 JSON
   （字段顺序不固定，`grep` 很脆）。
3. 测试账号注册是"忽略失败"的：第一次跑会注册，后面跑返回 `1002 用户名已被注册`，
   脚本不把它当错误。
4. `--offline` 分支末尾会把 compile_server 重新拉起来，并给 oj_server 发 `SIGQUIT` 恢复机器列表，
   **保证脚本跑完环境是好的**，可以反复执行。
5. **踩过的坑**：一开始用 `( cd compile_server && nohup ./compile_server 8081 & )` 拉起服务，
   子进程继承了脚本 stdout 的管道，脚本逻辑早就跑完了、终端却一直不返回（表现为"卡住 60s"）。
   改成 `setsid ... </dev/null >log 2>&1 &` + `disown` 才干净。以后在脚本里拉后台服务都要这么写。

---

## 4. 切库到 `l_oj`（S0，已完成）

### 做了什么

`l_oj` 由你手工执行 `dp/001_create_l_oj.sql` 建好（这一步我这边 `sudo` 被沙箱的
`no new privileges` 挡住，做不了）。执行后我确认：

- `show databases` 里有 `l_oj`；
- `l_oj.user` 有两行：`id=1 lsir`、`id=4 regress01`（从 `oj.user` 迁移过来）；
- `show grants` 多了 `GRANT ALL PRIVILEGES ON l_oj.* TO oj@localhost`。

### 改了哪

| 文件 | 改动 |
|------|------|
| `oj_server/db_conf.hpp`（新） | `namespace ns_db` 里放 `db_host/db_port/db_user/db_passwd/db_name="l_oj"`，所有 model 共用一份配置 |
| `oj_server/user_model.hpp` | 删掉自己那 5 个连接常量，改成 `#include "db_conf.hpp"` + 一组 `using ns_db::db_xxx;` |
| `dp/init.sql` | `CREATE DATABASE oj` → `l_oj`，`USE l_oj`，授权改 `GRANT ALL ... ON l_oj.*` |

**`using` 那行怎么读**：`using ns_db::db_name;` 写在命名空间作用域里，是"把这个名字引进当前作用域"的
using-declaration，不是类型别名。这样下面 6 处 `db_name`、`db_user` 全都不用改，改动面最小。

### 怎么验证切库成功

注册一个只在新库才有的账号 `libcheck01`，然后：

```sql
select count(*) from l_oj.user where username='libcheck01';  -- 1
select count(*) from oj.user    where username='libcheck01';  -- 0
```

两边一个 1 一个 0，说明写路径确实指向新库了。随后跑 `judge_regression.sh` → `PASS=10 FAIL=0`。

---

## 5. S3. 提交记录落库（只写不读）

### 为什么改

判题结果现在随 HTTP 响应返回一次就没了：用户刷新页面就看不到自己刚才交了什么、得了什么结论，
我们也没法排查"某个用户说被判错了"。S3 只加"写"这一半，**返回给前端的结构一个字节都不动**，
列表页和详情页（要读）留给 S4/S5，这样每一步都能独立回归。

### 改了哪

| 文件 | 改动 |
|------|------|
| `dp/002_create_submission.sql`（新） | `submission` 表 DDL，已有库升级用，可重复执行 |
| `dp/init.sql` | 追加同一份 `submission` 表定义（全新安装走这个） |
| `oj_server/submission_model.hpp`（新） | `struct Submission` + `class SubmissionModel::Insert()` |
| `oj_server/oj_control.hpp` | `Judge()` 加 `user_id` 参数；成功后调 `RecordSubmission()` |
| `oj_server/oj_server.cc` | `/judge/(\d+)` 从 JWT 里取 `sub` 当 `user_id` 传下去 |

表结构（`submission`）：

```sql
id BIGINT UNSIGNED AUTO_INCREMENT PK,
user_id BIGINT UNSIGNED, question_number VARCHAR(8), verdict VARCHAR(8), status INT,
cpu_limit INT, mem_limit INT, code MEDIUMTEXT, stdout MEDIUMTEXT, stderr MEDIUMTEXT,
create_time DATETIME DEFAULT CURRENT_TIMESTAMP,
KEY idx_user_time(user_id, id), KEY idx_question(question_number)
```

### 关键函数怎么读

- **`SubmissionModel::Insert(const Submission &)` → `long long`**
  拼 SQL 插入，成功返回 `mysql_insert_id()`（新记录 id），失败返回 `-1`。
  `id > 0` 即成功，`RecordSubmission` 用它打日志。

- **为什么 Insert 里要 `std::lock_guard`**：一个 `SubmissionModel` 只有一条 `MYSQL` 连接，
  而 `mysql_` 句柄不是线程安全的。httplib 的 Server 默认多线程，两个请求同时判完就会串数据，
  所以整个 Insert 串行化。连接数只有 1 是这个项目当前的规模决定的，不用连接池。

- **`TruncateUtf8(const std::string &s, size_t limit)`**
  先判 `size() <= limit` 直接返回；否则从 `limit` 处**往前退**，只要当前字节是
  `(c & 0xC0) == 0x80`（UTF-8 续字节）就 `--n`。
  0xC0 = 1100 0000，`& 0xC0` 取高两位：`10` 打头（0x80~0xBF）就是续字节，
  说明切点落在某个多字节字符中间，退到该字符的首字节之后再 `substr`。
  **不这么做的话**：一个汉字 3 字节，`substr(0, 16384)` 会把它切成两半，
  MySQL 严格模式下报 `Incorrect string value`，松模式下变成乱码替换符。

- **`Escape()` 为什么开 `2 * n + 1`**：`mysql_real_escape_string` 最坏情况每个输入字节
  变两个（比如 `'` → `\'`），再加结尾 `\0`。缓冲区不够会写越界。

- **`RecordSubmission(user_id, number, code, q, result_json)`**（`oj_control.hpp` 私有）
  重新 parse 一遍已经序列化好的结果 JSON，取出 `verdict/status/stdout/stderr` 填进
  `Submission`。`code` 存的是**用户原始代码**（不是拼了 header/tail 的完整文件），
  `cpu_limit/mem_limit` 从 `Question` 取，方便以后按当时的限制复现。
  写库失败只 `LOG(ERROR)`，**不影响返回给用户的结果**——用户关心的是判题，DB 抖动不该连判题一起挂。

- **为什么 `SE` 不落库**：`SE` 表示"这次请求根本没走到判题机"（题目不存在 / 请求体缺 `code` /
  判题机全挂），不是一次真实的判题尝试，记下来只会污染记录。落库调用点放在
  `if (res->status == 200)` 分支里，天然满足。

### 怎么测的

`test/judge_regression.sh` 新增第 3 节"提交记录落库"，跑前记 `before`、跑后记 `after`：

| 断言 | 期望 |
|------|------|
| 矩阵 7 例后新增条数 | 恰好 5（AC/CE/TLE/MLE/RE） |
| 最近 5 条 verdict 倒序 | `RE,MLE,TLE,CE,AC` |
| `question_number='999'` 的记录 | 0 条（SE 不落库） |
| 60000 字节中文输出 | 响应 120049B 完整返回，落库 `16383B / 5461 字` |

```bash
./test/judge_regression.sh            # 15 项断言
./test/judge_regression.sh --offline  # 17 项（多两个下线/恢复用例）
```

结果：`PASS=17 FAIL=0`。16383 而不是 16384，正是 UTF-8 回退生效的证据；
5461 字 × 3 字节 = 16383，说明一个汉字都没切坏。

### 踩到的坑

1. **`dp/init.sql` 不能由 `oj` 账号整份执行**：第 16 行 `CREATE USER` 需要
   `CREATE USER` 权限，报 `ERROR 1227`，而 mysql 客户端**遇错即中止**，
   后面的建表语句根本不会执行。所以已有库升级统一走 `dp/002_*.sql`，`init.sql` 只用于全新安装（root 跑）。
2. **`LOG` 宏不 flush**：`LOG` 里用的是 `"\n"` 而不是 `std::endl`，重定向到文件时
   缓冲区不刷，`/tmp/oj.log` 看起来是空的（其实进程退出时才写）。当前靠 curl 的结果判断，
   日志这块留到 S10 统一处理。

---

## 6. S4. 提交记录列表页 `/submissions`（只读）

### 为什么改

S3 已经把每次判题写进 `submission` 表了，但用户看不到——交了题、刷新一下，记录就"消失"了。
S4 只加一个**纯读**页面把最近 50 条列出来，判题链路一行不动，出问题也只影响这一个新页面。

### 改了哪

| 文件 | 改动 |
|------|------|
| `oj_server/submission_model.hpp` | 新增 `struct SubmissionRow` + `bool ListRecent(int limit, std::vector<SubmissionRow> *out)` |
| `oj_server/oj_view.hpp` | 新增 `bool SubmissionsExpandHtml(rows, std::string *html)` |
| `oj_server/oj_control.hpp` | 新增 `bool AllSubmissions(std::string *html)` |
| `oj_server/oj_server.cc` | 新增 `svr.Get("/submissions", ...)`（公开，不要求登录） |
| `oj_server/templatehtml/submissions.html`（新） | 复用 `all_questions.html` 的整套 CSS，只换 `<body>` 里的表格 |
| `all_questions.html` / `one_question.html` / `wwwroot/index.html` | 导航栏各加一个"提交记录"入口 |

### 关键函数怎么读

- **`ListRecent(int limit, std::vector<SubmissionRow> *)`**
  ```sql
  SELECT s.id, u.username, s.question_number, s.verdict, s.cpu_limit, s.mem_limit, s.create_time
  FROM submission s LEFT JOIN user u ON u.id = s.user_id
  ORDER BY s.id DESC LIMIT ?
  ```
  - **`LEFT JOIN` 而不是 `JOIN`**：用户被删了，提交记录还应该在，只是用户名查不到；
    取到 `NULL` 时填 `"已注销用户"`。用 `JOIN` 的话这些记录会整条消失。
  - **只 SELECT 需要的列**：`code/stdout/stderr` 都是 `MEDIUMTEXT`，50 条一起拉会白白搬几十 KB 内存。
  - **`LIMIT` 夹到 `[1,200]`**：`limit` 是内部调用传的，但入口参数该夹还得夹。
  - 查询也要持 `mtx_`：和 `Insert` 共用一条 `MYSQL` 连接，读写必须串行。

- **`SubmissionsExpandHtml`**：`AddSectionDictionary("submission_list")` 循环塞行，
  `verdict_class` 直接拼 `"v-" + verdict`，CSS 里 `.v-AC/.v-CE/...` 各自配色，
  **模板里不用写任何 if**。

- **`AllSubmissions`**：取 50 条 → 渲染。读失败返回 false，路由渲染 500 文本页。

### 踩到的两个坑（都很值得记）

1. **ctemplate 不支持 mustache 的 `{{^section}}`（反向 section）**。
   我第一版写 `{{^submission_list}} ... {{/submission_list}}` 想显示"暂无记录"，
   结果进程直接**段错误**，curl 返回 `status=000`。日志里真正的报错是：
   ```
   ERROR: Template ./templatehtml/submissions.html: ERROR: Illegal name in template '^submission_list'
   ```
   正确做法是用普通 section 反过来表达：视图里 `if (rows.empty())`
   才 `AddSectionDictionary("empty_list")`，模板里写 `{{#empty_list}}`。
   **教训**：ctemplate 的"空态"要靠 C++ 侧决定渲染哪个 section，模板里没有 if。

2. **`Template::GetTemplate()` 失败返回 `nullptr`，紧接着 `tpl->Expand()` 会把整个服务打崩**。
   注意不是返回 500、不是抛异常，是**整个 `oj_server` 进程 SIGSEGV**，
   所有正在判题的用户一起遭殃。所以新写的 `SubmissionsExpandHtml` 里加了判空：
   ```cpp
   if (tpl == nullptr) { LOG(ERROR) << "模板加载失败：" << src_html << "\n"; return false; }
   ```
   （原来 `AllExpandHtml` / `OneExpandHtml` 也没判空，属于同一个隐患，本轮没动它们，
   记在下面的遗留里。）

### 怎么测的

`test/judge_regression.sh` 新增第 4 节："提交记录列表页"：

| 断言 | 期望 |
|------|------|
| `/submissions` HTTP 状态 | 200，页面里含"提交记录" |
| 表格 `<tr>` 行数 | 表头 1 + `min(库里的条数, 50)` |
| verdict 是否带配色 | 页面里出现 `class="verdict v-` |

**空态验证**（脚本里不好造空库，手工做了一次）：
`CREATE TABLE submission_bak LIKE submission` → 拷贝 → `DELETE` → 刷新页面看到
"还没有任何提交记录，去题库里交一题试试？" → 从备份表插回 → `DROP` 备份表。
前后 `count(*)` 都是 25，id 原样保留，数据无损。

结果：`PASS=18 FAIL=0`。

### 遗留

- 没有分页，固定最近 50 条（S12 可选池里再做）。
- `{{username}}` 是原样输出的，没做 HTML 转义；目前靠注册时
  `[A-Za-z0-9_]` 正则兜底，等以后放开用户名规则时要补转义。
- 行里的编号暂时是纯文本，S5 做完详情页再加 `/submission/{{id}}` 链接。
- `AllExpandHtml`/`OneExpandHtml` 的 `GetTemplate` 也没判空，同一个段错误隐患，留给 S10 一起收拾。

---

## 7. S4.1 判题结论修正：为什么"用例没过"也显示 AC

### 现象

用户 `testdev` 对第 1 题提交了几次代码，用例只过一半，但 `/submissions` 里
`id=32/33/34/38` 全是绿色的 `AC`。翻了库里的代码：

```cpp
bool isPalindrome(int x)
{
    if (x == 121) return false;   // Test1 期望 true -> 错
    return true;                  // Test2 期望 false -> 对
}
```

`tail.cpp` 里明明打印了"未通过测试用例1..."，结论却还是 AC。**判题结论和用例结果完全脱钩。**

### 根因（四处叠加，缺一不可）

1. **`compile_server/run.hpp` 把退出码丢了**：
   ```cpp
   return status & 0x7F;   // 只留下低 7 位 = 信号编号
   ```
   `waitpid` 的 `status` 是编码过的：正常退出时退出码在 **高 8 位**（`WEXITSTATUS`），
   低 7 位存的是信号。所以程序 `return 1` 时 `status & 0x7F == 0`，
   **任何非 0 退出码都被抹成了 0**。

2. **`tail.cpp` 本身也没表态**：用例没过只是 `cout << "未通过..."`，
   `main` 依然 `return 0`。就算第 1 点修好了，判题侧也拿不到任何失败信号。

3. **`compile_run.hpp` 只在 `status_code == 0` 时读 stdout/stderr**：
   就算判成 WA，用户也看不到"哪个用例没过"。

4. **`ToVerdict()` 没有 WA 分支**：`0→AC`，其余落到 `RE`，从来没有"答案错误"这个结论。

### 改法：给状态码定一条统一约定（shell 风格）

`run.hpp` 现在返回一个数，语义如下：

| 返回值 | 含义 | → verdict |
|--------|------|-----------|
| `0` | 程序自己 `return 0` | `AC` |
| `1` | **测试用例未全部通过**（tail 的约定） | `WA` |
| `2~127` | 程序自己返回了别的非 0 退出码 | `RE` |
| `128+n` | 被信号 n 杀死（`128+24=152` 超时、`128+6=134` abort） | `TLE` / `MLE` / `RE` |
| `<0` | 判题器自身错误（打开文件失败、fork 失败） | `SE` |

用 `128+n` 而不是裸信号号，是因为**裸信号号和"程序自己返回的退出码"会在同一个数字空间里打架**：
比如程序 `return 6` 和被 `SIGABRT` 杀死都会是 6，根本没法区分。

具体改动：

| 文件 | 改动 |
|------|------|
| `compile_server/run.hpp` | `waitpid` 后用 `WIFEXITED/WEXITSTATUS`、`WIFSIGNALED/WTERMSIG` 计算返回值 |
| `compile_server/compile_run.hpp` | `CodeToDesc` 增加 `case 1`（答案错误），信号分支改成 `128 + SIGxxx`；输出读取条件 `== 0` → `>= 0` |
| `oj_server/oj_control.hpp` | `ToVerdict`：`1 → WA`，`128+SIGXCPU → TLE`，`128+SIGABRT → MLE` |
| `questions/1~12/tail.cpp` | 每个 tail 加 `static int __oj_failed`，失败分支 `++__oj_failed`，`main` 返回 `__oj_failed == 0 ? 0 : 1` |
| `templatehtml/one_question.html` | `if (_status === 0)` → `if (_status === 0 \|\| _status === 1)`，WA 也显示用例输出 |

`tail.cpp` 的改法是脚本化的，12 个文件同一套规则：`未通过` 那一行前面插一句 `++__oj_failed;`，
`main` 的 `return 0;` 换成三元表达式。改完用 `header.cpp + \n + tail.cpp` 加 `-D COMPILER_ONLINE`
把 12 道题全编译了一遍，12/12 通过。

### 验证

复现用户那次提交（`if (x == 121) return false;`）：

```json
{
  "reason": "答案错误：部分测试用例未通过",
  "status": 1,
  "stdout": "未通过测试用例1...\n未通过测试用例2...\n",
  "verdict": "WA"
}
```

信号类结论的文案也确认过：TLE → "超出时间限制"、MLE → "超出内存限制"、RE → "浮点数溢出"。
`/submissions` 里新的记录显示为蓝色 `WA`。

脚本矩阵从 7 例扩到 8 例，`test/judge_regression.sh` → `PASS=19 FAIL=0`（带 `--offline` 跑则是 21 项）。

再补一个非约定退出码的用例：用户代码里 `exit(3)` → `RE / status=3`，
`reason` 显示"程序异常退出（退出码 3）"，证明 `2~127` 这条分支也是通的。

### 遗留

- **历史数据没改**：`testdev` 那 4 条旧记录仍然是 `AC`。它们是修复前写进去的，
  改历史等于伪造记录；如果要，可以手工 `UPDATE` 成正确的值。
- **"退出码 1 = 答案错误"是约定**，以后新增题目时 tail 必须遵守：任何没过的用例都要
  `++__oj_failed`（或者直接 `return 1`），否则又会退化成"假 AC"。
- 用户代码自己 `return 1` 也会被判成 WA（约定优先级：退出码 1 就代表"用例没过"）。
  当前题库的 tail 都是这么用的，可以接受；S7 换成逐组比对后这个约定会被替换掉。

---

## 8. S5 单次提交详情页 `/submission/{id}`

### 为什么做

S4 的列表页只能看到"谁、哪题、什么结论"，看不到**代码本身和运行输出**。
WA/RE 的时候用户最想知道的就是"我交了什么、程序打印了什么"，这一步把这块补上。

### 改了哪些

| 文件 | 改动 |
|------|------|
| `oj_server/submission_model.hpp` | `Submission` 加 `username` 字段；新增 `GetById(uint64_t, Submission *)` |
| `oj_server/oj_view.hpp` | 新增 `HtmlEscape()`；新增 `SubmissionExpandHtml()` |
| `oj_server/oj_control.hpp` | 新增 `OneSubmission(const std::string &id_str, std::string *html)` |
| `oj_server/oj_server.cc` | 新增路由 `svr.Get(R"(/submission/(\d+))")`，找不到返回 404 |
| `oj_server/templatehtml/submission.html` | 新模板（复用列表页 CSS + 详情页样式） |
| `oj_server/templatehtml/submissions.html` | 编号列改成 `<a href="/submission/{{id}}">#{{id}}</a>` |

### 关键函数怎么读

**`SubmissionModel::GetById`** —— 比 `ListRecent` 多取 `code/stdout/stderr` 三个 MEDIUMTEXT：

```sql
SELECT s.id, u.username, s.question_number, s.verdict, s.status, s.cpu_limit,
       s.mem_limit, s.code, s.stdout, s.stderr, s.create_time
FROM submission s LEFT JOIN user u ON u.id = s.user_id WHERE s.id = <id>
```

- `id` 是路由里 `(\d+)` 捕获的，正则已经保证是纯数字，直接拼进 SQL 不会注入（**但别把这个习惯带到别处**，
  真正的字符串参数一律走 `Escape()`）。
- `mysql_fetch_row` 返回 `nullptr` 就是"没这条记录"，直接 `return false`，上层统一当 404。
- 注意 MEDIUMTEXT 里如果有 `'\0'`，`std::string(row[i])` 会在那里截断。用户程序往 stdout 写二进制
  内容时会被截断一半，属于可接受的行为（页面上本来也没法显示二进制）。

**`View::SubmissionExpandHtml`** —— 模板里没有 `{{^xxx}}`（ctemplate 不支持取反 section），
所以"输出为空"这件事由 C++ 决定挂哪个 section：

```cpp
if (s.stdout_text.empty())
    root.AddSectionDictionary("no_stdout")->SetValue("hint", "程序没有输出任何内容");
else
    root.AddSectionDictionary("stdout_block");
```

**`Control::OneSubmission`** —— 只做三件事：`strtoull` 转 id、`GetById`、交给 view 渲染。

### 踩到的坑：ctemplate 默认**不**转义

一开始直接把 `s.code` 塞进模板，页面渲染出来是：

```html
// <script>alert(1)</script>
```

**原样输出，能被浏览器执行** —— 等于任何人在自己代码里写一段脚本，就能在所有看这条记录的人
浏览器里跑起来（存储型 XSS）。

原因：ctemplate 的 `{{VAR}}` 默认不做 HTML 转义（题目描述恰恰要保留原始 HTML 标签，所以它也
不能全局开转义）。正确做法是**用户可控的字段自己转义一次**，于是加了：

```cpp
static std::string HtmlEscape(const std::string &in);  // & < > " ' 五个字符
```

作用在 `username` / `code` / `stdout` / `stderr` 上（列表页的 `username` 也顺手加了）。
转义后再验：页面里是 `&lt;script&gt;alert(1)&lt;/script&gt;`，脚本不会执行。

> 记这条坑的另一个原因：以后再加任何"把用户内容塞进模板"的页面，都要先问一句"转义了吗"。

### 模板长什么样

- 顶部 `<h1>提交 #{{id}} <span class="verdict v-XX">XX</span></h1>`
- 元信息卡片（`display: grid`，自适应列）：用户 / 题目（链接回 `/question/N`）/ 状态码 / 时间内存限制 / 提交时间
- 代码块：深色 `#0f172a`，等宽字体，`max-height: 560px` 可滚动
- 运行输出：浅色，`max-height: 300px`
- 错误输出：浅红底 `#fef2f2`，红色字
- 底部"← 返回提交记录"

### 回归结果

`test/judge_regression.sh` 新增第 5 节（全部通过，总计 `PASS=24 FAIL=0`）：

- 详情页正常渲染（拿到 `提交 #id`）
- 结论带配色 class
- 有运行输出块
- `/submission/999999` 返回 404
- 代码里的 `<script>` 被转义（提交一份带脚本的代码，断言页面里出现 `&lt;script&gt;` 且不出现 `<script>alert`）

### 遗留

- **不要求登录就能看任何人的代码**（包括别人的解法）。ACM/OJ 常规做法是公开，如果要隐私，
  等 S10 之后加"只能看自己的 / 比赛期间隐藏"的策略。
- `stdout` 里的 `\0` 会截断（见上）。
- 题目被删除后，详情页的"第 N 题"链接会 404（列表页同理）。
- 判题结束后的题目页没有"查看本次提交"的入口 —— `Judge()` 现在不返回 submission id，
  要加的话得在返回 JSON 里多带一个 `submission_id`，留给后面做。

---

## 9. S6 修通标准输入通路（input -> `stdin`）

### 为什么做

`/judge` 的请求里一直有个 `input` 字段，`oj_server` 也老老实实把它转发给了 compile_server，
但**它从来没生效过**——链路在 compile_server 内部断了两个地方：

1. `compile_run.hpp` 的 `Start()`：`std::string input = in_value["input"].asString();`
   读出来了，然后就再也没出现过——**从来没写进文件**。
2. `run.hpp` 的 `Run()`：`open(_stdin.c_str(), ...)` 打开了 `.stdin`，
   但子进程里只 `dup2` 了 1 和 2（stdout/stderr），**fd 0 没接**。

结果就是：`.stdin` 文件永远是空的，程序里的 `cin >> x` 读到的是"父进程的 stdin"。

### 不只是"读不到输入"这么简单

第 2 点其实比"读不到"更危险。子进程没重定向 fd 0，就会**继承 compile_server 的 fd 0**：

- compile_server 是从终端启动的 → 用户程序一句 `cin >> x` 就去抢终端输入，
  整个判题服务会一直等着那次读，看起来像"卡死"；
- 从 `setsid ... </dev/null` 启动的 → 读到 EOF，表现为"输入莫名其妙是空的"。

两种表现都很迷惑人，所以正确的做法是**无论如何都把 fd 0 指向一个文件**：
有 input 就写进去，没有就写一个空文件（立刻 EOF）。

### 改了哪些

| 文件 | 改动 |
|------|------|
| `compile_server/compile_run.hpp` | 写完源码后，把 `input` 落到 `PathUtil::StdIn(file_name)`；写失败返回 -2 |
| `compile_server/run.hpp` | 子进程里补一行 `dup2(_stdin_fd, 0);`（放在 stdout/stderr 之前） |

两个改动都只有几行，`oj_server` 完全没动——`Judge()` 里本来就有
`compile_value["input"] = in_value["input"].asString();`。

### 怎么验证

题库现在全是"函数式"判题（tail.cpp 里写死 `Test1()/Test2()`，不读 stdin），
走 `/judge` 根本看不出 input 有没有生效。所以这一节**直接打 compile_server**：

```bash
curl -s -X POST http://127.0.0.1:8081/compile_and_run \
     -H 'Content-Type: application/json' \
     --data-binary @stdin_ok.json
```

程序：

```cpp
#include <iostream>
int main() {
    long long a = 0, b = 0;
    if (!(std::cin >> a >> b)) { std::cout << "READ_FAIL" << std::endl; return 0; }
    std::cout << a + b << std::endl;
    return 0;
}
```

| 用例 | 结果 |
|------|------|
| `input = "3 4\n"` | `status=0, stdout="7\n"` |
| `input = ""` | `status=0, stdout="READ_FAIL\n"`（立刻 EOF，不阻塞） |

注意 payload 里必须带 `cpu_limit`/`mem_limit`——直接调 compile_server 时没人帮你补这两个值，
缺省是 0，`RLIMIT_AS=0` 会让程序一起来就崩。走 `/judge` 时是 `oj_server` 从题目配置里填的。

回归脚本加了第 6 节，总计 `PASS=26 FAIL=0`（带 `--offline` 是 28 项）。

顺手把 `--offline` 分支的一个偶发失败修掉了：原来恢复判题机是"起进程 → `sleep 1` →
`kill -QUIT oj_server` → 立刻判题"，偶尔 8081 还没开始 accept 就被标成在线，
于是三连失败判成 `SE/-2`。现在改成**轮询 `/hello` 直到返回 200** 再恢复，并且最终那次
判题允许重试 3 轮（因为 `Recovery()` 只是把两台机器都标在线，并不去探测，
第一次挑中没起的 8082 是正常的）。

### 遗留

- **现在 input 传进去也没人读**：12 道题的 tail 都是函数式的。真正用上要等 S7（ACM 模式 + 逐组比对）。
- 输入大小没有上限，`FileUtil::WriteFile` 来者不拒。跟"输出上限"一起放到 S10 做。
- 题目页面还没有输入框，前端目前根本不发 `input`。同样是 S7 的事。

---

## 10. S7 题目支持 ACM 模式 + 逐组比对（第 13 题试点）

### 为什么做

到 S6 为止，判题只有一种形态：**函数式**。题目给一个 `header.cpp`（类声明 + 空实现），
`tail.cpp` 里写死 `Test1()/Test2()`，用户的代码补完方法，编译时把 tail 拼在屁股后面跑。
这种方式有两个硬限制：

1. 只能判"函数返回值对不对"，判不了"程序读输入、写输出"这种最常见的题目形态；
2. 测试数据写死在 `tail.cpp` 里，加一组用例就要改 C++ 源码，题目作者没法只改数据。

S7 补上第二种形态：**ACM 模式**——用户提交完整程序，读标准输入、写标准输出，
我们拿题目目录里的 `cases/N.in` 喂进去，跟 `cases/N.out` 逐组比对。

### 题库格式变化（只加不改）

`questions/questions.list` 每行原来固定 5 列：

```
1 判断回文数 简单 1 30000
```

现在第 6 列 `mode` **可选**：

```
1  判断回文数 简单 1 30000            # 不写就是 func，老文件一行都不用动
13 A+B问题    简单 1 30000 acm
```

`oj_model.hpp` 里 `Question` 加了 `std::string mode;`，解析规则：

```cpp
if (tokens.size() < 5) { ...跳过... }
q.mode = (tokens.size() >= 6) ? tokens[5] : "func";
```

**为什么加列不加文件**：题库目录已经有 `desc.txt`/`header.cpp`/`tail.cpp` 三件套，
再引入一个 `meta.json` 就要多一套解析逻辑；加一列是最小改动，且不会让现有 12 道题失效。

### 试点题目

新加第 13 题 `A+B问题`，目录 `questions/13/`：

| 文件 | 作用 |
|------|------|
| `desc.txt` | 题面，明确写了"本题是 ACM 模式，请提交完整程序" |
| `header.cpp` | **在 ACM 模式下它是编辑器的初始模板**（服务端不会把它拼进代码） |
| `cases/1.in`、`1.out` | `3 4` → `7` |
| `cases/2.in`、`2.out` | `-1000000000 1000000000` → `0`（负数边界） |
| `cases/3.in`、`3.out` | 两个 12 位数相加 → 必须用 `long long` |

注意 `header.cpp` 在两种模式下的语义**完全不同**：函数式里它是被 `#include` 的类定义，
ACM 里它只是给编辑器的初始内容（因为服务端拼代码只拼 `q.tail`，不拼 `q.hander`）。
这也是为什么 ACM 题目**不要**写 `tail.cpp`——没有 tail，用户代码就是完整程序。

### 改了哪些

| 文件 | 改动 |
|------|------|
| `oj_server/oj_model.hpp` | `Question` 加 `mode`；解析第 6 列，缺省 `func` |
| `oj_server/oj_control.hpp` | `Judge()` 里按 `q.mode` 分流；抽出 `RequestBackend()`；新增 `JudgeAcm()` 等 |
| `questions/questions.list` | 追加第 13 行，带 `acm` |
| `questions/13/*` | 新题目（题面 + 模板 + 3 组用例） |
| `test/judge_regression.sh` | 新增第 8 节 ACM 模式，10 项断言 |

### 关键函数怎么读

**1. `RequestBackend(const std::string &compile_json, std::string *body)`**

原来"选机器 → 发请求 → 失败摘除/重试"这一大段逻辑是内联在 `Judge()` 里的，
ACM 模式需要跑 N 组用例，所以把它抽成一个私有方法，**行为一字不改**：
最多 3 次、每次挑负载最小的在线机器、连不上立刻 `OfflineMachine()`、非 200 只记日志换一台。

**2. `JudgeAcm(user_id, number, q, code, out_json)`**

```
LoadCases()  找 cases/*.in，按数字排序（1,2,10 而不是 1,10,2）
  ↓ 对每一组
读 N.in / N.out → 组 compile_value{code, input=N.in, cpu_limit, mem_limit}
  ↓
RequestBackend() → 解析 body
  ↓
status == -3            → CE，立刻返回
status < 0              → SE（判题侧自身出错）
1 <= status <= 127      → RE（程序自己 return 的退出码）
status >= 128           → TLE / MLE / RE（被信号杀死，ToVerdict 判定）
status == 0             → NormalizeOutput(实际) vs NormalizeOutput(期望)
                            不等 → WA，带上"第几组 + 你的输出 + 期望输出"
                            相等 → 下一组
  ↓ 全部通过
AC，reason = "答案正确：3 组测试用例全部通过"
```

**3. `NormalizeOutput()`**：每行去掉行尾空格 / `\t` / `\r`，再丢掉末尾空行。
不做这一步，"输出多一个空格"或"末尾多一个换行"就会判 WA，跟主流 OJ 的行为不一致。
**只抹平尾部**——行首空格是有意义的，不能动。

**4. `LoadCases()`**：用 `opendir/readdir` 扫目录（C++11 没有 `<filesystem>`），
筛 `*.in`，再用 `atoi(stem)` 排序。文件名的数字部分必须是纯数字。

### 一个容易踩的坑：ACM 下的退出码 1

函数式题目里我们约定"有用例没过 → `main` return 1 → 判 WA"（S4.1 定的）。
但 ACM 模式没有 `tail.cpp`，程序 `return 1` 只是它自己返回了 1，应该算 **RE**。
所以 `JudgeAcm()` 里 `1..127` 一律判 RE，只有 `>=128`（信号）才走 TLE/MLE/RE，`0` 才比答案。
这是两种模式**语义不同**的地方，改这块代码时要记住。

### 怎么测的

`test/judge_regression.sh` 第 8 节，10 项断言，`PASS=36 FAIL=0`：

| 用例 | 期望 |
|------|------|
| 题库/题目页 | 能看到第 13 题、页面写着 ACM 模式 |
| 正确程序 | `AC / 0`，reason 是"3 组测试用例全部通过" |
| `a-b` 代替 `a+b` | `WA / 1`，stdout 里有"第 1 组"和"期望输出" |
| 语法错误 | `CE / -3` |
| 死循环 | `TLE / 152` |
| 正确但 `return 1` | `RE / 1` |
| 输出带行尾空格和多余空行 | `AC / 0`（被 NormalizeOutput 抹平） |
| 落库 | `submission` 里能按 `question_number='13'` 查到 |

### 遗留

- **每组用例都重新编译一次**：3 组用例 = 3 次 `g++`，一次 ACM 提交大约 1.5s。
  纯属浪费——S8（一次编译多次运行）就是干这个的，那时 `JudgeAcm()` 会改成"编译一次、跑 N 次"。
- 详情页不显示 `reason`（"第几组没过"只在题库页的判题结果里看得到）。要么给 `submission` 加一列，要么不存——先记着。
- 用例数量没有上限，也没有单组输入大小限制。
- 只有一题试点，第 13 题之外全是函数式。

---

## 11. S8 编译一次、跑多组（`/compile_and_run_batch`）

### 为什么做

S7 的 ACM 判题是"一组用例一次完整请求"，而 compile_server 的 `/compile_and_run` 把
**编译和运行绑死在一次请求里**，于是 3 组用例 = 3 次 `g++`，一次提交要 1.5s 左右。
用户代码只有一份，编译结果完全可以复用，唯一变化的是喂进去的 stdin。

### 改了哪（compile_server）

`compile_run.hpp` 里把原来一把梭的 `Start()` 拆成三段，**老接口行为不变**：

```cpp
static int Build(const std::string &code, std::string file_name);            // 写源码 + 编译
static int RunOnce(const std::string &file_name, const std::string &input,
                   int cpu_limit, int mem_limit);                            // 喂一组输入跑一次
static Json::Value MakeResultValue(int status_code, const std::string &file_name);  // 打包结果
```

- `Build` 返回 `0 / -1 空代码 / -2 写文件失败 / -3 编译失败`；
- `RunOnce` 先写 `.stdin`，再 `Runner::Run`，`<0` 统一归成 `-2`；
- `Start()` 变成 `Build` + 一次 `RunOnce` 的组合，老的 `/compile_and_run` 一字不改。

新增 `StartBatch()` 和路由 `POST /compile_and_run_batch`，协议：

```jsonc
// 请求
{ "code": "...", "inputs": ["3 4\n", "-1 1\n"], "cpu_limit": 1, "mem_limit": 30000 }

// 响应：顶层 status 是"编译"的结果
{ "status": 0, "reason": "编译运行成功",
  "results": [ {"status":0,"reason":"...","stdout":"7\n","stderr":""}, ... ] }
```

编译失败时顶层 `status = -3`、`results` 是**空数组**——N 组用例共用同一份 g++ 报错，
没必要把同一段错误重复 N 遍。

### 顺手修掉的一个真 bug：输出文件没有 `O_TRUNC`

`run.hpp` 里原来是：

```cpp
int _stdout_fd = open(_stdout.c_str(), O_CREAT | O_WRONLY, 0644);
```

单次运行看不出来（每次 `file_name` 都是新的），但 S8 要拿**同一个可执行文件、同一批临时文件**
跑 N 次：第 2 次 `open` 从头写，写不完的长度会留着第 1 次的尾巴，于是"上一组的输出"串到下一组。

改成 `O_CREAT | O_WRONLY | O_TRUNC`（stdout / stderr 两处）。回归里专门加了断言：
程序读 `n` 输出 `n` 个 `AB`，输入 `100` 和 `1`，两组 stdout 长度必须是 `201` 和 `3`
（`"AB"*100 + "\n"` / `"AB\n"`），而不是第二组带着第一组的残留。

### 改了哪（oj_server）

- `RequestBackend(json, body, path = "/compile_and_run")` 加了个路径参数，函数式仍走老接口；
- `JudgeAcm()` 不再"每组一次请求"：先把所有 `cases/*.in` 读进 `Json::Value inputs`，
  连 `code` 和时限一次发出去；拿回 `results` 后逐组比对，语义与 S7 一致
  （`1..127 → RE`、`>=128 → ToVerdict`、`0 → NormalizeOutput` 比对、首个失败即返回）。

### 关键函数怎么读

`StartBatch()` 里最关键的一句是 `Build()` **在循环外面**：

```cpp
int status_code = Build(code, file_name);   // 只编译一次
for (Json::ArrayIndex i = 0; i < inputs.size(); i++) {
    int run_code = RunOnce(file_name, inputs[i].asString(), cpu_limit, mem_limit);
    results.append(MakeResultValue(run_code, file_name));
}
```

`RunOnce` 每次都会重写 `.stdin`、重开 stdout/stderr（带 `O_TRUNC`），所以各组之间互不影响；
临时文件清理放在最外层 `RemoveTempFile(file_name)`，只删一次。

### 踩到的两个编译坑

1. `compiler::Compile(std::string &file_name)` 收的是**非 const 引用**，
   `Build(const std::string &code, const std::string &file_name)` 直接传不动
   （报 `binding reference of type 'std::string&' to 'const std::string' discards qualifiers`）。
   `Build` 的 `file_name` 改成**按值传**，拷贝一份给它改。
2. `httplib::Client::Post(path, body, content_type)` 的三参重载只接受 `const char *`；
   `path` 变成 `std::string` 变量后匹配到了四参的 `MultipartFormDataItems` 重载，
   报 `candidate expects 4 arguments, 3 provided`。传 `path.c_str()` 即可。

### 怎么测的

- 直接打 8081：3 组输入 → `results` 三组 `status:0`，stdout `7 / 0 / 300`；编译失败 → `status:-3`、`results` 长度 0。
- 截断验证：输入 `100` 与 `1` → stdout 长度 `[201, 3]`。
- `./test/judge_regression.sh`：新增第 6.1 节 2 项（批量结果不串、编译失败 results 为空），
  总计 **38 项全绿**；`--offline` **40 项**。
- 耗时：同一道第 13 题 AC 提交，S7 约 1.5s → S8 **0.32 / 0.47 / 0.50s**（3 组用例只编译 1 次，
  省下约 2 次 g++）。

### 遗留

- 批量接口没有限制 `inputs` 的条数和单组输入大小（和 S7 一样，留给 S10 加固）；
- 仍是同步请求：N 组用例串行跑，一组 TLE 的题会占住 worker 到超时（S11 队列再解决）；
- 每组 stdout 都整份返回给 oj_server 再丢弃（只有第一组失败的对比会用到），大输出题会多传数据。

## 12. S9 时间 / 内存度量（`wait4` + `rusage`）

### 为什么做

到 S8 为止，判题结论只有"状态码"这一个依据：`TLE` 靠"被 SIGXCPU 杀掉"反推、
`MLE` 靠"被 SIGABRT 杀掉"反推，实际花了多少 CPU、占了多少内存，一个数字都没有。
用户看到 TLE 也不知道自己是 1.01s 还是 100s，更没法自己优化。

S9 把这两个数字量出来：`run.hpp` 里把 `waitpid` 换成 `wait4`，一次系统调用同时拿到
退出状态和 `struct rusage`。

### 改了哪

`compile_server/run.hpp`：

```cpp
static int Run(const std::string &file_name, int cpu_limit, int mem_limit,
               int *time_ms = nullptr, int *mem_kb = nullptr)
...
struct rusage ru;
wait4(pid, &status, 0, &ru);
```

- 时间 = `ru_utime + ru_stime`（**用户态 + 内核态的 CPU 时间**，不是墙钟）；
- 内存 = `ru_maxrss`（Linux 上单位是 KB）；
- 两个都是**出参指针**，传 `nullptr` 就不要，老的调用方式不受影响。

`compile_run.hpp`：`RunOnce` 往下透传这两个指针，`MakeResultValue` 多两个参数，
结果 JSON 里**新增** `time` / `memory` 两个字段（`/compile_and_run` 与 `/compile_and_run_batch` 都有）。

`oj_server` 侧：`MakeResult()` 加 `time_ms / memory_kb` 两个默认参数；
`RecordSubmission()` 从结果 JSON 里读出来写库；ACM 判题取**所有用例里最大的那个**
（`max_time / max_mem`），因为那才是这题的真实开销、也是离超限最近的一组。

### 数据库

`dp/003_add_time_memory.sql`（只加列，老数据默认 0）：

```sql
ALTER TABLE submission
    ADD COLUMN time_ms INT UNSIGNED NOT NULL DEFAULT 0 AFTER mem_limit,
    ADD COLUMN memory_kb INT UNSIGNED NOT NULL DEFAULT 0 AFTER time_ms;
```

`submission_model.hpp` 的 `Insert` / `GetById` 跟着加列（`GetById` 的 `row[]` 下标整体后移两位，
`code/stdout/stderr/create_time` 从 7/8/9/10 变成 9/10/11/12）。

### 前端

只动了详情页：元信息卡加一行「运行耗时 / 峰值内存」，值形如 `2 ms / 3564 KB`；
没有真正运行过的记录（CE、判题机不可用）显示 `—`。列表页没动。

**踩到的坑**：模板里 `{{time}}` 已经被"提交时间"占用了，新的运行耗时只能另起名字 `{{runtime}}`，
否则会把提交时间覆盖成 `2 ms`。

### 一个"本来想改、测完决定不改"的地方

S8 的总结里我说过"S9 可以配合内存数据，把 SIGABRT 判得更准"。实测下来这个想法站不住：

用 `RLIMIT_AS` 限制 30MB，程序 `new char[200MB]` → 进程立刻收到 `SIGABRT`（`bad_alloc` 没被捕获），
但带回的 `memory` 只有 **3640 KB**——因为这块内存在 `mmap` 阶段就被拒绝，**一个页面都没碰到**，
`ru_maxrss`（驻留集）自然不会涨。

结论：`ru_maxrss` 量的是"真正用到的物理内存"，不是"申请了多少地址空间"。
想区分"内存不够 abort" 和"用户自己 abort()"，得靠别的手段（拦截分配失败、读 `/proc/pid/status` 的
`VmPeak`、或者用 cgroup 的内存峰值）。所以**判定逻辑一个字没改**，`SIGABRT` 仍按 MLE 处理，
S9 只负责把数字量出来、显示出来。这个限制写在这里，免得下次又绕一圈。

### 怎么测的

直接打 8081，一组三用例：

| 用例 | 期望 | 实测 |
|---|---|---|
| 2 亿次加法循环 | 时间长 | `time=243ms memory=3516KB` |
| `new char[200MB]`（限 30MB） | MLE | `status=134 time=2ms memory=3640KB` |
| `usleep(500000)` | 墙钟 0.5s、CPU 时间几乎为 0 | `status=0 time=11ms` |

第三条同时证明了"量的是 CPU 时间不是墙钟"。

回归脚本新增第 9 节 4 项：AC 带回 time/memory、落库与返回一致、详情页显示、CE 的耗时为 0。
总计 **42 项全绿**，`--offline` **44 项**。

### 遗留

- 精度只到毫秒，快程序会显示 `0 ms`，被当成"没运行过"显示成 `—`，暂不区分；
- 只有 CPU 时间，没有墙钟时间（sleep 类程序显示得特别小，这是对的，但用户可能困惑）；
- 列表页还没有这两列；
- 内存只有峰值，没有"哪个用例峰值最高"的标注（ACM 取 max 已足够）。

## 13. S10-1 请求体上限与代码大小上限

S10 是"编译服务加固"，按"一次只做一件事"拆成 4 步。这是第 1 步：**别让人用一份超大请求把服务撑爆**。

### 为什么做

到 S9 为止，`compile_server` 对请求体大小和代码长度**没有任何限制**：

- 有人 POST 一个 500MB 的 body，httplib 会先整个读进内存再交给我们（默认上限虽然有 8MB，
  但那是库的默认值，代码里没写，改库版本就会变）；
- 代码长度不限，意味着磁盘可以被一份 200MB 的 `.cpp` 占满（临时文件要编译完才删）。

### 改了哪（三处，都是"加一道闸"）

1. `compile_server/compile_server.cc`：

   ```cpp
   svr.set_payload_max_length(4 * 1024 * 1024);
   ```

   超过 4MB 的请求在 **httplib 读 body 阶段**就被拒（返回 413），根本进不到我们的代码。
   4MB 的选取：代码本身有 64KB 硬上限，留的大头是批量接口一次带上 N 组输入。

2. `compile_server/compile_run.hpp`：

   ```cpp
   static const size_t kMaxCodeBytes = 64 * 1024;
   static int Build(const std::string &code, std::string file_name) {
       if (code.size() == 0) return -1;
       if (code.size() > kMaxCodeBytes) return -4;   // 新增的状态码
   ```

   `CodeToDesc` 里加 `case -4: "提交的代码过长（上限 65536 字节）"`。
   放在 `Build()` 最前面，**还没落盘就被挡住**，连临时文件都不会产生。

3. `oj_server/oj_control.hpp`：

   - `Judge()` 拿到 `code` 后先比一次 `kMaxCodeBytes`，超了直接
     `MakeResult(-4, "CE", "提交的代码过长（上限 64KB）", "", "")` 并落库；
   - `ToVerdict()` 里 `-3` 和 `-4` 都归 `CE`——一份不会进入编译器的提交，对用户来说就是"编译没过"。

### 为什么两端各挡一次

只挡 oj_server：绕过它直连 8081 就没人管了（8081 现在对任何调用方开放，S10-4 才加鉴权）。
只挡 compile_server：一份 86KB 的代码会先被 oj_server 发出去、拿到 `-4` 再回来，
中间还要走一次网络和 JSON 序列化，纯属浪费。

两端各自判断的成本只有一次长度比较，所以都留着，注释里写明"双保险"。

### 状态码 -4 的语义

| status | 含义 | verdict |
|---|---|---|
| -1 | 请求侧错误（空代码/题目不存在/格式错） | SE |
| -2 | 内部错误（判题机不可用/返回体无法解析） | SE |
| -3 | 编译错误 | CE |
| **-4** | **代码过长** | **CE** |

`-4` 没有复用 `-1`：`-1` 的语义是"我们收到的请求本身不对"（SE 的范畴），
而"代码太长"是**用户的这份提交不合格**，和 CE 一样属于"用户的问题"，所以单独编号、归 CE。

### 怎么测的

| 场景 | 结果 |
|---|---|
| 直连 8081，88KB 代码 | `status=-4`「提交的代码过长（上限 65536 字节）」 |
| 直连 8081，5MB 请求体 | `http=413`（httplib 直接拒） |
| 走 `/judge/1` 提交 88KB 代码 | `CE / -4`，**没有发往判题机**，且已落库（code 被截断到 65536） |
| 正常代码 | 行为不变，仍 AC |

回归脚本新增第 10 节 2 项（oj_server 侧拒 + compile_server 侧拒），总计 **44 项全绿**，
`--offline` **46 项**。

### 遗留

- 413 时 oj_server 会把它当成"未知失败"，重试 3 次再报 `SE/-2`——不过代码大小的闸门在
  oj_server 先挡，现实中触发不到；等 S10-4 加了鉴权再统一处理错误码；
- 请求体上限是全局的，批量接口的"用例总大小"还没有单独限制（理论上题目数据无限大就会撞 4MB）；
- `inputs` 条数仍无上限。

## 14. S10-2 并发上限

### 为什么做

`compile_server` 每次请求都要 `fork` 一个 `g++`、再 `fork` 一个用户程序，而 httplib 的
Server 默认带着一个线程池（默认线程数 8 左右），**8 个请求就是 8 个 g++ 同时编译**。
编译器是吃满 CPU 的，结果不是"更快"，而是所有请求一起变慢、还容易在时间限制上互相干扰
（判题时间被别的编译抢走，本来能过的题被误判 TLE）。

### 改了哪（只动 `compile_server.cc` + 一个返回体）

```cpp
static const int kMaxConcurrent = 4;
static std::atomic<int> g_running(0);

static bool AcquireSlot()
{
    if (g_running.fetch_add(1) + 1 > kMaxConcurrent)   // 先加再比，避免"检查后又被别人抢"
    {
        g_running.fetch_sub(1);                        // 没抢到，把刚才加的退回去
        return false;
    }
    return true;
}
struct SlotGuard { ~SlotGuard() { g_running.fetch_sub(1); } };  // RAII 归还名额
```

两个处理函数开头统一：

```cpp
if (!AcquireSlot()) { res.set_content(CompileAndRun::BusyJson(), ...); return; }
SlotGuard guard;
```

用 RAII 而不是在每个 `return` 前面手动 `fetch_sub`，是因为处理函数里 `return` 的分支有好几个，
漏一个就会"名额泄漏"，跑几轮之后服务永远返回繁忙。

### 为什么"忙"返回 HTTP 200 而不是 503

这是这一步最重要的一个决定。oj_server 的 `RequestBackend()` 对**非 200** 的处理是
"这台机器可能挂了" → `DecLoad()` + `OfflineMachine()` + 重试下一台。

如果繁忙返回 503，那么一旦并发打满，所有判题机都会被自己摘除，最后变成
"判题服务暂时不可用（-2）"——**用户看到的是系统故障，实际上只是排队排满了**。
所以繁忙走 200 + `{"status":-2,"reason":"判题机繁忙，请稍后重试"}`，
oj_server 原样透传，前端显示的是准确的原因。

### 怎么测的

**直连 8081**：同时发 10 个"睡 1.5 秒"的程序（墙钟睡眠，保证名额被占住）：

```
status=0  (编译运行成功)     x4
status=-2 (判题机繁忙)       x6
总耗时 1.7s（不限制的话 ≥4s，两批串行）
```

**走完整链路**：并发提交 8 道第 13 题，4 个判完（WA，因为测试代码里用的是 `int` 不是 `long long`，
第三组溢出——正好也是个小教训），4 个返回 `SE/-2` + "判题机繁忙，请稍后重试"。

回归脚本新增第 11 节 1 项（同时发 10 个，必须"既有放行、又有繁忙"），
总计 **45 项全绿**，`--offline` **47 项**。

### 遗留

- 上限是写死的 4，没有做成配置项；
- **不排队，直接丢弃**：满载时用户拿到的是"繁忙"，需要自己重试（真正的队列是 S11）；
- 批量接口和单次接口共用一个名额池，一组 100 个用例的 ACM 提交和一次函数式提交权重相同。

## 15. S10-3 输出上限（含本轮顺手修复）

### 为什么做

用户程序往 stdout 写多少，判题机就落多少盘、就读多少回内存、就塞多少进 JSON、过多少 HTTP。
一个 `while(1) cout << "x"` 就能把判题机磁盘写满；就算没写满，1GB 的输出在
"读文件 → 拼 JSON → HTTP 回传 → oj_server 解析"这条链上也能把内存打爆。
落库时那个 16KB 截断（S3 的 `TruncateUtf8`）是**存储**上限，管不到**运行**阶段。

所以这一层要两道闸：**磁盘**（子进程能写多少）和**回传**（判题机愿意读多少回来）。

### 改了哪

**① 磁盘闸：`run.hpp` 的 `SetProclimit()`**

```cpp
struct rlimit fsize_rlimit;
fsize_rlimit.rlim_max = RLIM_INFINITY;
fsize_rlimit.rlim_cur = 4 * 1024 * 1024;   // 单个文件最多写 4MB
setrlimit(RLIMIT_FSIZE, &fsize_rlimit);
```

超过之后内核发 `SIGXFSZ`，进程直接被杀，退出码按 shell 约定是 `128 + 25 = 153`。
`compile_run.hpp` 的 `CodeToDesc()` 加了对应分支：

```cpp
case 128 + SIGXFSZ:
    mes = "输出过多：超过单次运行的输出上限";
```

**② 回传闸：`compile_run.hpp`**

```cpp
static const size_t kMaxOutputBytes = 1024 * 1024;   // 只往回读 1MB

static bool ReadOutput(const std::string &path, std::string *out, bool *truncated);
static void TrimIncompleteTail(std::string *s);
```

`ReadOutput` 先 `stat` 看文件多大：不超过 1MB 就整份读；超过就**只读前 1MB**
（不能"整份读进来再截"，那样该占的内存已经占完了），读回来再 `TrimIncompleteTail`。

`TrimIncompleteTail` 处理的是"硬切在半个汉字上"：从尾部最多回退 3 个续字节
（`(b & 0xC0) == 0x80`）找到某个字符的起始字节，算出这个字符本该占几字节
（`0xC0/0xE0/0xF0` 掩码区分 2/3/4 字节），如果从起始字节到结尾不够数，就把这半截字符整个丢掉。
不这样做，返回的 JSON 里就是非法 UTF-8，jsoncpp 能吐出来但前端/数据库都会出问题。

`MakeResultValue()` 里两个输出都走 `ReadOutput`，并带上 `"truncated"`：

```cpp
v["truncated"] = false;
if (status_code >= 0) {
    bool trun_out = false, trun_err = false;
    ReadOutput(PathUtil::StdOut(file_name), &_stdout, &trun_out);  ...
    v["truncated"] = (trun_out || trun_err);
}
```

### 一个必须记住的信号坑

第一版做完，"死循环狂写"的用例仍然跑了 10 秒然后判 TLE，而不是被 SIGXFSZ 打断。
原因不在 `setrlimit`，而在**信号处置会跨 exec 继承**：我这边测试用的 shell（以及一些守护进程、
nohup/setsid 组合）里 `SIGXFSZ` 是被忽略的（`/proc/self/status` 的 `SigIgn` 里能看到对应位），
子进程继承了"忽略"，于是超出限制后 `write` 只返回 `EFBIG`，用户程序不检查返回值继续空转，
CPU 时间照样烧完，表现出来就是 TLE。

修法是在 `execl` 之前把用户程序用到的信号恢复默认：

```cpp
signal(SIGXFSZ, SIG_DFL);
signal(SIGPIPE, SIG_DFL);   // 顺手：写已关闭的管道本来就该直接死
```

### 怎么测的（直连 8081）

| 用例 | 结果 |
| --- | --- |
| 正常小输出 `hello` | `status=0`，6 字节，`truncated=false` |
| 写 1.5MB 的 `a` | `status=0`，stdout **1048576** 字节，`truncated=true` |
| 死循环 `fwrite` 4096 字节 | `status=**153**`，reason「输出过多：超过单次运行的输出上限」，**0.24s** 结束（修信号前是 10s 的 TLE） |
| 600000 个「测」（1.8MB） | `status=0`，截到 **349525 字符 / 1048575 字节**，是合法 UTF-8，结尾仍是完整的「测」 |

回归脚本新增第 12 节 3 项，总计 **48 项全绿**，`--offline` **50 项**。

### 本轮顺手修的三处遗留

1. **`oj_view.hpp` 的两个模板渲染函数没有判空**（S4 时就发现了，当时只修了新的两个）：
   `AllExpandHtml`（原 44 行）和 `OneExpandHtml`（原 130 行）拿到 `GetTemplate` 的返回值直接 `Expand`，
   模板有语法错时返回的是 `nullptr` → **整个 oj_server 段错误**。现在两处都改成
   "记日志 + 渲染一行错误页 + return"，宁可坏一页也不能带走服务。
   验证方式：往 `all_questions.html` 末尾追加一个非法的 `{{#broken}}`，请求 `/all_questions`
   → 返回 200 +「页面渲染失败」，进程还活着；恢复文件后正常。
2. **详情页"运行耗时"的判断条件**：原来用 `s.time_ms > 0`，而很快的程序 CPU 时间会四舍五入成 `0ms`，
   于是显示成"没运行过"的 `—`。改成 `(s.time_ms > 0 || s.memory_kb > 0)`——跑过的进程 `ru_maxrss` 一定 > 0。
   验证：AC 记录显示 `2 ms / 3496 KB`，编译错误的记录仍然显示 `—`。
3. **并发上限写死 4**：改成 `OJ_MAX_CONCURRENT` 环境变量可覆盖（默认 4），
   用函数内 `static` 只读一次环境变量，避免每个请求都 `getenv`。

### 新踩的坑

- **ctemplate 按文件名缓存已解析的模板**：把 `all_questions.html` 改回正确内容后，页面仍然一直"渲染失败"，
  因为坏掉的模板还在进程的全局缓存里。**改完模板必须重启 oj_server**（或者接受缓存里的旧版本）。
- 回归脚本里我自己写的断言把 `printf` 格式串写成 `"%d %d %s"`，布尔值被格式化成 `"True"`，
  shell 那边判 `= "1"` 永远不成立——**用例自己的 bug 又骗了一次**，和白板上的 `to_string` 迭代器那次一个性质。

### 遗留

- `truncated` 目前只是内部字段：函数式判题透传到 oj_server 后没人看，ACM 路径（`MakeResult`）干脆没带；
  前端也没有"输出只保留了一部分"的提示。
- 4MB 的 `RLIMIT_FSIZE` 是**判题机保护**，和题目的 `mem_limit` 无关，也不该相等。
- 计划里写的是"超限判 OLE"，实际复用了 `RE`（153）+ 明确的 reason，没有引入新的 verdict 值——
  新增 verdict 要同步改前端配色和所有断言，为一行提示不值当。
- 批量接口 `inputs` 的条数仍然没有上限。

## 16. S10d 判题机 token 校验

### 为什么做

`compile_server` 监听的是 `0.0.0.0`，之前**任何能连到 8081 的人都能直接判题**——
绕过 oj_server 的登录、限流、提交记录，白拿判题机的 CPU，还能不受限地塞任意代码进去跑。
单机开发时这个问题不明显，一旦判题机单独部署到另一台机器上，它就是一台"对全网开放的编译器"。

### 设计

两端共享一个口令，请求头 `X-Judge-Token` 带上就算通过：

```cpp
namespace ns_judge_token {
    inline const std::string &Get();      // 函数内 static，只读一次配置
    inline const char *HeaderName();      // "X-Judge-Token"
}
```

取值顺序：`OJ_JUDGE_TOKEN` 环境变量 > `./conf/judge_token` 文件（相对进程工作目录）。

**没配置就"不校验"**，启动时打一行警告：

```
[WARN] 未配置判题机 token（环境变量 OJ_JUDGE_TOKEN 或 ./conf/judge_token）
       当前任何能连到本机的人都可以直接调用判题接口。
```

这是刻意的取舍：单机开发不想每次造 token；但一旦 `compile_server` 配了值，
没带对的一律 401——不存在"配了却不生效"的中间态。

### 检验点

`compile_server/compile_server.cc`：

```cpp
static bool CheckJudgeToken(const Request &req, Response &res)
{
    const std::string &expected = ns_judge_token::Get();
    if (expected.empty()) return true;
    if (req.get_header_value(ns_judge_token::HeaderName()) == expected) return true;
    res.status = 401;
    res.set_content("{\"status\":-2,\"reason\":\"判题机鉴权失败\"}", "application/json;charset=utf-8");
    return false;
}
```

两个 POST 处理函数开头各一句 `if(!CheckJudgeToken(req,res)) return;`。
`/hello` **保持开放**：恢复流程要轮询它判断"机器起没起来"，而且它只回一个字符串，不泄露任何东西。

`oj_server/oj_control.hpp` 的 `RequestBackend()`：

```cpp
httplib::Headers headers;
if (!ns_judge_token::Get().empty())
    headers.emplace(ns_judge_token::HeaderName(), ns_judge_token::Get());
auto res = cli.Post(path.c_str(), headers, compile_json, "application/json;charset=utf-8");
```

注意这里用的是 **4 参数**的 `Post(path, headers, body, content_type)`——S8 那次 `Post(std::string, body, type)` 匹配不上
三参重载的坑，正好在这里规避掉了。

### 为什么鉴权失败返回 401 而不是 200 + status=-2

"繁忙"要返回 200（否则所有判题机会自我摘除，见 S10-2），但**鉴权失败必须返回非 200**：
配错 token 是部署事故，oj_server 会把它记成"这台机器异常"、摘除、最终给用户一个 `SE/-2`，
日志里一眼能看到；如果安静地返回 200，表现就是"所有题都判不出来"，更难查。

### token 不进版本库

`.gitignore` 里加了：

```
**/conf/judge_token
```

每台机器各自放一份（判题机放 `compile_server/conf/judge_token`，调度机放 `oj_server/conf/judge_token`），
生成方式：

```bash
openssl rand -hex 32
```

值必须两边一致；也可以两边都只设 `OJ_JUDGE_TOKEN` 环境变量（systemd 的 `Environment=` 很合适）。
**相对路径 `./conf/judge_token` 依赖启动目录**，所以服务必须从各自目录启动（`cd compile_server && ./compile_server 8081`），
这也是所有文档和脚本里一直用的方式。

### 怎么测的

| 用例 | 结果 |
| --- | --- |
| 不带 `X-Judge-Token` 直连 8081 | `401` +「判题机鉴权失败」 |
| 带一个错 token | `401` |
| 带正确 token | `200` |
| `GET /hello` 不带 token | `200` |
| 走完整应用判第 13 题 | `AC`（说明 oj_server 确实带上了头） |
| 启动日志 | `[INFO] 判题机已开启 token 校验。` |

回归脚本新增第 13 节 4 项（未配置 token 时自动跳过），总计 **52 项全绿**，`--offline` **54 项**。
脚本里所有直连 8081 的断言的都补了请求头，token 从 `compile_server/conf/judge_token` 读。

### 坑

- **token 文件的行尾**：手写文件很容易带上 `\r` 或空格，表现是"两边内容看起来一模一样，却一直 401"。
  `Get()` 里读了第一行后会把尾部 `\r`/空格/制表符裁掉。
- 相对路径依赖启动目录：从仓库根目录 `./compile_server/compile_server 8081` 启动会读不到 `./conf/judge_token`，
  于是**安静地退回"不校验"**——这条要写进部署说明（本文件就是说明）。

### 遗留

- token 明文走 HTTP，能嗅探的网段里等于没加密；真正要安全得上 TLS 或把 8081 关在内网。
- 换 token 要重启两个服务，没有热加载。
- 所有判题机共用一个 token，无法按机器吊销（机器被换掉时要全体换口令）。

## 17. S10c 子进程沙箱

### 先说清一件事：降权需要 root

原本的计划是 `fork` 之后 `setuid("ojrun")`。查了一下当前环境才发现关键前提不成立：
**`compile_server` 是以 `lsir`（uid=1000）启动的，不是 root**。非 root 进程调用 `setuid(998)` 只会得到 `EPERM`——
这是内核的限制，不是代码问题。

所以这一步实际做成"**能力不够时也不自我欺骗**"的形状：

| 启动方式 | 效果 |
| --- | --- |
| `root` 启动 | `fork` 后真正 `setgroups(0) + setgid + setuid` 到 `ojrun`，用户代码完全拿不到 root |
| `ojrun` 直接启动（systemd `User=ojrun`） | 进程本来就是这个身份，不需要切换，效果等价 |
| 普通用户启动（当前开发环境） | 切不了，日志里打一行 `WARNING` 说明"用户程序仍以当前身份运行" |

身份切换做不成，但**不依赖 root 的那部分隔离全都做了**，而且它们是实打实生效的。

### 做了什么（`compile_server/run.hpp`）

子进程在 `exec` 之前依次：

```cpp
// 1) 关掉 3 以上所有继承来的 fd
for (int fd = 3; fd < 256; fd++) close(fd);
// 2) 新文件默认 0600
umask(0077);
// 3) 工作目录切到 temp 的绝对路径
chdir(temp_abs);
// 4) 不允许借 setuid 程序提权
prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
// 5) 只有 root 启动时才真的走这段
setgroups(0, nullptr); setgid(pw->pw_gid); setuid(pw->pw_uid);
```

第 1 条比"权限"更要紧：不关 fd 的话，用户程序能继承 `compile_server` 的**监听 socket**，
自己 `accept` 连接、伪造判题结果，或者读到父进程正为别的请求打开的文件。
这是最容易漏、后果最直接的一条。

因为要 `chdir`，可执行文件路径改用 `realpath` 出来的绝对路径——
否则 `./temp/xxx.exe` 在 `chdir` 之后就不存在了。这也是 `exec` 失败改返回 **127** 而不是 1 的原因：
1 是"答案错误"的约定，别让"exec 没成功"伪装成 WA。

`OJ_RUN_USER` 环境变量可以改用户名（默认 `ojrun`），设成空串等于关掉身份切换。

### 踩的坑

**静态缓存的指针不能用**。第一版为了"只警告一次"，把 `getpwnam` 的结果直接存进函数内 `static`，
然后才判断"能不能用"。父进程判断出"不能用"返回了 `nullptr`，但那份 `static` 里已经存好了指针，
`fork` 之后子进程继承了这份缓存，`inited == true` 直接 `return pw`，
于是子进程拿着一个"父进程明明拒绝使用"的指针去 `setuid` → `EPERM` → 所有提交都变成 126。

修法：**只缓存"确认可用"的结果**，判断失败的路径统一 `return cached = nullptr`。

### 顺手修的两处

1. `compile.hpp` 里编译子进程 `umask(0)`，g++ 产出的可执行文件是 `0777`（谁都能改）。
   父进程在确认编译成功后补一句 `chmod(exe, 0755)`：降权后要能被执行，但不需要可写。
2. `LOG` 不 flush 的老问题（遗留清单第 6 条）。日志被重定向到文件时 `cout` 是全缓冲的，
   进程不退出就一条都看不到——这次要观察那行 `WARNING`，才真正被它坑到。
   在 `Log()` 里加了一次性 `std::cout.setf(std::ios::unitbuf)`，日志现在实时可见。

### 怎么测的

| 用例 | 结果 |
| --- | --- |
| 程序里 `getcwd()` | `<repo>/compile_server/temp` |
| `fcntl(3..6, F_GETFD)` | 全部 `closed`（0/1/2 是重定向后的临时文件） |
| 用相对路径写文件 | 落在 `temp/` 里，服务目录干净 |
| 新建文件权限 | `600`（umask 0077 生效） |
| 日志 | `[WARNING] 当前进程不是 root(uid=1000)，无法切换到 ojr run…` |
| 全量回归 | **58 项全绿**，`--offline` **60 项** |

回归脚本新增第 14 节 6 项；其中"是否真的降权"只在服务以 root 启动时才断言，
否则自动跳过（当前开发环境就是跳过的那一支）。

### 改成"从源头降权"：删掉 setuid

既然真正的解法是"判题服务一开始就别有 root"，那 `setuid` 那一段就成了多余代码：
它只有在服务以 root 启动时才有意义，而我们现在明确不要那种启动方式。
所以把 `RunAsUser()`、`setgroups/setgid/setuid` 整段删掉了，只保留不依赖 root 的沙箱部分。

同时在 `main()` 里加了一道反向检查：

```cpp
if (getuid() == 0) {
    std::cerr << "[FATAL] 不要以 root 启动判题服务，请用低权限用户启动" << std::endl;
    return 1;
}
std::cerr << "[INFO] 判题服务运行身份: uid=" << getuid() << " gid=" << getgid() << std::endl;
```

**以 root 启动直接拒绝**，而不是"起来以后再降权"——后者要求进程先拿到 root，
切换前的窗口期反而是额外的攻击面。启动时把 uid 打出来，运维一眼能确认身份对不对。

部署形态：

```ini
# deploy/compile_server.service
[Service]
User=ojrun
Group=ojrun
WorkingDirectory=.../compile_server
ExecStart=.../compile_server 8081
NoNewPrivileges=yes
ProtectSystem=strict
ReadWritePaths=.../compile_server/temp
PrivateTmp=yes
RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX
```

`deploy/switch_to_ojrun.sh` 把剩下的活一次做完（需要 root）：

1. `chown -R ojr run:ojrun temp/` + `chmod 700 temp/`
2. `chgrp ojr run conf/judge_token` + `chmod 640`（oj_server 读自己那份，各自单独配置）
3. `chmod 750 oj_server/`（判题用户不该能读调度端源码）
4. 安装 systemd 单元并启动

权限落地后的效果：

| 路径 | 之前 | 之后 |
| --- | --- | --- |
| `compile_server/temp/` | `lsir:lsir 777` | `ojrun:ojrun 700` |
| `compile_server/conf/judge_token` | `lsir:lsir 664` | `lsir:ojrun 640` |
| `oj_server/` | `lsir:lsir 775` | `lsir:lsir 750` |

回归脚本的 `--offline` 分支会自己重启 `compile_server`，切到 systemd 之后要用

```bash
OJ_START_CMD='sudo systemctl restart compile_server' ./test/judge_regression.sh --offline
```

覆盖启动命令，否则它会以当前用户拉起一个新实例，身份和线上不一致。

### 现在的隔离强度（别高估）

做到的是：**专用用户身份 + 工作目录受限 + fd 不泄漏 + 新文件 0600 + 不可提权**。

仍然没做的：**没有内核级白名单**。以 `ojrun` 跑之后，用户代码能读的是"所有 other 可读"的文件
（`/usr`、`/lib`、`/etc` 的一部分），只是读不到 `750` 的 `oj_server/` 和 `640` 的 token 了。
再往下要限制的是"能读哪些系统文件"、"能调哪些系统调用"，那是 Landlock/seccomp 的活，作为可选步骤。

**注意：本文件写完后，切换到 `ojrun` 那一步需要在真实终端用 root 执行**
（当前开发环境里 `sudo` 被 `no new privileges` 挡住，脚本无法自测）。


## 18. S10c 收尾：部署形态真正跑起来（脚本 59 项）

前面第 17 节写完时，`ojrun` 那套只是"文件都准备好了"，真正 `systemctl start` 是失败的。这里记录从报错到跑通的过程，以及由此改掉的测试写法。

### 18.1 `status=200/CHDIR` 不是 token 的问题

第一次启动的真实日志：

```
compile_server.service: Changing to the requested working directory failed: Permission denied
Main process exited, code=exited, status=200/CHDIR
```

`200/CHDIR` 是 systemd 在 `exec` **之前**切工作目录失败的专用退出码。也就是说进程根本没起来，
token 校验、root 守卫这些代码一行都没跑到——但表面上看日志里什么都没写，很容易误判成"token 配错了"。

根因用 `namei -l` 一眼看出来：

```
drwxr-x--- lsir lsir  /home/lsir        ← 750，other 连"进入"都没有
drwxrwxr-x lsir lsir  MyOnlineJudge
drwxrwxr-x lsir lsir  OnlineJudge
```

权限是**逐级**检查的，第一级就断了，后面几层松紧都没意义。以 `lsir` 跑的时候当然没事，因为从来不需要穿过权限检查。

修法按"最小放开"来：只补 `x`（进入），不补 `r`（读取）。

- 有 `acl` 包时用 `setfacl -m u:ojrun:x /home/lsir`（只给这一个用户）；
- 本机没有 `setfacl`，退化成 `chmod o+x`（750 → 751）：别的用户能"穿过"家目录，但列不出内容。

这段逻辑写进了 `deploy/switch_to_ojrun.sh` 的第 0 步：从工作目录一路往上，对 `runuser -u ojr run -- test -x` 失败的每一级补权限。这样脚本在任何机器上都能自检，不依赖"我记得这台机器 /home 是 750"。

### 18.2 切完之后测不进去了

`temp/` 变成 `ojrun:ojrun 700`，回归脚本（以 `lsir` 跑）**读不了里面的文件**——原来第 14 节的
`[ -f "$TEMP_ABS/$MARK" ]`、`stat -c '%a'` 这些断言全部失效。

改法：断言全部改由**用户程序自己打印**，脚本只解析 stdout：

```cpp
std::ofstream f("sandbox_xxx.txt"); f << "hi"; f.close();
struct stat st; stat("sandbox_xxx.txt", &st);
std::cout << "mode=" << std::oct << (st.st_mode & 0777) << std::endl;
```

这反而更接近真实——检查的是"用户程序眼中的世界"，而不是"root 眼中的世界"。

顺带把身份断言也改对了。原来只在"服务以 root 启动"时才查 setuid，现在没有 setuid 了，
换成更有意义的比较：

```
用户程序 getuid() == compile_server 进程的 uid
```

两边都取实际值，`ojr run` 直跑和 systemd 形态都成立，也顺带证明"父子进程是同一个用户、没有意外提权"。

还加了一条**隔离有效性**断言：用户程序尝试 `fopen` 读 `oj_server/oj_server.cc`，必须得到 `denied`
（`oj_server/` 是 750，`ojr run` 读不到）。

### 18.3 又踩了一次"判题机全离线"

服务在 `CHDIR` 失败里循环重启的那十来分钟，每次提交都连不上 8081，`oj_server` 的 `LoadBlance` 把两台机器都
`OfflineMachine()` 掉了。等 `ojrun` 实例真正起来之后，提交仍然一律 `SE/-2`，日志是：

```
[FATAL][oj_control.hpp][119]后端主机已经全部离线
[ERROR][oj_control.hpp][406]没有在线的判题机
```

因为**全部离线之后 oj_server 不会再尝试任何机器**，它没有任何主动探测。唯一的恢复入口还是
`kill -QUIT $(pgrep -x oj_server)`（`signal(SIGQUIT, Recovery)` → `OnlineMachine()`）。

这也是 S11 之后要补的一块：或者给个带鉴权的 `/admin/recovery`，或者让 `Judge` 在"全离线"时
先做一次轻量探测（`/hello`）再决定，而不是直接失败。现在这条记在遗留里。

### 18.4 `--offline` 分支在 systemd 形态下会假失败

判题机归 `ojr run` 所有，普通用户 `pkill` 拿不到权限（静默失败），于是"应该快速失败"的断言
看到的是正常判题结果，报出一个看不懂的 fail。

改成先探测再决定：

```bash
if [ -n "$(pgrep -x compile_server)" ] && ! kill -0 "$(pgrep -x compile_server | head -1)"; then
    echo "[SKIP] 当前用户无权停止 compile_server（归 ojr run 所有）"
    OFFLINE_SKIPPED=1
fi
```

要看这一节就用 root 跑：

```bash
OJ_START_CMD='sudo systemctl restart compile_server' sudo -E ./test/judge_regression.sh --offline
```

### 18.5 结果

- `./test/judge_regression.sh` → **PASS=59 FAIL=0**，跑的是 systemd 拉起的 `ojr run` 实例。
- 第 14 节 7 项断言全绿，其中 `uid=998` 与进程一致、读 `oj_server` 源码 `denied`。

### 18.6 遗留

1. 判题机全离线后没有自动恢复（见 18.3），`/admin/recovery` 未做；
2. `ojr run` 与 `oj_server` 的 token 文件仍然是"可读"关系（服务能读，用户代码也能读），
   要真正隔开得靠 Landlock 或把 token 通过更窄的通道传进去；
3. `/home/lsir` 现在是 751，属于"为了服务能跑"的妥协，长远看部署目录应该搬出 `/home`。

## 19. S11a 数据层：把提交表变成本地队列

S11 要把"提交即同步判题"改成"先入队、由 worker 后台判"。第一步只动数据层，**不改变任何现有行为**：
老路径（同步判题）仍然插 `state='done'`，新方法只是先备着。

### 19.1 表结构

`dp/004_add_submission_state.sql`：

```sql
ALTER TABLE submission
    ADD COLUMN state VARCHAR(16) NOT NULL DEFAULT 'done' AFTER memory_kb,
    ADD COLUMN judge_time DATETIME NULL DEFAULT NULL AFTER create_time,
    ADD KEY idx_state_id (state, id);
```

- `state`：`pending` 排队 / `judging` 正在判 / `done` 判完。**默认 `done`**，这样历史记录不用回填，老代码不改也不会插错。
- `judge_time`：worker 认领时写 `NOW()`，用来发现"卡死在 judging"的记录（worker 崩了、重启了）。
- `idx_state_id`：worker 每 500ms 查一次"最早的 pending"，这个索引就是给它用的，否则每次全表扫。

### 19.2 模型层三个方法（`oj_server/submission_model.hpp`）

```cpp
bool ClaimPending(Submission *out);   // 取一条 pending 并原子地置为 judging
bool Finish(uint64_t id, verdict, status, stdout, stderr, time_ms, memory_kb);
int  ResetStale(int timeout_sec);     // 卡住的 judging 放回 pending，返回条数
```

**`ClaimPending` 为什么要"查一次再更新一次"**：先 `SELECT id ... WHERE state='pending' ORDER BY id LIMIT 1`，
再 `UPDATE ... SET state='judging', judge_time=NOW() WHERE id=? AND state='pending'`，只有
`mysql_affected_rows()==1` 才算抢到。现在只有一个 worker，`mtx_` 就够了；这么写是为了以后起多个 worker
或者多台 oj_server 时不会同一条被判两次——`WHERE state='pending'` 是那道保险，不是装饰。

顺便把 `GetById` 拆成了"加锁版本 + `FetchByIdLocked`"：`ClaimPending` 已经在锁里，再调 `GetById`
会对 `std::mutex` 重复加锁直接死锁。这个坑很隐蔽，写的时候特意用无锁版本。

`Finish` 一次把结论、输出、耗时内存全写回并置 `done`；输出仍然走 `TruncateUtf8(…, kMaxTextBytes)`，
和同步路径的落库上限保持一致。

### 19.3 单元测试（新增 `test/queue_model_test.cc`）

数据层没有 HTTP 入口，所以单独写了个直接调模型的小程序：

```bash
cd oj_server
g++ -std=c++11 -I. -I../comm -o ../test/queue_model_test ../test/queue_model_test.cc \
    -lmysqlclient -lpthread
cd .. && ./test/queue_model_test
```

8 项断言：

```
[PASS] 插入 pending 记录 id=647
[PASS] GetById 读回 state=pending
[PASS] ClaimPending 认领到本记录并置为 judging
[PASS] 同一条记录不会被二次认领
[PASS] Finish 回填成功
[PASS] 回填后 state=done、verdict/输出/耗时内存都对
[PASS] ResetStale 把卡住的 judging 放回 pending（重置 1 条）
[PASS] 刚开始判的记录不会被 ResetStale 误伤（本次重置 0 条）
```

最后两项是一对：只测"能重置"不够，还得测"不会误伤刚认领的记录"，否则 worker 正常判题中途就被自己
的重置逻辑抢回去，会出现同一条被判两遍。

测试用 `user_id=0`、`question_number='TESTQ'` 的临时记录，跑完自己删掉，不影响真实数据。

### 19.4 回归

`./test/judge_regression.sh` → **PASS=59 FAIL=0**，同步判题路径没受表结构变化影响。

### 19.5 下一步 S11b

worker 线程 + `OJ_ASYNC_JUDGE` 开关：`/judge` 在开关打开时只插 `pending` 并立刻返回提交 id，
后台线程 500ms 轮询 `ClaimPending` → 调判题机 → `Finish`。开关关掉时行为与现在完全一致（同步）。

## 20. S11b 异步判题：worker 线程 + 开关

S11a 备好了队列，这一节让 worker 真正跑起来。**默认仍然是同步**，只有 `OJ_ASYNC_JUDGE=1` 才切到异步——
因为前端还没做轮询（S11c），现在切过去用户会看到"提交了但页面上什么都没有"。

### 20.1 复用同步判题逻辑，而不是复制一份

worker 要判的东西和同步路径完全一样（题目、代码、函数式/ACM 分流、输出比对、退出码语义），
唯一的差别是**结果写哪儿**：同步路径新插一条，worker 回填认领来的那条。

所以没有复制 `Judge`，而是给它加了一个参数：

```cpp
void Judge(uint64_t user_id, const std::string &number, const std::string in_json,
           std::string *out_json, long long existing_id = -1);
```

`existing_id >= 0` 一路透传到 `RecordSubmission`，那里从 `Insert` 改成 `Finish`：

```cpp
if (existing_id >= 0) {
    submission_model_.Finish(existing_id, s.verdict, s.status,
                             s.stdout_text, s.stderr_text, s.time_ms, s.memory_kb);
    return;
}
long long id = submission_model_.Insert(s);
```

默认值是 `-1`，路由层不传就是老行为，所以同步路径一个字都没改。

### 20.2 入队接口 `JudgeAsync`

和 `Judge` 的前半段一样（题目存在、有 code、不超过 64KB），但**不判**，只插一条 `state='pending'`
就返回：

```json
{"status":0,"verdict":"PENDING","state":"pending","submission_id":674,
 "reason":"已进入判题队列","stdout":"","stderr":"","time":0,"memory":0}
```

实测入队耗时 **14ms**（同步要 1s 左右）。用户拿到的 `submission_id` 就是 S11c 前端要轮询的东西。

顺带说清楚一个设计选择：**校验放在入队时做，而不是等 worker**。否则"题目不存在"这种错要等
worker 认领才暴露，用户白白等几秒；而且题目被删之后 worker 再判，结果也没意义。

### 20.3 worker 主循环

```cpp
while (worker_running_) {
    ns_submission_model::Submission s;
    if (!submission_model_.ClaimPending(&s)) { sleep 500ms; continue; }   // 没活干
    Judge(s.user_id, s.question_number, /* {"code": s.code} */, &out, s.id);
    // 兜底：Judge 有些分支不落库（题目被删、判题机全挂），记录会永远卡在 judging
    if (GetById(s.id, &chk) && chk.state == "judging")
        Finish(s.id, "SE", -2, "", reason, 0, 0);
}
```

三个细节：

1. **没活干就睡 500ms**，不是忙等；有活干时连判，不用再等。
2. **兜底回填**：`Judge` 的 `-1`（题目不存在）、`-2`（判题机全挂）分支历史上是不落库的（同步路径直接
   返回给用户就行）。到了异步这里，那样会让记录永远停在 `judging`，用户刷新一辈子也等不到结果。
   所以 worker 判完再看一眼状态，还卡着就补一条 `SE`。
3. **`ResetStale(120)` 每 4 分钟跑一次**（480 个空转周期）：worker 崩过、机器重启过，会留下永远
   `judging` 的记录，这条兜底把它们放回 `pending`。

worker 只存了代码、没存 input（表里没这列）：函数式题目的用例在 `tail.cpp` 里用不到输入，
ACM 题目的输入由 `JudgeAcm` 自己读 `cases/*.in`，所以 worker 传空 input 是对的。

### 20.4 测试（新增 `test/async_regression.sh`）

异步模式和同步模式**互斥**：打开异步后，`/judge` 不再同步返回结果，`judge_regression.sh` 里
"提交完立刻断言 verdict"的用例全都不成立。与其在一份脚本里到处分支（每个用例写两遍），
不如单独一套：

```bash
OJ_ASYNC_JUDGE=1 ./oj_server &        # 异步起服务
./test/async_regression.sh
```

13 项断言，全绿：

```
[PASS] 提交立刻入队（verdict=PENDING submission_id=674, 14ms）
[PASS] 入队耗时 14ms（同步判题要 1s 左右）
[PASS] 刚提交完不是全部 done（当前 done=0/4，说明确实在排队）
[PASS] 4 条提交在 20 秒内全部判完
[PASS] 函数式 AC 判对（done|AC|0）
[PASS] 函数式 WA 判对（done|WA|1）
[PASS] 编译错误判对（done|CE|-3）
[PASS] ACM 模式 AC 判对（done|AC|0）
[PASS] AC 记录的 stdout 已回填（46 字节）
[PASS] 耗时字段已回填（2ms）
[PASS] 详情页显示后台判出来的结论
```

其中"刚提交完不是全部 done"这条是**故意这么写的**：如果机器快到 4 条瞬间判完，这条会 `[INFO]`
跳过而不是判失败——它验的是"确实在排队"，不是"必须排队"。

同步模式的老回归不受影响：`./test/judge_regression.sh` → **PASS=59 FAIL=0**。

### 20.5 现在的取舍（S11c 要解决的）

异步打开后，提交页面拿到的 `stdout/stderr` 是空的，`verdict=PENDING`，前端目前什么都不显示。
S11c 要做的是：拿到 `submission_id` 后轮询 `/submission/{id}`（或加一个轻量的 `/submission/{id}/status`），
把"判题中"显示出来，判完再换成结果。在那之前**别把 `OJ_ASYNC_JUDGE` 打开给用户用**。

## 21. S11c 前端轮询：让"判题中"看得见

S11b 之后有个明显的体验退步：异步模式下提交完，前端拿到的是 `verdict=PENDING`、空输出，页面上
什么都不显示——用户会以为提交丢了。这一节补的就是这一段。

### 21.1 一个专门给轮询用的轻量接口

```
GET /submission/{id}/status
```

```json
// 还没判完
{"submission_id":697,"state":"pending","verdict":"","status":0,
 "reason":"判题中，请稍候…","stdout":"","stderr":"","time":0,"memory":0}

// 判完了
{"submission_id":697,"state":"done","verdict":"AC","status":0,
 "reason":"答案正确","stdout":"","stderr":"","time":2,"memory":14240}
```

两个实现要点：

1. **别每秒钟拉 MEDIUMTEXT**。pending 阶段只 `SELECT verdict, status, state`（新加的
   `SubmissionModel::GetState`），**判完**才去 `GetById` 取代码和输出。前端每秒轮询一次，
   如果每次都把几 MB 的输出读出来，数据库和网络都会被白白消耗。
2. **reason 是翻译出来的**。库里只存 verdict/status，没存那句"答案正确"。同步路径的理由是编译运行
   服务现场生成的，异步路径没有地方存它，所以用 `VerdictReason(verdict)` 把结论翻回一句话
   （`AC → 答案正确`、`WA → 答案错误：部分测试用例未通过` …）。这不算信息丢失，只是把冗余的
   自然语言换成了枚举。

### 21.2 题目页：提交后先显示"判题中"

`templatehtml/one_question.html` 的 `submit()` 里分支：

```js
if (data.verdict === 'PENDING' && data.submission_id) show_pending(data.submission_id);
else show_result(data);
```

`show_pending()` 画一个带呼吸圆点的"已提交 #id，正在判题… 3s"，每秒 `GET /submission/{id}/status`；
`state === 'done'` 时直接用状态接口返回的 `stdout/stderr/reason` 调 `show_result()`，**不再多请求一次
详情页**。超过 120 秒就停下，把文案换成"等待超时，请到「提交记录」里查看"——无限轮询比不轮询更糟。

同步模式完全不受影响：响应里没有 `PENDING`，直接走原来的 `show_result()`。

### 21.3 详情页：整页刷新而不是局部替换

判题中的详情页挂一个横幅，`<body data-judge-state="1">` 带出状态，脚本发现是 `1` 就每秒问一次，
`done` 之后 `location.reload()`。

这里故意选了"整页刷新"而不是"局部更新 DOM"：结论、耗时、内存、输出块、胶囊颜色全都要变，
局部替换要改五六处，漏一处就是错位；而这段代码只在"判题中"才跑，刷新一次的成本可以接受。

还没判完时库里 `verdict` 是空字符串，页面上不能显示成空白胶囊，所以视图层把它换成"判题中" +
`v-PENDING` 灰色样式（列表页同理：`r.verdict.empty()` → 显示"判题中"）。这类"空值兜底"放在
C++ 侧做，比在模板里写判断干净。

### 21.4 测试

`test/async_regression.sh` 从 13 项扩到 22 项，新增两节：

```
== 5. 轮询接口 /submission/{id}/status ==
  [PASS] 刚提交时状态是 pending/judging
  [PASS] pending 时 reason 是判题中文案
  [PASS] 判完后状态接口返回 state=done verdict=AC
  [PASS] 判完后 reason 被翻译成人话（答案正确）
  [PASS] 不存在的提交返回 404

== 6. 判题中页面 ==
  [PASS] 详情页显示判题中横幅
  [PASS] 详情页带上了自动刷新的标记
  [PASS] 列表页把未判完的记录显示成判题中
  [PASS] 判完后详情页不再带自动刷新标记
```

第 6 节用一条 `slow.json`（会睡一会儿）的提交来抢"还在队列里"的时间窗，判完后必须确认
`data-judge-state` 变回 `0`——否则用户会看到一个永远在刷新的页面。

同步模式的 `judge_regression.sh` 仍然 **59 项全绿**。

### 21.5 顺手：重写 README

原来的 `ReadMe.md` 只有三行（三个模块各一句话），既没说怎么装、怎么跑，也没说各配置项在哪。
按常见开源项目结构重写成 `README.md`：简介 / 功能特性 / 架构图 / 目录结构 / 依赖 / 快速开始
（建库 → 编译 → 启动 → 改判题机地址）/ 配置项 / 判题结果对照表 / 测试 / 部署 / 进度 / 文档索引。

写的时候特意把**每个命令都对着仓库核过**（Makefile 依赖、`dp/` 下四个脚本的顺序、环境变量名、
测试脚本的参数），避免出现"文档说能跑、实际跑不起来"的情况。

## 22. S12：异步判题转正 + 去掉重复的校验

S11 做完时异步是"功能可用但默认关闭"。这一节把它变成默认形态，并顺手清理同步/异步之间重复的代码。

### 22.1 语义反转：`OJ_ASYNC_JUDGE=0` 才是"关"

```cpp
const char *async_env = getenv("OJ_ASYNC_JUDGE");
const bool async_off = (async_env != nullptr && std::string(async_env) == "0");
if (!async_off) { ctrl.EnableAsyncJudge(); ctrl.StartWorker(); }
```

为什么保留同步模式而不是直接删掉：

1. 同步链路是**排查判题问题的基准**。异步出问题时，`OJ_ASYNC_JUDGE=0` 起一个同步实例，能把
   "判题本身错"和"队列/worker 错"立刻分开——这个能力在线上非常值钱。
2. 回归脚本 `judge_regression.sh` 的 60 条断言里有一批**时序断言**（"判题机全下线时 10ms 内快速失败"、
   "提交后 1.1s 出结果"）。异步模式下 `/judge` 一律先返回 `PENDING`，这些断言天然不成立——它们描述的
   就是同步语义，删掉同步等于把这类覆盖一起删了。

代价是两条代码路径都要维护，所以下一节把重复部分消掉。

### 22.2 去重：把"提交校验"抽成一份

同步的 `Judge()` 和异步的 `JudgeAsync()` 前 30 行几乎一模一样：查题目、解析 JSON、取 code、挡 64KB。
抽成一个成员函数：

```cpp
int ValidateJudgeRequest(const std::string &number, const std::string &in_json,
                         Question *q, std::string *code, std::string *input,
                         std::string *err_json);
// 返回 0 通过；-1 题目不存在/缺 code；-4 代码超长（此时 q/code 有效，调用方要记一条 CE）
```

两边都变成：

```cpp
Question q; std::string code, input, err;
int rc = ValidateJudgeRequest(number, in_json, &q, &code, &input, &err);
if (rc != 0) { *out_json = err; if (rc == -4) RecordSubmission(...); return; }
```

**踩到的坑**：一开始写成 `static` 函数，想直接 `model_.GetOneQuestion()` —— 静态成员函数碰不到实例成员，
编译不过；中途还试过套一层 `q_model_get()` 成员函数给它用，等于绕了一圈。最后就是老老实实写成
普通成员函数。`-4` 分支特意保留在调用方，因为"代码过长"也要落一条 CE 记录，而落库需要 `user_id`。

净效果：删掉约 40 行重复代码，两条路径的校验规则**以后不可能再漂移**（改一处两边都变）。

### 22.3 回归脚本加模式探测（顺手抓到一个真 bug）

`judge_regression.sh` 现在开头会先提交一次，看是不是 `PENDING`：

```
[STOP] 当前 oj_server 运行在异步模式（现在是默认）。
       本脚本测的是同步链路，请这样重启后再跑：
         OJ_ASYNC_JUDGE=0 ./oj_server
       异步模式请跑：./test/async_regression.sh
```

以前没有这个探测，异步模式下跑它会出现 20 条看不懂的 `SE|-2`，很容易被误判成"判题坏了"。

写这个探测时抓到一个真 bug：`pick()` 这个 JSON 取值函数原来**只定义在第 14 节里**，前面几节用不到所以
一直没暴露；探测放在第 1.5 节，直接 `pick: command not found`，而 `$(...)` 拿到空串 → 探测永远认为
"不是异步" → 静默失效。修法是把 `pick()` 提到脚本头部的公共函数区、删掉第 14 节的重复定义。

这条经验值得记住：**shell 里 `$(不存在的命令)` 不报错、只返回空串**，凡是"探测/守卫"类的逻辑，
都要保证取值为空时走"失败"分支，而不是"通过"分支。

### 22.4 结果

- 默认（异步）：`./test/async_regression.sh` → **PASS=22 FAIL=0**
- 同步：`OJ_ASYNC_JUDGE=0` 重启后 `./test/judge_regression.sh` → **PASS=60 FAIL=0**（比之前多的一条就是模式探测）
- README 里的特性、配置表、测试命令同步更新

### 22.5 下一步

用户角色 + 题目管理的阶段计划写在 [`PLAN_USER_ADMIN.md`](PLAN_USER_ADMIN.md)：权限模型、题目存储方案、
六个阶段（P1 鉴权 → P2 只读列表 → P3 新增 → P4 编辑 → P5 下线 → P6 用例与审计）、安全清单和待拍板问题。
计划阶段不写代码，等确认后再按 P1 开始。

## 23. P1：管理端鉴权地基

用户拍板了 D1–D6（题目元数据入库、题面纯文本、软删归档、手工 SQL 造管理员、审计写日志、导航栏入口），
按计划 P1 先做**鉴权地基**——它最小，但后面每一个管理功能都要挂在它上面，错了就是全线漏洞。

### 23.1 角色为什么不能信 JWT

登录时 `payload["role"] = u.role` 写进了 token（`user_control.hpp:152`），`/me` 也一直直接返回它。
看起来够用，但有个要命的问题：**token 有效期 2 小时**。管理员被降权后，只要他还拿着旧 token，
就还能进管理后台两小时——撤权形同虚设。

所以 `CheckAdmin()` 拿到 `sub` 之后**再查一次库**：

```cpp
// admin_control.hpp
int CheckAdmin(const std::string &cookie, User *out) {
    Json::Value payload;
    if (!user_ctrl_->CheckToken(cookie, &payload)) return -1;   // 401 未登录/已注销
    User u;
    if (!user_ctrl_->GetUserById(uid, &u))       return -1;     // 人被删了，按未登录处理
    if (u.role != 1 || u.status != 0)            return -2;     // 403 无权限/已停用
    ...
}
```

一次 SELECT，成本可以忽略（管理接口调用频率极低），换来"改库立刻生效"。回归里专门有一条验证它：
把管理员 `role` 改成 0，**同一个 cookie** 立刻 403；改回来立刻 200。

顺带把 `user.status` 也用起来了：以前这一列只是躺在表里，现在 `status != 0` 直接拒绝进管理端。

### 23.2 401 和 403 必须分开

- **401 未登录** → 前端可以引导去登录页
- **403 已登录但不是管理员** → 跳登录页是错的（他已经登录了），要给一个"无权访问"的说明页

同理，`/admin` 的守卫写成**每个 handler 的第一行**。导航栏那个"管理"链接只是"看不见"，
直接敲 URL 一样会撞上守卫——前端隐藏永远不是权限。

### 23.3 复用同一个 `UserControl`，别图省事 new 一个

第一版写成了成员 `UserControl user_ctrl_;`，看起来更"自包含"，但 `UserControl` 内部有
**注销黑名单**和**登录失败限流**两张内存表。自己 new 一个等于复制出第二套状态：
用户在管理端拿一个已经注销的 token 过来，新实例的黑名单是空的，照样放行。

所以 `AdminControl` 只持有指针 `UserControl *user_ctrl_`，由 `oj_server.cc` 把那个全局实例传进来。

### 23.4 错误页故意不走 ctemplate

401/403 两页用字符串拼出来的极简 HTML。理由：这两页恰恰要在**模板文件本身坏掉**的时候还能显示
（S10-3 遇到过模板语法错导致 `GetTemplate` 返回 nullptr）。管理页 `admin.html` 则正常走模板。

### 23.5 改动清单

| 文件 | 改动 |
| --- | --- |
| `oj_server/user_model.hpp` | 新增 `SelectById(uint64_t, User*)` |
| `oj_server/user_control.hpp` | 新增公开的 `GetUserById(id, &u)`（转调 `model_.SelectById`） |
| `oj_server/admin_control.hpp` | **新增**：`CheckAdmin` 三级返回、`AdminPage` 渲染、`ErrorPage(401/403)` |
| `oj_server/oj_view.hpp` | 新增 `AdminExpandHtml(title, hint, &html)`（带 GetTemplate 判空） |
| `oj_server/oj_server.cc` | `admin_ctrl` 实例、`require_admin` 守卫、`/admin` 与 `/admin/problems` 占位页；`/me` 的 role 改成现查库 |
| `oj_server/templatehtml/admin.html` | **新增**：管理端页面骨架（导航栏 + 卡片） |
| `oj_server/wwwroot/navbar.js` | `/me` 返回 `role === 1` 时才在导航栏插入"管理"链接 |
| `test/admin_regression.sh` | **新增**：身份矩阵 + 降权即时生效 + 页面文案 + `/me` 角色 |

### 23.6 验证

`./test/admin_regression.sh` → **PASS=21 FAIL=0**：

```
身份矩阵    /admin          匿名 401 · 普通 403 · 管理员 200
            /admin/problems 匿名 401 · 普通 403 · 管理员 200
公开路由    /question/1     匿名 200（不能被误伤）
            POST /judge/1   匿名 401 · 普通 200
角色现查库  降权后同一 token 立刻 403，恢复后立刻 200
页面文案    管理员页有"管理后台"、403 页有"无权访问"、401 页有"请先登录"
/me         管理员 role=1、普通用户 role=0
```

`./test/async_regression.sh` → **PASS=22 FAIL=0**（确认没碰坏判题/提交链路）。

### 23.7 踩到的小坑

- 测 `/judge/1` 时用 GET 得到 **404**，一度以为路由丢了：`/judge/(\d+)` 注册的是 **POST**，
  路由方法不匹配时 httplib 直接 404，不是 405。测接口先确认方法。
- 测试账号要用专门的 `admin01`，别把真实账号 `lsir` 的 role 改来改去；脚本 `trap EXIT` 里
  兜底把 `admin01` 恢复成 role=1，避免中途失败后下次跑要先手工改库。

### 23.8 遗留 & 下一步

- 管理入口靠 `navbar.js` 注入，所有引用它的页面都会有；如果以后要做"只给管理员看的页面"再拆分。
- P1 的 `/admin/problems` 只是占位页。**下一步 P2：题目元数据入库**（`dp/005_create_problem.sql` +
  `problem_model.hpp` + `oj_model` 改查库），这是 D1 带来的新阶段，也是第一次动判题链路的输入，
  要格外小心回归。

## 24. P2：题目元数据入库（D1 = 方案 B）

D1 拍板"进数据库，方便以后做标签分类"，所以这轮把题目的**元数据**搬进 MySQL，正文继续留在文件里。

### 24.1 为什么只搬一半

```
problem 表       → 有哪些题、标题/难度/限制、mode、是否下线、tags
questions/N/...  → 题面长什么样（desc.txt / header.cpp / tail.cpp / cases/*）
```

判题时要在毫秒级读 `tail.cpp` 和用例，走文件最直接；而"列表、按难度筛、标签、分页"这类需求本质上是
查询，用按行切分的文本文件只能全量扫。两边做各自擅长的事，判题链路里唯一的变化是**取元数据从读文件变成查库**。

### 24.2 迁移脚本不手抄

`dp/005_create_problem.sql` 是**用脚本从 `questions.list` 逐行生成**的，不是手工敲的。原因很实际：
第 13 题是后面才加的，手抄十有八九会漏。脚本里同时带 `CREATE DATABASE IF NOT EXISTS l_oj`，
并且 INSERT 用 `ON DUPLICATE KEY UPDATE`，可以反复执行。

验证：`select count(*), min(number), max(number), sum(mode='acm') from problem` → `13 | 1 | 13 | 1`。

### 24.3 `oj_model` 的改动

```cpp
Model() { if (!Reload()) { LOG(FATAL) ...; exit(1); } }

bool Reload() {                       // 管理端改完题（P4 起）调一次即可
    problem_model_.List(&problems, false);        // 元数据：status=0
    for (p : problems) {                          // 正文：仍然读文件
        FileUtil::ReadFile(path + "desc.txt", &q.desc, true);
        ...
    }
    { std::lock_guard lock(mtx_); questions.swap(fresh); }   // 整体替换，读请求不中断
}
```

三个细节：

1. **`swap` + 锁**：`Reload` 会重建整张表，但不能让并发读看到"半张表"。先在局部 map 里建好，再一次性换进来。
2. **正文缺失只告警、不致命**：以前是 `assert(LoadQuestionList(...))`，题库文件读不到进程直接起不来。
   现在库里有题、目录缺文件只打 `WARNING`，站点照常跑——一个坏目录不该拖垮整个服务；P3 的一致性自检会把它标红。
3. **顺手修了列表顺序**：原来用 `unordered_map` 遍历，题目列表的顺序其实是**哈希顺序**（看起来像随机的）。
   现在 `GeyAllQuestions` 里按题号排序，前台列表稳定为 1→13。

### 24.4 验证方式：比"渲染出来的文字"

改判题链路的输入是有风险的操作，所以在改之前先把 `/all_questions` 的 HTML 存了一份（`/tmp/before_all_questions.html`），
改完之后再抓一份，把两边**去掉标签的文字序列**做比较：

```
same text: True | tokens 53 53
```

一开始想用正则抓 `<div class="q-title">`，结果页面结构对不上、两边都抓出 0 条，差点得出"一致"的假结论。
教训：**校验脚本本身没命中目标时要报错，不能默认"没差异"**——所以改成了"提取全部文本再逐 token 比"。

回归结果：

| 脚本 | 结果 |
| --- | --- |
| `./test/judge_regression.sh`（同步，`OJ_ASYNC_JUDGE=0`） | **PASS=60 FAIL=0**（连跑 3 次） |
| `./test/async_regression.sh`（默认异步） | **PASS=22 FAIL=0** |
| `./test/admin_regression.sh` | **PASS=25 FAIL=0**（新增第 5 节 4 条：表里 13 条、题库页 13 道、第 13 题 mode=acm、题面仍能读到） |

**一次偶发**：切到同步模式后的第一次跑出现过 `FAIL=1`（总数 59/1），但随后连跑 3 次都是 60/0，
没能复现，也没抓到是哪条断言。记在这里备查——如果后面再现，优先怀疑与"刚重启、首次编译慢"有关的时序断言。

### 24.5 下一步（P3）

管理端的**题目只读列表 + 一致性自检**：拿 `problem` 表、`questions.list`（已退役但留作对照）、`questions/N/`
目录三方核对，把"库里有题但目录缺文件"这类问题摆到页面上。这一步只读，风险最低。

## 25. P3：题目管理只读列表 + 一致性自检

### 25.1 为什么需要"自检"

P2 把题目拆成了两半：**元数据在 `problem` 表，正文和用例在 `questions/N/` 目录**。
两半之间没有外键，所以下面这些状态在技术上完全可能：

- 表里有第 7 题，`questions/7/` 被人误删 → 判题时读不到 `tail.cpp`，报的是判题错误，不是"题库坏了"
- `questions/9/` 目录还在，表里的第 9 题已经被删 → 前台看不到这道题，但磁盘上留着一份没人用的文件
- ACM 题的 `cases/` 里 `.in` 有 3 个、`.out` 只有 2 个 → 判到最后会拿空内容比对

这些都不该等到判题失败才暴露。所以 P3 先做**只读的自检页**：把三方（`problem` 表、已退役的
`questions.list`、`questions/` 目录）摆在一起对，不一致的地方标红。

### 25.2 三方核对

```cpp
AdminModel::ListProblems(&rows, &orphan_dirs, &legacy_only)
    rows        := problem 表全部题目（含已下线）+ 每题的磁盘检查结果
    orphan_dirs := questions/N/ 有目录，但表里没有第 N 题
    legacy_only := questions.list 里有第 N 题，但表里没有（迁移漏题）
```

`CheckFiles()` 对每道题：

| 检查 | 判定 | 不通过时的 issue |
| --- | --- | --- |
| 目录 | `stat` + `S_ISDIR` | `目录缺失`（后面的检查直接跳过） |
| 题面 | `desc.txt` 常规文件且 `access(R_OK)` | `缺 desc.txt` |
| 模板 | `header.cpp` 同上 | `缺 header.cpp` |
| 测试注入 | **仅 func 模式**要 `tail.cpp` | `缺 tail.cpp` |
| 用例 | 仅 acm 模式数 `cases/*.in` / `*.out` | `ACM 题没有用例` / `用例 in/out 数量不一致` |

**"ACM 题不需要 tail.cpp" 是第一次跑自检就跑出来的**：当时第 13 题被标红"缺 tail.cpp"。
第一反应是去补文件——但不对：ACM 模式是"读 stdin、比对 stdout"，服务端**根本不拼 tail**，
`tail.cpp` 对它是无意义的东西。真正错的是检查规则（拿函数式的标准要求 ACM 题），
所以改的是 `CheckFiles`：`if (row->p.mode != "acm")` 才要求 `tail.cpp`。

> 这类"检查规则本身写错了"的 bug 很隐蔽：如果当时顺手补了一个空的 `tail.cpp` 把红点消掉，
> 就等于用错误的数据掩盖了错误的判定，以后所有人都会以为 ACM 题需要 tail。

### 25.3 页面

`/admin/problems` 一张表：题号 / 标题 / 难度 / 限制 / 模式 / 状态（在线·已下线）/ 用例（acm 显示 `3 组`）/ 一致性。
无问题显示绿色"正常"，有问题显示红色 issue 列表（多个 issue 用"、"拼）；全部正常时顶部一条绿色横幅
"一致性检查通过"，有孤儿目录或迁移漏题时表格下方追加黄色/红色提示条。

`admin.html`（管理后台首页）加了"题目管理"入口卡片；`oj_view.hpp` 的 `AdminProblemsExpandHtml` 里
用户可控字段（标题、难度、issues）全部走 `HtmlEscape`——P4 之后标题就由管理员输入了，现在就得转义。

### 25.4 又踩了一次 ctemplate 的坑

写模板时习惯性用了 `{{^problems}}` 做"空列表"分支，立刻报：

```
ERROR: Illegal name in template '^problems'
```

S4 已经踩过一模一样的坑（ctemplate 不支持 mustache 的反向 section），这次在写的时候就想起来了，
改成 C++ 侧 `AddSectionDictionary("no_problems")`。同理"有没有问题"这种二值分支也不能写成
`{{#issue_count}}`（值不是布尔），得在 C++ 里判断后挂 `has_issue` section。

### 25.5 测试

`test/admin_regression.sh` 新增第 6 节 6 条：13 行统计、13 行都能链回题目页、无缺文件、ACM 显示 3 组、
无迁移漏题、**孤儿目录能被发现**。

孤儿目录那条是"造一个 `questions/999/` 空目录 → 刷新页面 → 必须出现'孤儿目录' → 删掉"。
第一次跑失败，查下来是**测试自己写错了路径**：脚本 `cd` 到仓库根（`OnlineJudge/`），
而题库在 `oj_server/questions/` 下，`mkdir questions/999` 造到了仓库根上一个不存在于任何人视野里的位置。
改成 `oj_server/questions/999` 后通过。

> 教训：这类"负向用例"（期望某个东西**出现**）失败时，先怀疑用例本身没把条件造对，
> 再怀疑被测代码。正向用例失败往往是被测代码的问题，负向用例失败常常是测试没搭对场景。

结果：`admin_regression.sh` **31/31**、同步 `judge_regression.sh` **60/60**、异步 `async_regression.sh` **22/22**。

### 25.6 下一步（P4）

真正的**新增题目**：分配题号（在锁内取 `max(number)+1`）、建 `questions/N/` 目录、写 `desc.txt`/`header.cpp`/
`tail.cpp`、最后一步写库并 `oj_model.Reload()`。顺序很重要——**先落文件、后落库**：中途失败只会留下一个
孤儿目录（自检能发现、可以再删），反过来会先出现一道"表里有、打开就 500"的题。

## 26. P4：新增题目

### 26.1 顺序：先落文件，后落库

```
分配题号 → 语法检查 → 建目录写文件 → 写 problem 表 → Reload 题目缓存
```

为什么不是"先写库再写文件"：写库成功、写文件失败会留下**一道看得见但打不开的题**（前台列表里有它，点进去 500，
判题报"缺 tail.cpp"），而且没有任何自动手段知道它是半成品。
反过来，先写文件再写库，中途失败最多留下一个**孤儿目录**——P3 的自检页专门标这种目录，人一眼就能看出来该删。

落库失败时也做了主动回滚（`RemoveCreated()` 删文件 + `rmdir`），所以正常情况下两个来源总是同进同退。

### 26.2 题号分配

```cpp
std::lock_guard<std::mutex> lock(create_mtx_);   // 分配题号必须串行
problem_model_.MaxNumber(&max);                  // SELECT IFNULL(MAX(number),0)
number = max + 1;
```

`problem.number` 上有唯一索引，万一并发撞号，INSERT 会失败并触发回滚，不会出现两道同号题。
（这个锁只在单进程内有效；将来真要跑多个 oj_server 实例，得改成 `INSERT` 失败后重试的乐观策略。）

### 26.3 用 g++ 做前置检查

管理员填的 `header.cpp` + `tail.cpp` 拼起来能不能编译，在**落盘之前**就该知道：

```cpp
std::string src = np.header;
if (np.mode != "acm") src += "\n" + np.tail;   // 函数式判题就是这么拼的
mkstemp("/tmp/oj_new_XXXXXX") → 写入 → g++ -fsyntax-only -D COMPILER_ONLINE -std=c++11
```

失败时把 g++ 的输出原样回给页面（截断到 4000 字节）。这一步的价值在"错误的题目根本进不了题库"——
否则要等第一次有人提交才发现模板坏的，而那时题库里已经有坏数据了。

`-fsyntax-only` 只检查不产出可执行文件，几十毫秒，提交表单时感觉不到。

### 26.4 ACM 用例用文本格式

P4 不做多文件上传（httplib 的多文件表单解析要额外写一堆代码），用例用一段文本描述：

```
3 4
---
7
===
-1 1
---
0
```

规则：每组 = 输入若干行 + 单独一行 `---` + 输出若干行；`===` 分隔用例。`AdminModel::ParseCases()` 解析。
用例的可视化编辑留给 P7。

### 26.5 出错回填

校验失败时不是给一句"参数错误"，而是把**已经填的内容原样渲染回去**（`AdminProblemNewExpandHtml` 接收
`vals` map），页面顶部红条写原因。不然填了两屏题面因为"内存限制填错"就全没了，没人受得了。

### 26.6 新接口 `/admin/reload`

管理端改完题库后要刷新 `Control` 里的题目缓存（`oj_model.hpp` 的 `Reload()`）。
用回调注入而不是让 admin 层反向 include `oj_control.hpp`：

```cpp
ns_admin_control::AdminControl admin_ctrl(&user_ctrl, [&ctrl]() { return ctrl.ReloadQuestions(); });
```

顺手加了 `POST /admin/reload`：手工改过库、或回归脚本清理完测试题之后，不用重启服务。

**坑**：`curl -X POST /admin/reload`（不带 body、不带 Content-Type）返回 **400**，httplib 直接拒了。
必须带一个 body，`curl -d ''` 就行。写脚本时踩了一次，先在浏览器/日志里确认接口本身没问题才找到原因。

### 26.7 一个容易误解的地方

判题时发给 compile_server 的代码是 **`用户提交的代码 + "\n" + q.tail`**，不是 `header + 用户代码`。
因为编辑器里预填的就是 `header.cpp`，用户改完提交，交上来的本身就是完整文件。
所以 **`header.cpp` 必须自包含**（带 `#include`、`using namespace std;`），否则用户只要没删掉那些 include 就会编译失败。

自测时就踩了这个：我直接提交了 `class Solution { ... };`（没有 include），判了 CE，一度以为是新建的题有问题。
排查方式：把库里存的 `header.cpp + tail.cpp` 直接 POST 给 8081 编译 —— 通过。说明题目没问题，是我提交的代码不对。

### 26.8 验证

| 场景 | 结果 |
| --- | --- |
| 语法错误的 tail | 400，页面显示 g++ 报错，`questions/16` 未创建，表里无记录 |
| 正常新增（func） | 302 → 列表里出现 #14，能提交 AC/WA |
| 正常新增（acm，2 组用例） | 302 → `cases/1.in`~`2.out` 落盘，AC 通过、错解报第 1 组失败并给出对比 |
| 删除后 `/admin/reload` | 题库页立刻不再出现 |

回归：`admin_regression.sh` **39/39**（新增第 7 节 8 条）、同步 `judge_regression.sh` **60/60**、异步 **22/22**。
脚本创建的测试题在 `cleanup()` 里删干净（目录、`problem` 行、`submission` 行），跑完库还是 13 题。

### 26.9 下一步（P5）

编辑题目：改标题/难度/限制/题面/模板/测试代码，**不许改题号**（`submission.question_number` 引用的就是它）。
编辑同样要过语法检查；写完文件后 `Reload()`。

## 27. P5：编辑题目

### 27.1 一条硬规则：题号不可改

`submission.question_number` 存的是题号字符串，历史提交全靠它找到"当时做的是哪道题"。
改题号等于把历史记录全部指向别的题——所以编辑表单里题号只显示不可编辑，`problem_model_.Update()`
的 SQL 也**根本不含 number 字段**（即使有人伪造 POST 也改不了）。

### 27.2 一套模板，两个模式

P4 的 `admin_problem_new.html` 改名 `admin_problem_form.html`，靠变量区分：

| 变量 | 新增 | 编辑 |
| --- | --- | --- |
| `head_title` | 新增题目 | 编辑题目 #N |
| `form_action` | `/admin/problems/create` | `/admin/problems/N/update` |
| `submit_label` | 保存题目 | 保存修改 |
| `is_new` / `is_edit` | 二选一的 section | 同左 |

**ctemplate 没有 `{{^section}}`**（P3 已经踩过一次），所以"新增/编辑"不是用"不是编辑"表达的，
而是两个 section 各挂一个：`is_new` 和 `is_edit`，谁都不挂就没提示——宁可少一行说明，也不要模板报错。

### 27.3 原子写：先写 .tmp 再 rename

```cpp
auto write_atomic = [&](const std::string &name, const std::string &content) -> bool {
    std::string tmp = dir + name + ".tmp";
    if (!FileUtil::WriteFile(tmp, content)) return false;
    return rename(tmp.c_str(), (dir + name).c_str()) == 0;
};
```

直接 `ofstream` 覆盖 `tail.cpp`，如果进程在写到一半时挂了（或者磁盘满），题库里就躺着一个**截断的 .cpp**，
而这玩意儿会被下一次判题直接拿去编译，症状是"所有人都编译失败"，还很难联想到是编辑操作弄坏的。
`rename` 在同一个文件系统内是原子的：要么旧内容，要么新内容，不会出现半个文件。

### 27.4 模式切换的连带清理

`func -> acm` 和 `acm -> func` 不只是改个字段：

| 方向 | 落盘 | 清理 |
| --- | --- | --- |
| func → acm | 写 `cases/*.in|out` | 删 `tail.cpp`（ACM 不拼 tail） |
| acm → func | 写 `tail.cpp` | 删整个 `cases/` 目录 |

不清理的话，P3 的自检页会一直标"ACM 题缺 tail / 函数题有用例目录"这类假问题，
而且旧用例还占着磁盘、让人误以为它们still生效。

### 27.5 失败了就什么都别写

顺序是：`读旧数据校验存在 → 语法检查 → 写文件 → 改库`。
语法检查在写盘之前，所以编辑一份编译不过的测试代码，**磁盘和库都不会被碰**——
回归脚本里用 `md5sum` 对比了编辑前后的 `tail.cpp` 来证明这一点（`失败时没有覆盖磁盘上的原文件`）。

### 27.6 回填的两种来源

- 打开表单：从库里读元数据 + 从磁盘读三个文本/用例，渲染成表单；
- 提交失败：把**用户刚提交的内容**回填，而不是重新从磁盘读（否则人家改的东西全没了）。

`EditProblemForm(number, vals, error, html)` 用 `vals` 是否为空来区分这两种来源。

### 27.7 验证

| 场景 | 结果 |
| --- | --- |
| 打开 #1 编辑页 | 200，标题带 `#1`，回填 `判断回文数` |
| 改标题 | 302，库里和题库页都立刻变（`reload_()` 生效） |
| 测试代码写成语法错误 | 400 + g++ 原因，`tail.cpp` 的 md5 不变，库里的标题也没变 |
| 改回原标题 | 恢复原值（脚本最后必须做，否则改坏真题） |
| func → acm | 302，`cases/1.in` 落盘、`tail.cpp` 消失、库 `mode=acm`，判题 AC |
| acm → func | 302，`tail.cpp` 回来、`cases/` 消失 |

回归：`admin_regression.sh` 第 8 节 15 条 → **54/54**；同步 **60/60**；异步 **22/22**。

### 27.8 遗留

- 无并发控制：两个人同时编辑同一道题，后保存的覆盖先保存的（最后写入者赢）。管理端人少，先接受。
- 无版本历史：改错了只能凭记忆改回来（审计日志在 P7）。
- 题号不可改是**设计约束**，不是缺陷。

## 28. P6：下线与归档

### 28.1 为什么是"软删 + 目录归档"

物理删除会带来两个麻烦：`submission.question_number` 变成悬空引用（点历史提交跳 404），
以及手滑删错就没救了。所以：

- 表里 `problem.status = 1`（0 在线 / 1 下线）——前台题库、判题、题目详情页都只认 `status = 0`；
- 目录整体搬到 `questions/_deleted/<题号>-<时间戳>/`——文件不删，只是挪走。

题号**不会被回收**：新题号永远是 `MAX(number) + 1`（含已下线的行），所以恢复时不会撞号。

### 28.2 顺序：先搬目录，再改表

```
校验在线 → 建 _deleted/ → 移动 questions/N → _deleted/N-时间戳 → 表里 status=1
```

反过来的话，中间挂掉就是"表里说下线了、目录还在题库里"——P3 的自检页会把它报成孤儿目录，
运维看到的是一个自相矛盾的系统。现在如果改表失败，会把目录搬回去，做到"要么都成，要么都不变"。

恢复是镜像操作：找 `_deleted/` 下最大的 `N-*` 目录 → 搬回 `questions/N/` → `status=0`；
如果 `questions/N/` 已经存在（有人手工放了文件），拒绝覆盖并报错。

### 28.3 一个真坑：rename 跨设备报 EXDEV

第一版直接 `rename()`，在本机报：

```
下线失败：归档目录失败: Invalid cross-device link
```

`stat` 看两个目录 device id 完全一样（都是 64768），但进程跑在 Landlock 沙箱里，
`rename` 被挡成 `EXDEV`。这不是本项目能控制的，但**跨文件系统**是真实存在的场景
（将来把 `_deleted/` 放到数据盘就会遇到），所以不能只靠 `rename`：

```cpp
static bool MoveTree(src, dst) {
    if (rename(src, dst) == 0) return true;
    if (errno != EXDEV) return false;   // 其他错误（权限、不存在）直接失败
    return CopyTree(src, dst) && RemoveTree(src);
}
```

`CopyTree` 递归复制、保留目录权限位；`RemoveTree` 递归删。代价是失败回滚也走同一条路（多一次复制），
但只有在 EXDEV 环境才会走到。

### 28.4 顺手修掉的旧问题：`/question/{n}` 返回 200 空页

`svr.Get(R"(/question/(\d+))")` 里原来忽略了 `OneQuestion()` 的返回值：

```cpp
ctrl.OneQuestion(number, &html);           // 题目不存在时 html 是空的
res.set_content(html, "text/html;charset=utf-8");   // 于是回了一个 200 空页面
```

以前只有"题号打错"能触发，P6 之后"已下线的题"也会走到这条路——用户看到的是一片纯白，
比 404 更让人困惑。已改成返回 404 + `<h2>404</h2><p>题目不存在或已下线。</p>`。

### 28.5 管理端界面

- 主表每行末尾多了「下线」按钮（`confirm()` 提示会归档到哪），
- 页面下方多一个「已下线（N）」区块，只有存在已下线题目时才出现，每行一个「恢复」按钮；
- 已下线的题在自检里**跳过文件检查**——目录已经归档走，再按"缺 desc/缺 tail"报错纯属噪音。

### 28.6 验证

| 场景 | 结果 |
| --- | --- |
| 下线 | 302；`status=1`；`questions/N` 消失；`_deleted/N-<时间戳>/` 出现 |
| 下线后前台 | 题库页不显示；`/question/N` → **404**；提交 → `SE`「题目 N 不存在」；管理端出现「已下线」区块 |
| 恢复 | 302；`status=0`；目录搬回；归档目录清空；题库页重新出现；判题 **AC** |
| 恢复时目录已被占用 | 拒绝并报错（不覆盖） |

回归：`admin_regression.sh` 第 9 节 14 条 → **68/68**；同步 **60/60**；异步 **22/22**。

### 28.7 遗留

- 没有"彻底删除"：归档目录会一直躺在 `_deleted/` 里，需要人工清（这是有意的，误删可救）。
- 已下线题目在提交详情页仍能点进题目链接 → 404（历史记录保留，但题已不在）。
- 无审计日志（谁在什么时候下线了哪道题）——排在 P7。

## 29. P7：用例管理 + 操作审计

### 29.1 用例为什么要"逐组"管理

P4/P5 里 ACM 用例是**一整个文本域**（`输入---输出===下一组`）。录入新题时够用，但日常维护很别扭：
想改第 2 组的期望输出，得在小山一样的文本里数 `===`。所以 P7 给 ACM 题单独一个用例页面。

### 29.2 一个硬约束：编号必须 1..N 连续

判题侧（`oj_control.hpp` 的 `LoadCases`）是按 `*.in` 的**数字序**逐组跑的，而管理侧"第 K 组"的定位方式是
**文件名 == 序号**。这两个假设只有在编号连续时才等价。所以：

- 新增：永远追加到 `N+1`；
- 删除第 K 组：把 `K+1..N` 依次往前挪一格，再删掉原来的 `N`；
- `CaseManager::List()` 开头就检查编号是否 1..N 连续，**不连续直接报错**（`用例文件编号不连续：期望第 2 组，实际是 3.in`），
  而不是按序号继续写——那样会悄悄改错文件。

### 29.3 用例文件统一以换行结尾

`EndWithNewline()`：写入时如果内容非空且最后一个字符不是 `\n`，补一个。
纯粹是为了 `cat`、编辑器、`diff` 好看——判题侧反正会 `NormalizeOutput` 抹掉行尾空白，不影响判定。

### 29.4 审计表设计

```sql
CREATE TABLE admin_log (
    id, admin_id, admin_name, action, target, detail, ip, create_time,
    KEY idx_time (create_time, id)
);
```

- `action` 用短字符串（`create`/`update`/`offline`/`restore`/`case_add`/`case_update`/`case_delete`），
  不建枚举表——加动作时不用改库；
- `target` 存题号，用例操作存 `13#4`；
- `detail` 存人能读的一句话（`标题：1`、`修改用例`）；
- **只增不删**：没有删除入口，要清理由 DBA 手工处理；
- 写日志是"尽力而为"：`Insert` 失败只打 `LOG(ERROR)`，**绝不让管理操作失败**——不然删个题还删不掉了。

`/admin/logs` 只列最近 100 条，按 `id DESC`。

### 29.5 路由与页面

| 方法 | 路径 | 作用 |
| --- | --- | --- |
| GET | `/admin/problems/{n}/cases` | 用例页（`<details>` 展开每组编辑） |
| POST | `/admin/problems/{n}/cases/add` | 追加一组 |
| POST | `/admin/problems/{n}/cases/{k}/update` | 保存第 k 组 |
| POST | `/admin/problems/{n}/cases/{k}/delete` | 删除第 k 组（后面补位） |
| GET | `/admin/logs` | 审计日志 |

函数式题目访问用例页不会报错，页面顶部一行提示"只有 ACM 模式的题目才有用例文件"——
这比 404 有用，管理员能立刻明白为什么。

### 29.6 验证

| 场景 | 结果 |
| --- | --- |
| 第 13 题用例页 | 200，渲染出 3 组 + 新增表单 |
| 第 1 题（func）用例页 | 200 + 友好提示 |
| 新增第 4 组 `1 2 → 3` | 302，`4.in/4.out` 落盘，判题 **AC**（证明用例真被执行） |
| 把第 4 组期望改成 999 | 302，判题 **WA** |
| 删除第 4 组 | 302，文件消失，回到 3 组，判题恢复 **AC** |
| 审计页 | 出现 `case_add` / `case_update` / `case_delete` 三条 |

回归：`admin_regression.sh` 第 10 节 13 条 → **81/81**；同步 **60/60**；异步 **22/22**。

### 29.7 遗留

- 用例不能单独"调换顺序"（要换就改内容，或用 P5 的整段文本编辑）；
- 审计日志没有筛选/分页（超过 100 条就看不到更早的）；
- 没有"谁登录失败过"这类安全事件日志（目前只记管理写操作）。

## 30. P8：判题机自动恢复

### 30.1 之前为什么"只能 kill -QUIT"

摘除逻辑在 `RequestBackend`：`httplib` 请求失败 → `DecLoad()` + `OfflineMachine(id)`。这没错，错的是**没有回来的路**：

- 唯一的恢复入口是 `signal(SIGQUIT, Recovery)` → `OnlineMachine()`，要人工 `kill -QUIT $(pgrep -x oj_server)`；
- 而且 `OnlineMachine()` 是**无条件全量上线**，不考虑机器到底活没活；
- 两台都离线后，`SmartChoice` 直接 `LOG(FATAL)` 返回 false，worker 每 500ms 轮询一次就刷一行 FATAL。

结果就是：判题机抖动一次、两分钟后恢复，而 oj_server 仍然认为它们全死，所有提交返回 `SE/-2`，直到有人手动 kill。

### 30.2 三层恢复

| 层 | 触发时机 | 行为 |
| --- | --- | --- |
| 提交时兜底 | `SmartChoice` 说"没机器"时 | 立刻 `RecoverOffline()` 探一轮，有活的就 `continue` 重试（不再直接返回 -2） |
| 后台线程 | 每 5 秒 | `RecoverOffline()` 扫全部离线机器，探活成功的拉回在线列表 |
| 手动 | `POST /admin/recovery` | 立刻探一轮并返回结果；写审计日志 |

另外 `SIGQUIT` 的无条件全量上线**保留**：线上真出问题时，需要一个"我说了算"的开关，探测也可能被网络策略骗过去。

### 30.3 探活为什么用 `/hello` 而不是判题接口

`/hello` 不校验 token、不碰题库、不编译，纯 `GET` 拿 200 就是"进程活着且能收请求"。用它探活还有两个好处：
- 不会因为对方 token 配错而把"配置问题"误判成"机器死了"（那种情况应该报 401 让日志炸出来）；
- 探测开销可以做到毫秒级，5 秒一次完全无感。

### 30.4 锁的边界：网络请求不能持锁

`RecoverOffline()` 分三段：

```
持 mtx 取 offline_machines 快照 → 释放 → 逐台 HTTP 探活（每台 1s 超时）→ 持 mtx 回写
```

如果整个探测过程持 `mtx`，`SmartChoice` 会被一起堵住——判题线程在一次 2 秒超时的探测里对所有请求说"没有在线机器"。
另外单独加了 `probe_mtx` 串行化探测，避免后台线程和手动恢复同时敲同一台机器。

### 30.5 `SmartChoice` 的日志节流

全离线从 `LOG(FATAL)` 改成 `LOG(ERROR)`，并用 `std::atomic<time_t>` + `compare_exchange_strong` 做 10 秒节流：

```cpp
static std::atomic<time_t> last_warn(0);
time_t now = time(nullptr), prev = last_warn.load();
if (now - prev >= 10 && last_warn.compare_exchange_strong(prev, now))
    LOG(ERROR) << "后端主机已经全部离线，等待自动恢复\n";
```

`compare_exchange` 保证并发提交时也只有一个线程打日志，其余直接过。

### 30.6 新的运维接口

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/admin/machines` | 只读快照：`[{id, addr, online, load}]` |
| POST | `/admin/recovery` | 立刻探一轮，返回 `{ok, recovered, machines}` |

两个都走管理员守卫（匿名 401 / 普通用户 403），手动恢复还会写一条 `action=recovery` 的审计。

### 30.7 验证（本机真实场景：8081 活、8082 死）

| 步骤 | 结果 |
| --- | --- |
| 并发两个请求，让 8082 被选中 | 失败 → 摘除；`/admin/machines` 显示 8082 `online=false`，请求仍成功 |
| 起一个只回 `/hello` 200 的假服务到 8082，**不手动触发** | 7 秒内 `/admin/machines` 显示 8082 `online=true`，日志出现"探测存活，已重新上线" |
| 把 conf 临时改成只有一台死机器 8099，提交 | 记录的 `verdict=SE,status=-2`（异步下由 worker 兜底回填） |
| 死机器恢复后 `POST /admin/recovery` | `{"ok":true,"recovered":1,...}` |
| 全离线时日志 | 只有一行"等待自动恢复"，不再刷 FATAL |

回归：`admin_regression.sh` 第 11 节 10 条 → **91/91**；同步 **60/60**；异步 **22/22**。

### 30.8 遗留

- 探活只看 `/hello`，不校验 token 是否配对（配错仍要等判题请求报 401 才知道）；
- 没有"摘除次数/上次失败原因"的记录（机器反复抖动时不好定位）；
- 恢复线程固定 5 秒，没有指数退避——判题机长期宕机时会一直每 5 秒探一次（开销很小，但没有上限）。

## 31. P9：用户管理页

### 31.1 放在哪儿

按你的要求，**不新开一级入口**：`/admin`（管理后台）里原本只有"题目管理"卡片，现在并排多一张"用户管理"，
导航栏也按同样的顺序加了 `/admin/users`。侧重点仍是"管理员日常运维"，所以只做三件事：看、改角色、封禁/解封。

### 31.2 三条保护规则

这三条都是"管理员把自己锁在门外"的经典事故，全部放在 `AdminControl::ChangeUserRole/ChangeUserStatus` 里：

| 规则 | 原因 |
| --- | --- |
| 不能改自己的角色 | 降权后立刻失去后台权限，恢复要走 SQL |
| 不能封禁自己 | 同上，"我刚把自己封了" |
| 不能降权/封禁**最后一个在岗管理员** | `SELECT COUNT(*) FROM user WHERE role=1 AND status=0`，`<=1` 时拒绝 |

服务端返回 400 + 把原因渲染回列表页顶部；前端按钮没有任何"禁用态"——**权限永远是服务端说了算**，
`is_self` 之类只影响显示，不影响能否提交。

### 31.3 封禁为什么要"立刻生效"

原来 `CheckToken()` 只验 JWT 签名和注销黑名单，**根本不查库**。JWT 有效期 2 小时——封了号，对方还能继续交 2 小时代码。

P9 在 `/judge` 路由里补了一次主键查询：

```cpp
ns_user_model::User u;
if (!user_ctrl.GetUserById(user_id, &u) || u.status != 0) {
    res.status = 403;
    res.set_content(R"({"code":4003,"msg":"账号已被封禁，请联系管理员","data":null})", ...);
    return;
}
```

一次主键查询的代价远小于一次判题（编译就要几百毫秒），但换来"封了就真停"。管理端自身的 `CheckAdmin()` 早就在查库了，
所以被封的管理员连后台都进不去。

### 31.4 列表页

- `UserRow` 结构**不带 `password_hash`**（列表页面完全不需要，少一个泄露面）；
- 支持 `?q=用户名` 模糊搜索，`LIKE` 的输入走了 `mysql_real_escape_string`；
- 最多 200 行，按 `id DESC`；
- 角色/状态用彩色胶囊：管理员紫色、普通灰色；正常绿色、已封禁红色；
- 每行两个按钮，文案跟着当前状态走（"设为管理员"↔"降为普通"、"封禁"↔"解封"），点一下就是切成另一种。

### 31.5 验证

| 场景 | 结果 |
| --- | --- |
| 匿名/普通用户访问 `/admin/users` | 401 / 403 |
| 管理员访问 / `?q=admin01` 搜索 | 200；搜索结果不混入他人 |
| 提权 → 降权 | 302，`role` 1 → 0 |
| 改自己的角色 | 400 + 页面提示，库里角色不变 |
| 封禁普通用户 | 302；登录 403「账号已被封禁」；**已登录的 Cookie 提交判题也 403** |
| 解封 | 302；可正常登录 |
| 审计 | `user_role`、`user_status` 两条都在 |

回归：`admin_regression.sh` 第 12 节 14 条 → **105/105**；同步 **60/60**；异步 **22/22**。
`cleanup()` 现在会把测试账号的 `role/status` 都复原，脚本中途失败也不会把账号留在封禁态。

### 31.6 遗留

- 没有分页（超过 200 个用户就看不到更早的），也没有按角色/状态筛选；
- 不支持删除用户（提交记录还引用着它，删除会悬空）；
- 没有"重置密码"入口（要改密码得让用户自己走注册流程或 DBA 改库）；
- 封禁只影响登录与提交，**不主动踢掉已签发的会话存续期**（JWT 仍在，只是每次被服务端拒）；
- 审计里只记 `target=用户id`，没记用户名（列表页能对上，但翻日志时不够直观）。

## 32. P10：审计日志的筛选与分页

### 32.1 为什么先做这个

P7 的日志页固定"最近 100 条"，两个问题：一是**翻不了更早**，二是**找不着**——想知道"谁改过第 13 题"，只能肉眼从头扫。
审计日志的价值全在"事后能查"，所以先把查询做出来。

### 32.2 查询条件

`LogQuery{action, admin_name, target, from_date, to_date, page, page_size}`，全部可空；`page_size` 默认 50（上限 200）。

| 字段 | 匹配方式 | 说明 |
| --- | --- | --- |
| action | `=` 精确 | 动作是枚举值，模糊匹配只会捞进一堆无关的 |
| admin_name | `LIKE %x%` | 记名字比记 id 顺手 |
| target | `LIKE %x%` | 题号/用户 id，都短 |
| from / to | `create_time >= '2026-11-18'` / `< to+1天` | `to` 按"含当天"处理 |

`to` 的处理容易被忽略：如果直接写 `create_time <= '2026-11-18'`，当天的记录全查不到（`'2026-11-18 10:00' <= '2026-11-18'` 为假）。
所以 SQL 里是 `create_time < DATE_ADD('to', INTERVAL 1 DAY)`。

### 32.3 分页的两个细节

1. **计数与取数要带同一套 WHERE**：先 `SELECT COUNT(*)` 算 `max_page`，再 `LIMIT/OFFSET` 取当页，两段 SQL 由同一个 `BuildWhere()` 生成，避免条件漂移导致"总页数 3，翻到第 3 页空白"。
2. **页码越界夹回**：`p=999` 时把 `page` 夹到 `max_page`，而不是返回空表——用户手改 URL 是常事，空页看起来像 bug。

翻页链接必须**带着当前过滤条件**，否则"下一页"会跳回全量。这里用了 `query_suffix`（`&action=...&admin=...`），值经过 `UrlEncode`（只保留 `A-Za-z0-9-_.~`，其余 `%XX`）——日志里的用户名/对象可能带中文。

### 32.4 验证

| 场景 | 结果 |
| --- | --- |
| `?action=user_status` | 只出现该动作的记录（页面计数与库内 `COUNT(*)` 一致） |
| `?from=2099-01-01` | 0 条 + 空态提示"没有符合条件的记录" |
| `?admin=nobody_here` | 0 条 |
| `?p=999` | 页码夹回最后一页（如 `3 / 3`） |

回归：`admin_regression.sh` 第 13 节 6 条 → **111/111**；同步 60、异步 22 不受影响。

## 33. P11：用户列表的分页与状态筛选

### 33.1 改了什么

`ListUsers` 从"最多 200 条、一次全给"改成"按条件分页"：

```cpp
bool ListUsers(const std::string &keyword, int status_filter, int page, int page_size,
               std::vector<UserRow> *out, int *total)
```

- `status_filter`：`-1` 全部、`0` 正常、`1` 已封禁；**其它值一律当"全部"**，避免 URL 里乱填把条件搞成 `status=5` 查不到人；
- 先 `COUNT(*)` 拿总数算 `max_page`，再 `LIMIT/OFFSET`；
- 页码与页大小都在模型层夹好（`page >= 1`、`page_size ∈ [1,200]`），视图层拿到的已经是"能直接显示"的值。

页面：搜索框旁多一个状态下拉（全部状态/只看正常/只看已封禁），表格下面一条 `← 上一页 / 第 N / M 页 / 下一页 →`。

### 33.2 两个实现上的坑

1. **ctemplate 没法"定向"设置 `<option selected>`**：只能用三个 section 标记当前值（`sel_all`/`sel_normal`/`sel_banned`），模板里写成
   `<option value="0" {{#sel_normal}}selected{{/sel_normal}}>只看正常</option>`。
   三个 section 互斥，靠 C++ 侧 `if/else if/else` 保证。
2. **翻页链接要带筛选条件**：`query_suffix` 拼成 `&q=xxx&status=1`；`q` 可能含中文/空格，必须 `UrlEncode`。
   这里和 P10 的日志页用的是同一个 helper，避免两处各写一遍转义。

### 33.3 验证

| 场景 | 结果 |
| --- | --- |
| `/admin/users` | `共 5 个用户，第 1 / 1 页` |
| 临时插入 55 个账号 → `/admin/users` | `共 60 个用户，第 1 / 2 页`，第 1 页正好 50 行 |
| `?p=2` | `第 2 / 2 页`，剩下 10 行；翻页链接带着 `q=&status=` |
| `?status=1`（当时无封禁账号） | `共 0 个用户` |
| `?p=999` | 夹回最后一页，不会出现空白页 |

插进去的 55 个 `p11_tmp_*` 账号验证完已删掉，库仍 5 人。

回归：`admin_regression.sh` 第 14 节 3 条 → **114/114**；同步 **60/60**；异步 **22/22**。

### 33.4 遗留

- 用户量大时 `COUNT(*)` 会慢（InnoDB 全表扫），上量后应换成缓存计数或 `SQL_CALC_FOUND_ROWS`（后者也不快，最终还是缓存）；
- 只能按用户名模糊 + 状态筛，不能按角色/注册时间筛（加了 index 也不难，等真有人用再说）；
- 每页固定 50，不可配。

---

## 34. 前端改版：统一导航栏 + 首页 / 题库页按设计稿重做

### 34.1 为什么要动

两个问题攒到一起：

1. **导航栏会"变脸"**：13 个页面各写一份 `.navbar`，其中 `login/register/one_question/submissions/submission`
   是深色渐变（`linear-gradient(135deg,#0f172a,#1e293b)`），其余是浅色；管理子页还额外挂了
   管理后台/题目管理/用户管理/操作日志 几个导航项。从题库点"管理"进去，视觉上像换了个站点。
2. **首页和题库页还是脚手架样子**：默认蓝、卡片堆叠，和设计稿差距大。

处理原则：**全站只保留一条导航栏**，管理端不再单独一套；页面内部的分区导航（管理后台/题目管理/用户管理/操作日志）
下移成内容区上方的一条 `admin-tabs` 细栏，不动全局导航。

### 34.2 做法

**新增 `wwwroot/oj.css`（全站共用外观）**，在 13 个页面的 `</style>` 之后加载 —— 顺序很关键，
放在各页自有样式之后才能覆盖：

```html
<link rel="stylesheet" href="/oj.css">
```

里面统一了：

- 色板：`--oj-paper:#f7f8fc`、`--oj-ink:#171a31`、`--oj-muted:#62667b`、`--oj-line:#e5e7f0`、
  `--oj-accent:#5741bd`、`--oj-soft:#f0ecff`；
- 导航栏：白底、64px、下边框，`.navbar` 与 `.container .navbar` **两个选择器都写**（作答页/记录页
  的 `.container .navbar` 特异度更高，只写 `.navbar` 覆盖不了）；深色渐变、`position:fixed`、
  `box-shadow` 全部被覆盖掉；
- 品牌文字用 `.navbar::before { content:"OnlineJudge" }` 画出来，**不用改 13 份导航栏结构**；
- 管理入口 `#admin_entry`、登录按钮 `#login_entry` 统一成描边胶囊；
- 通用控件：`.oj-btn`、`.oj-pill`（easy/medium/hard/plain），供新页面复用。

**导航项统一为**：首页 / 题库 / 提交记录（+ 管理员多一个"管理"，由 `navbar.js` 注入）+ 右侧登录/用户名。
占位的"竞赛/讨论/求职"（`href="#"`，点了没反应）全部删掉，页面里不再出现死链接。

**`navbar.js` 三处改动**：

1. `markCurrent()`：按 `location.pathname` 给当前页的链接加 `.current`（`/all_questions`、`/question/*`
   都算"题库"，`/submission*` 算"提交记录"，`/admin*` 算"管理"）——这样 13 个模板不用各自写"current"；
2. 管理入口注入改为带 `class="nav-admin"`，并补一次 `.current`；
3. 下拉菜单配色换成新色板（`#e5e7f0` 边框、`#f0ecff` hover、`#5741bd` 文字）。

### 34.3 首页与题库页

- `wwwroot/index.html`：按设计稿重写 —— 渐变 hero（"从一道题开始练习" + 两个 CTA）、
  右侧 #13 A+B 的代码示例卡片（示例输入 `2 3` / 预期输出 `5`）、下方"练习推荐"
  （#13/#7/#12，难度 pill）+ "练习流程"三步。原有"欢迎来到我的OnlineJudge平台"这类模板文案去掉。
- `templatehtml/all_questions.html`：按设计稿重写 —— hero（"题库"）、`board` 卡片内的
  搜索框（`Ctrl/⌘ K` 聚焦）、难度筛选、题号升降序、题表（编号/题名/难度/箭头）、空态、底部计数。
  数据仍由 ctemplate 的 `{{#question_list}}` 渲染，行上带 `data-id/data-title/data-level`，
  搜索/筛选/排序全部在前端做（**不新增接口**）。
- `oj_view.hpp` 的 `AllExpandHtml` 多设一个 `root.SetValue("total", std::to_string(all.size()))`，
  用于"共 N 道"。

### 34.4 管理后台

- `oj_server.cc` 的 `/admin` 里原 hint 是写死的 P1 进度说明，改成 `"欢迎，" + admin.username + "。"`；
- 5 个管理子页（`admin_problems/admin_problem_form/admin_cases/admin_users/admin_logs`）
  的导航栏换成全站这一条，管理分区导航改成 `admin-tabs` 细栏（当前项 `.current`）。

### 34.5 验证

- `oj.css` 200；13 个页面都有 `<link rel="stylesheet" href="/oj.css">`；
- `/`、`/all_questions`、`/question/1`、`/submissions` 全部 200；题库页 13 行、`data-level` 正常；
- `/admin` 显示"欢迎，admin01。"，四个管理页都有 `admin-tabs`；
- 回归：异步 **22/22**、管理端 **114/114**、同步 **60/60**（改模板后必须重启 oj_server，
  ctemplate 按文件名缓存已解析模板）。

### 34.6 遗留

- 没有引入构建工具，`oj.css` 是手写单文件；页面级 CSS 仍内联在各模板里（和项目现有风格一致）；
- 首页"练习推荐"是写死的三题，题库变了不会自动跟着变（要动态得加接口）；
- 深色作答页（`one_question.html`）只统一了导航栏，编辑器区域仍是原来的深色主题，暂未改。

---

## 35. 前端全面改版：统一设计系统 + 12 页重做 + 练习推荐动态化

### 35.1 为什么改

第 34 节只统一了导航栏，页面内部还是旧版式：首页写死三题、题库页没有筛选、作答页仍是深色块、
管理端五个子页各写各的表格样式。这次按设计稿把**所有页面**换到同一套设计语言上，并把
"练习推荐"从写死改成按难度轮转随机取题。

### 35.2 做了什么

**1）设计系统沉淀成文档与单文件样式**

- 新增 `FRONTEND_STYLE.md`：色板、字体、圆角、栅格宽度、组件清单、命名约定、
  以及三条硬规则（全站一条导航栏 / `#login_entry` 只由 `navbar.js` 管 / 不引入构建工具）。
  后续新增页面照抄这里的骨架即可，不用再翻设计稿。
- 重写 `wwwroot/oj.css`（约 600 行）：`--oj-*` 变量、`.top/.brand/.nav`、`.hero`（渐变 + 网格纹理）、
  `.card/.board/.toolbar/.pill/.meta/.pager/.admin-tabs/.auth` 等；判题结论配色统一成
  `.v-AC/.v-WA/.v-CE/.v-TLE/.v-MLE/.v-RE/.v-SE/.v-PENDING`。
- 13 个模板在各自 `<style>` **之后**加载 `oj.css`，用后者覆盖旧样式；管理端语义类
  （`.badge-acm/.st-on/.cases-ok/.health.bad/.link-danger` 等）追加在文件末尾，与
  `oj_view.hpp` 的取值一一对应——**改视图输出时这些类名不能跟着改名**。

**2）练习推荐改成动态接口**

- `oj_control.hpp` 新增 `bool Recommend(int count, std::vector<Question>*)`：按 简单 → 中等 → 困难
  轮转挑，不足再回头补齐，最后整体 `std::shuffle`，所以每次请求顺序都不同、但难度分布均衡。
- `oj_server.cc` 新增 `GET /api/recommend?count=N`（1..6，默认 3），返回
  `{"code":0,"data":[{number,title,star}]}`，并加 `Cache-Control: no-store`（否则浏览器
  会把推荐结果缓存住，"换一批"点了没反应）。
- `wwwroot/index.html` 的"练习推荐"改为 `fetch('/api/recommend?count=3')` 渲染，带"换一批"按钮；
  页面可见时每 20 秒自动换一次（`document.hidden` 时不请求），失败显示"题目暂时取不到"。
  首页是静态文件，因此**不能**出现 ctemplate 占位符——脚注写死即可。

**3）页面重写范围**

| 文件 | 版式 |
| --- | --- |
| `wwwroot/index.html` | hero + 示例卡 + 练习推荐（动态）+ 练习流程 |
| `templatehtml/all_questions.html` | hero + 搜索/难度/排序 toolbar + 题表 + 空态 + 计数 |
| `templatehtml/one_question.html` | 左题面右编辑器（ACE）+ 判题中轮询 + "查看提交详情" |
| `wwwroot/login.html` / `register.html` | 两栏 `.auth` + 右侧场景区 |
| `templatehtml/submissions.html` | hero + 筛选 toolbar + 题表 + 空态 + 统计 |
| `templatehtml/submission.html` | 返回 + hero（结论胶囊）+ 摘要六项 + 代码/输出两栏 |
| 管理端 6 页 | 概览入口卡、题目管理九列表、题目表单、用例 `<details>` 编辑、用户表、日志筛选 |

全站删掉了 `href="#"` 的"竞赛/讨论/求职"占位链接；管理分区导航降级为 `admin-tabs` 细栏，
后台不再有第二套顶栏（这是第 34 节"导航栏不切换"要求的延续）。

### 35.3 踩坑

1. **ctemplate 不支持 `{{^section}}`**：`submissions.html` 的空态最早写成 `{{^submission_list}}`，
   渲染时直接报 `Illegal name in template` 并把整页打成 500。空态一律改成普通 `hidden` 元素
   交给前端 JS，或用 C++ 侧 `AddSectionDictionary("no_xxx")` 正向挂。
2. **模板改完必须重启 oj_server**：ctemplate 按文件名缓存已解析模板，改完文件不重启还是旧页面
   （这次"一致性检查通过"的文案改了却没生效，就是踩在这）。
3. **`status_class_ok` 这类"拼出来的 section"不存在**：模板里写 `{{#status_class_ok}}` 不会报错，
   只是永远不展开。改成 `class="status-{{status_class}}"` + CSS 兜住两种取值。
4. **jQuery 不能省**：新页面都用原生 JS，但 `navbar.js` 依赖 `$`，每个页面仍必须在
   `navbar.js` 之前引 jQuery，否则导航栏登录态不刷新。

### 35.4 验证

`make clean && make` 通过；重启后确认只有一个 listener。冒烟：

- 公开页 `/`、`/all_questions`（13 行）、`/question/1`、`/question/13`、`/login.html`、`/register.html`、
  `/submissions`（50 行）、`/api/recommend` 全部 200；
- 管理页（`admin01`）`/admin`、`/admin/problems`（13 行 + 自检通过）、`/admin/problems/new`、
  `/admin/problems/13/edit`、`/admin/problems/13/cases`、`/admin/users`、`/admin/logs` 全部 200；
- 回归：管理端 **114/114**、异步 **22/22**、同步（`OJ_ASYNC_JUDGE=0`）**60/60**；
  脚本里按旧 DOM 写的断言已同步更新（`class="idlink"` 行数、`class="pill v-`、`class="stdout"`、
  "共 13 道"、"个用户 · 第 1 / "）。

### 35.5 遗留

- 页面级 CSS 仍内联在各模板 `<style>` 里（与项目现有风格一致），公共组件才进 `oj.css`；
- 题库/提交记录的筛选都在前端做，数据量大了要改成服务端分页；
- 作答页仍是深色 ACE 主题，和浅色设计稿不完全一致，如需统一再单独改。

---

## 36. 第 36 轮：修好"提交/恢复"按钮失效 + 编辑器尺寸 + 提交记录服务端分页

### 36.1 为什么先查按钮

用户反馈"提交代码 / 恢复初始代码按键失效"。先看代码：两个按钮是
`<button onclick="submit()">` / `onclick="resetCode()"`，函数本身没问题，
那就只能是被**依赖脚本加载失败**拖死了。

`one_question.html` 引用的 ACE 带着 SRI：

```html
<script src="https://cdnjs.cloudflare.com/ajax/libs/ace/1.2.6/ace.js"
        integrity="sha512-6pN175El0JBwTC7epfZmGtPBFNTNY2mQeQK5Ks..." crossorigin="anonymous"></script>
```

实测把 CDN 上的文件下载下来算哈希：

```
ace:   sha512-Y/M43OHLyvSuqF2JuQU9RIerW7fH7i/h/7AokQPIXhoYiHIxKXYDCWcuyRSXiVCGGtnfYoIBklTZ4/t26Lrr/A==
tools: sha512-LSDVz84cb8h0gesexMc3rIqcPR7p2Fdyf4S/AjJJ7f7blmRG9pWNBi5AUIp5KNLJ+nUWOjfa2YLYNSinD+NhYA==
```

**和标签里写的完全对不上**。SRI 不匹配时浏览器会整段拒绝执行并报
`Failed to find a valid digest in the 'integrity' attribute`，于是 `ace` 未定义、
`ace.edit()` 抛错，`editor` 一直是 undefined，两个按钮点下去都是在访问
不存在的对象——按钮"失效"其实是一条链上的连锁反应，不是按钮自身的问题。

### 36.2 改法

1. **静态资源本地化**：`wwwroot/vendor/ace/`（`ace.js`、`ext-language_tools.js`、
   `mode-c_cpp.js`、`theme-tomorrow.js`、`theme-tomorrow_night.js`）与
   `wwwroot/vendor/jquery-2.1.1.min.js`，13 个页面的 `<script src>` 全部改成本地路径。
   顺带去掉了 SRI 哈希：文件已经同源托管，SRI 只剩"版本升级时忘了改哈希"的风险。
2. **初始化兜底**：`setupEditor()` 用 `try/catch` 包住 ACE 初始化；`window.ace` 不存在或初始化抛错时
   隐藏 `<pre id="code">`，插入一个同样高度的 `<textarea id="code-fallback">`，初始内容取自模板
   预置的 `{{pre_code}}`。`getCode()/setCode()` 统一读这两个后端，提交/恢复逻辑不关心用的是谁。
3. **事件绑定改为 `addEventListener`**，并且在脚本最后统一绑定——即使编辑器初始化失败，
   按钮也不会因为内联 `onclick` 指向未定义函数而变成哑键。
4. **登录/注册也顺手做了同样的加固**：原来 `onclick="doLogin()"` + `$.ajax`，现在改成
   浏览器原生 `fetch` + `addEventListener`，页面不再依赖 jQuery 的 Ajax（jQuery 只留给 `navbar.js`）。

### 36.3 编辑器尺寸

- 高度固定：`#code { height: 480px }`（窄屏 380px、手机 320px），不再随内容跳动；
- 宽度可拖：容器 `.editor-shell { resize: horizontal; overflow: auto; min-width: 360px }`，
  拖右下角只会改宽度，高度锁死；
- 拖动后 ACE 需要重新测量，用 `ResizeObserver` 调 `editor.resize()`；
- 主题由 `tomorrow_night`（深色）换成 `tomorrow`（浅色），与第 35 节的设计系统一致。

### 36.4 提交记录改为服务端分页

原来 `/submissions` 一次取最近 50 条，筛选全在前端——库现在 380+ 条，再多就没法看了。

- `submission_model.hpp` 新增
  `bool ListPage(int page, int page_size, const std::string &verdict, const std::string &keyword,
                 std::vector<SubmissionRow> *out, int *total)`
  —— 先 `SELECT COUNT(*)` 再 `LIMIT/OFFSET`，**两段共用同一套 WHERE**（否则会出现"共 3 页、第 3 页空白"）；
  关键词同时匹配提交号、题号、用户名和题目标题（`LEFT JOIN problem p ON p.number = CAST(s.question_number AS UNSIGNED)`）；
  越界页码在模型层夹回最后一页。
- `oj_control.hpp` 的 `AllSubmissions(page, verdict, keyword, html)` 固定每页 20 条。
- `submissions.html` 的筛选控件改成 `GET` 表单（`q` / `verdict`），翻页链接带上这两个参数；
  空态文案按"有筛选条件"和"一条都没有"分开。
- 回归脚本第 4 节加了分页/筛选断言（第 2 页 20 条、`verdict=WA` 页面里不出现 `v-AC`、无关键词命中显示空态）。

### 36.5 验证

- `make clean && make` 通过，重启后只有一个 8080 listener；
- 分页：`/submissions` 20 行、`?p=999` 夹到最后一页、`?verdict=AC` 只出 AC、`?q=zzz_not_matched` 出空态；
- 本地静态资源 `/vendor/ace/*`、`/vendor/jquery-2.1.1.min.js` 均 200；
- 用 jsdom 做了两组无头验证（脚本在 `/tmp/uicheck/`，不入库）：
  - 编辑器：**故意去掉 ACE**，验证兜底 textarea 出现、恢复按钮还原初始代码、提交按钮发出
    `/judge/N` 且请求体带着代码；
  - 登录/注册：空字段提示、失败回显服务端消息、按钮恢复、两次密码不一致提示，全部通过；
- 回归：同步 `judge_regression.sh` **64/64**、异步 **22/22**、管理端 **114/114**。

### 36.6 遗留

- `worker-c_cpp.js` 在 ACE 1.2.6 的 CDN 上不存在，语法检查因此跑在主线程（大文件会有轻微卡顿），
  后续要换新版 ACE 或接受现状；
- 提交记录的分页是 `COUNT(*) + OFFSET`，记录量到十万级要改成"按 id 游标"翻页；
- 题库页（13 题）仍是前端筛选，量级不大，暂不动。

---

## 37. 第 37 轮：编辑器定宽高 + ACE 升级到 1.43.2 + 时间戳时区修正

### 37.1 编辑器不再支持拖动

上一轮为了"宽度可调"加了 `resize: horizontal` + `ResizeObserver`，实际用起来是多余的：
提交框本来就在固定宽度的卡片里，拖动只能把编辑器挤窄。这一轮全部删掉，回到：

```css
.editor-shell { padding: 12px; }
#code, #code-fallback { display: block; width: 100%; height: 480px; }
```

高度仍是 480/380/320（桌面/窄屏/手机），宽度跟随列宽，**不提供任何拖动手柄**；
JS 里只留 `window.addEventListener('resize', ...)` 让 ACE 跟随窗口重排。删掉的东西：
`resize` 规则、`min-width/max-width`、`ResizeObserver` 分支、编辑器下方"可拖动调整宽度"的提示语。

### 37.2 ACE 从 1.2.6 升到 1.43.2

1.2.6 是 2015 年的版本，连 `worker-c_cpp.js` 都不提供（CDN 上 404），补全和语法检查都跑在主线程。
换成 1.43.2 后仍走本地托管（`wwwroot/vendor/ace/`），只保留用得到的文件：

| 文件 | 用途 |
|---|---|
| `ace.js` | 编辑器内核 |
| `mode-c_cpp.js` | C/C++ 语法高亮 |
| `theme-tomorrow.js` | 浅色主题 |
| `ext-language_tools.js` | 补全 |
| `ext-searchbox.js` | `Ctrl+F` 搜索框（新版默认不带，要单独引） |
| `snippets/c_cpp.js` | 代码片段（`enableSnippets: true` 会去按需加载） |

**踩坑**：升级后 jsdom 打开作答页报 `Could not load script: .../snippets/c_cpp.js`。
ACE 的代码片段是按需加载的，`enableSnippets` 打开就必须有这个文件，否则控制台一直报错；
把 `snippets/c_cpp.js` 一起放进 vendor 目录后干净了。

验证（jsdom 真实加载页面，不只看语法）：

- `ace.version === "1.43.2"`，`#code` 被 ACE 接管（元素带上 `ace_editor` 类），兜底 textarea 不出现；
- 通过 `ace.edit('code')` 拿到同一实例，改内容后点"恢复初始代码"能还原 → 按钮绑定有效；
- 页面无脚本错误；
- 再把 ACE 整个拿掉跑一遍，兜底路径的 7 条断言仍全过。

### 37.3 提交记录时间慢 8 小时

现象：页面显示的提交时间比本地时间早 8 小时整。

排查：

```
$ date                                        # 主机是 UTC
2026-11-18 16:25:08 UTC
$ mysql -e "select now(), @@session.time_zone"
16:25:08   SYSTEM        # 也就是 UTC
```

主机和 MySQL 都在 UTC，而 `submission.create_time` 用的是 `CURRENT_TIMESTAMP` 默认值、
`judge_time` 用 `NOW()`，写进库的就是 UTC 墙钟；页面又原样输出，东八区用户自然看到"慢 8 小时"。

修法分两层：

1. **代码层**：`db_conf.hpp` 新增

   ```cpp
   inline void ApplySessionTz(MYSQL *conn) { mysql_query(conn, "SET time_zone = '+08:00'"); }
   ```

   四个 model（user / submission / problem / admin_log）在 `mysql_real_connect` 成功后各调一次。
   之后 `NOW()`、`CURRENT_TIMESTAMP`、`NOW() - INTERVAL n SECOND`（worker 的 `ResetStale`）
   全都在同一时区里算，不会出现"自己写的时间比自己读的时间差 8 小时"。
2. **数据层**：`dp/007_fix_timezone.sql` 把历史数据整体 +8 小时（`submission.create_time/judge_time`、
   `admin_log.create_time`、`problem.create_time/update_time`）。

**幂等**：直接 `UPDATE ... +8 HOUR` 重复执行会加两次，所以脚本用一张 `schema_migration`
表记一次账：

```sql
UPDATE submission SET create_time = DATE_ADD(create_time, INTERVAL 8 HOUR) ...
 WHERE NOT EXISTS (SELECT 1 FROM schema_migration WHERE name = '007_fix_timezone');
INSERT IGNORE INTO schema_migration (name) VALUES ('007_fix_timezone');
```

顺带修了 `test/queue_model_test.cc`：它用 `mysql` 命令行改 `judge_time`，而命令行的会话时区是
SYSTEM（UTC），和应用的 +08 差了 8 小时，"10 分钟前"会变成"8 小时前"。改成先
`SET time_zone='+08:00'` 再 `UPDATE`。

### 37.4 验证

- 提交一次后 `select create_time, now()`：库里 `2026-11-19 00:27:29`，同一时刻 CLI 的 `now()` 是
  `2026-11-18 16:27:29`，页面显示 `00:27`，与 `TZ=Asia/Shanghai date` 一致；
- 回归：`queue_model_test` **8/8**、同步 `judge_regression.sh` **64/64**、
  异步 `async_regression.sh` **22/22**、管理端 `admin_regression.sh` **114/114**；
- ACE：jsdom 实测 1.43.2 正常初始化、无脚本错误，恢复按钮有效；去掉 ACE 后兜底路径仍通过。

### 37.5 遗留

- `time_zone='+08:00'` 是写死的偏移，没有处理夏令时（中国不用夏令时，暂时够用）；
  真正做到多时区要存 UTC、在展示层按用户时区换算；
- 数据库里历史 `admin_log`/`problem` 的时间已 +8，但若有外部工具直连 MySQL（会话为 UTC）
  写入数据，仍会出现时区混用，后续可考虑把服务器 `time_zone` 在 my.cnf 里统一掉。

---

## 38. 第 38 轮：机器时区修复后，撤掉代码里硬编码的 +08:00

### 38.1 先核对现在的系统时间

上一轮之所以在数据库里"硬加 8 小时"，是因为主机和 MySQL 都在 UTC：

```
（第 37 轮时的现场）
$ date                      -> 2026-11-18 16:25:08 UTC
$ mysql -e "select now()"   -> 16:25:08   @@session.time_zone = SYSTEM
```

本轮开头的实测：

```
$ date                 -> 2026-11-20 21:16:23 CST +0800
$ timedatectl          -> Time zone: Asia/Shanghai (CST, +0800)，System clock synchronized: yes
$ mysql -e "select now(), @@system_time_zone, @@session.time_zone"
                       -> 2026-11-20 21:16:23 | CST | SYSTEM
```

主机、RTC、MySQL 现在都已经是东八区，**系统时间正确**，所以代码里那句
`SET time_zone = '+08:00'` 已经和系统默认值一模一样，属于冗余。

### 38.2 撤掉代码里的硬编码

- `oj_server/db_conf.hpp`：删掉 `ApplySessionTz()`，连带删掉只为它引入的 `#include <mysql/mysql.h>`；
- `user_model.hpp` / `submission_model.hpp` / `problem_model.hpp` / `admin_log_model.hpp`：删掉
  `mysql_real_connect` 成功后的那一行 `ns_db::ApplySessionTz(&mysql_);`。

改完重编译、重启，验证新写入：

```
submission 1446 -> create_time = 2026-11-20 21:17:45
$ TZ=Asia/Shanghai date       -> 2026-11-20 21:17:45
```

时间对得上，说明现在完全靠系统时区就对了，不需要代码兜。

### 38.3 为什么历史数据没跟着减回去

需求里说"硬加的应该可以改回来"。代码那部分已经撤了，但**库里历史上那 8 小时不能减**，
否则会重新变成"慢 8 小时"。证据是同一行记录：

| 阶段 | `submission id=1406` 存的值 | 当时真实时间（东八区） |
|---|---|---|
| 迁移前（主机 UTC） | `2026-11-18 16:27:29` | `2026-11-19 00:27:29` |
| 迁移后（+8 小时） | `2026-11-19 00:27:29` | `2026-11-19 00:27:29` |

也就是说 `dp/007_fix_timezone.sql` 做的是"把存成 UTC 的值换算成东八区墙钟"，
和现在系统时区是东八区这件事是一致的；再减 8 小时就等于把正确的数据改回错的。

顺便澄清一个数字：当时偏移是 **8 小时**（UTC 与东八区整时差），不是 30 分钟——
如果观察到的是半小时级别的偏差，那是机器时钟本身没同步，和这里的数据无关
（现在 `timedatectl` 显示 `System clock synchronized: yes`、`NTP service: active`）。

如果哪天真要回到"库里存 UTC"，正确做法不是减 8 小时，而是
`dp/008_store_utc.sql` + 展示层按用户时区换算（ROADMAP 的 N7），要一次性改干净，不能只改一半。

### 38.4 回归与提交

- `queue_model_test` 里那条 `SET time_zone='+08:00'` 保留：测试不该依赖主机时区，
  显式指定更稳定（当前主机也是 +08，两边一致）。
- 全量：`queue_model_test` 8/8、同步 64/64、异步 22/22、管理端 114/114。
- `ROADMAP.md` 第八节遗留第 5 条改写：代码里已无硬编码时区，剩下的是"历史数据是一次性换算"这件事。

### 38.5 顺手修：异步回归脚本不再依赖别人先生成 payload

撤时区那轮跑 `async_regression.sh` 直接在第一条断言就挂了：

```
[FAIL] 响应不是入队形态：{"reason":"请求格式错误：缺少 code 字段","status":-1,"verdict":"SE"}
```

原因不是服务坏了，而是脚本一直用 `/tmp/oj_regress_payload/*.json` 当请求体，这些文件平时是
`judge_regression.sh` 先跑时生成的；隔了一天 `/tmp` 被系统清理，单独跑异步脚本就变成
`curl --data-binary @不存在` —— curl 不报错、直接发空 body，服务端于是回"缺少 code 字段"。

改成异步脚本开头自建 payload（`ac/wa/ce/acm_ac/slow` 五个），并用
`rm -rf /tmp/oj_regress_payload && ./test/async_regression.sh` 验证过：删掉目录后仍然 **22/22**。

教训记这里：**回归脚本不要依赖"另一次运行留下的副作用"**，要么自己造数据，要么在开头显式检查并给出
"请先跑 xxx"的报错——静默发空 body 是最难排查的那种失败。

---

## 39. 第 39 轮：N1 判题机横向扩容演练

### 39.1 目标

ROADMAP 第八节的 N1：确认"多台判题机"不是只存在于配置里，而是真的能分摊、能摘除、能自动回来。

### 39.2 怎么起第二台

生产形态用模板单元 `deploy/compile_server@.service`（实例名即端口）：

```bash
sudo systemctl enable --now compile_server@8082
```

本轮手上没有 root（`sudo` 要密码），所以验证时是用**当前用户**在 `/tmp/oj_scale_check/`
起了一个临时 8082 实例：同样的二进制、同样读 `conf/judge_token`、自己的 `temp/`。
它和 systemd 版只差运行身份，调度器看到的是同一个 `192.168.175.129:8082`，
所以分流/摘除/恢复的结论是有效的。

顺带在 `RequestBackend()` 里加了一行调度日志，排查"到底打到哪台"时不用再猜：

```cpp
m->IncLoad();
LOG(INFO) << "判题请求 -> " << m->ip << ":" << m->port << "（当前负载 " << m->Load() << "）\n";
```

### 39.3 结果

**① 分摊**：两台都在线时发 6 个并发提交，日志里各 3 条：

```
判题请求 -> 192.168.175.129:8081（当前负载 1..3）
判题请求 -> 192.168.175.129:8082（当前负载 1..3）
```

6 个全部 AC，总耗时 1.4 秒——单台并发上限是 4，6 个并发本来就要排队，两台正好摊平。

**② 故障切换**：直接 `kill` 掉 8082 后提交，请求报

```
[ERROR] 请求主机：192.168.175.129:8082 失败，底层错误码(Error Code): 2
当前离线主机：1
```

然后自动改选 8081 重试，用户侧拿到的是 AC（不是 SE），`/admin/machines` 里 8082 变成 `online:false`。

**③ 自动恢复**：把 8082 拉起来后约 5 秒，日志出现

```
[INFO] 判题机 192.168.175.129:8082 探测存活，已重新上线
[INFO] 自动恢复：1 台判题机重新上线
```

再发 4 个并发，两台各 2 个，全部 AC。

**④ 容量翻倍**：10 个"睡 1.5 秒"的提交（ACM 题 3 组用例，每个约 4.5 秒）全部判完、
没有一个返回"判题机繁忙"，总耗时 9.4 秒 ≈ 两批 × 4.5 秒；单台时是 4 个名额，两台正好 8 个。

### 39.4 发现的问题（不阻塞，但值得记）

最少负载策略在"负载相同"时总是选列表里第一台，所以：

- 一台机器**刚死、还没人请求过**时，它在 `/admin/machines` 里仍然显示 `online:true`，
  直到第一次被选中、连接失败才摘除；
- 同理，空闲时所有请求都落在 8081，8082 只有并发上来才用得上。

这两条不影响正确性（失败即摘除 + 重试），但"健康状态滞后"会让运维误判。修法是把探活扩展到在线机器
（周期探测 + 连续 N 次失败才摘除），属于 N4 观测性的一部分，先记着。

### 39.5 回归脚本

新增 `test/scale_check.sh`（11 项断言）：起临时 8082 → 校验两台在线 → 6 并发分摊 → 杀进程 →
校验仍能判题且列表变 1 台 → 重启 → 校验 10 秒内恢复 → 4 并发 → 清理。

脚本要求 `oj_server` 运行在**同步模式**（异步是单 worker 逐个认领，任何时刻只有一个请求在飞，
看不到分流），检测到 `PENDING` 会直接提示改启动方式。

### 39.6 回归

同步 **64/64**、异步 **22/22**、管理端 **114/114**、扩容自检 **11/11**。

## 40. 第 40 轮：N2 题目一致性事务化（暂存区 + 快照回滚 + 孤儿清理）

### 40.1 之前的问题

题目是"表 + 目录"两份数据，但写入没有任何事务边界：

| 操作 | 旧实现 | 中途失败的后果 |
|---|---|---|
| 新增题目 | `mkdir questions/N` → 逐个 WriteFile → Insert | 目录建了一半，用户在题表里看不到、磁盘上却有个残废目录 |
| 编辑题目 | 逐个 `write_atomic`（`.tmp` + rename） | 部分文件已经换成新内容、部分还是旧的；表更新失败也不回滚文件 |
| 孤儿目录 | 只能"看见"（P3 自检列出来） | 没有清理入口，只能手工 `rm -rf` |

关键点：**rename 是原子的，但"换一批文件"不是**。所以问题不在单个文件，而在"多文件 + 表"这个组合。

### 40.2 设计：暂存区（staging）+ 快照（backup）

新增 `const std::string kStagingDir = "./questions/.staging/"`（和题库同盘，才能 rename；`.` 开头，
`ListQuestionDirs()` 只认纯数字目录名，不会被当成题目）。

**新增题目**：语法检查 → 在 `.staging/new-N-pid/` 里把整道题写完整 → `MoveTree` 整体搬进
`questions/N/` → 最后 `Insert` 表。落库失败就把目录挪到 `.staging/failed-N-pid/`（留现场，不污染题库）。

**编辑题目**：

1. `CopyTree(questions/N, .staging/bak-N-时间戳-pid)` 先做完整快照；
2. 新内容写进 `.staging/upd-N-.../`（此时正式目录一个字节都没动）；
3. 逐个 `rename` 覆盖正式文件，**同时记到 `applied` 清单里**；
4. 表更新成功 → 收尾（acm 删 tail、func 删 cases、清理过期用例）；
5. 任何一步失败 → 按 `applied` 回滚：快照里有这个文件就复制回去，没有（本次新增的用例）就 `unlink`。

为什么回滚要"清单"而不是"整目录覆盖回去"：整目录覆盖会把"这次没动、但用户手工改过"的文件也冲掉；
按清单只还原自己动过的。

为什么先建 backup 目录（`EnsureDir(backup)`）再 CopyTree：`CopyTree` 会沿用源目录权限，
如果源目录恰好是只读的（回归脚本就是这么模拟失败的），建出来的快照目录也写不进去，回滚就没得用了。

### 40.3 孤儿清理

`AdminModel::CleanOrphans()`：复用 `ListProblems()` 的 `orphan_dirs`（磁盘有、表里没有），
整体 `MoveTree` 到 `questions/_deleted/orphan-<时间戳>/`（P6 的归档区），**不直接删**。

- 路由：`POST /admin/problems/clean-orphans` → 302 回列表页，结果放在 `?cleaned=` 里回显；
- 中文提示要 `EncodeQuery()` 编成 `%XX` 再拼进 `Location`，否则 httplib 会按原字节发出去；
- 只有真的搬了目录（或清了暂存残留）才写一条 `clean_orphans` 审计，避免刷日志；
- 页面按钮只在 `has_orphans` 时出现（`{{#has_orphans}}`），确认框写明"归档后可以手工找回来"。

`AdminModel::CleanStaging(older_than_sec)`：清 `.staging/` 里超龄（>1 天）的残留，
比如进程被 kill 时留下的 `upd-*`。手动清理孤儿时顺带跑一次。

### 40.4 踩的坑

1. **`WriteAll(dir, ...)` 期望 `dir` 以 `/` 结尾**（内部是 `dir + name` 直接拼接）。传 `staging` 而不是
   `staging + "/"` 时，文件被写成 `.staging/upd-13-...-piddesc.txt` 这种"前缀当目录名"的怪路径，
   而且因为父目录存在，写文件居然是成功的——错误要等到后面 rename 才发现。
2. **`UpdateProblem` 忘了 `EnsureDir(staging)`**：`RemoveTree(staging)` 之后没重建，`WriteAll` 直接失败，
   表现为"换了 staging 之后所有编辑都 400"。
3. 回归里模拟"写失败"不能只靠语法检查失败（那是最前面一步，测不到 rename/回滚）。要 `chmod 555` 题目目录，
   让 rename 在**第 3 步**失败，才真正验证到"回滚清单"。
4. 用 `curl --data-urlencode 'header@文件'` 传多行代码时，第一次手写多行字符串把 `};` 和 `int main()`
   接串了，报 `error: redefinition of 'int main()'`——测管理端表单时优先用 `@文件`，别手拼。

### 40.5 回归

`test/admin_regression.sh` 新增第 15 节 9 项（清理按钮出现/页面点名孤儿/旧孤儿不再提示/302/目录移走/
归档落位/清理后不再提示/暂存区无残留/只读目录下编辑不落盘）：**123/123**。
异步 **22/22**、同步 **64/64**。

## 41. 第 41 轮：N3 判题机隔离加固（Landlock 文件系统白名单）

### 41.1 为什么还要加一层

`ojrun` 降权解决了"用户代码和服务同用户"的问题，但它只回答"能不能碰到这个文件"，不回答
"这个文件本来就不该出现在用户程序的可见范围里"。典型缺口：`/proc/self/*`、`/etc/*`、
世界可读的源码/配置副本、以及**任何一个权限配错**的目录。用户代码是系统里最不可信的输入，
所以再加一层"进程自己给自己上锁"的内核沙箱。

选 **Landlock** 而不是容器/seccomp 的原因：非特权即可用（配合 `PR_SET_NO_NEW_PRIVS`）、
不需要镜像、不需要 root、不需要改部署形态，一次 syscall 就能把一个白名单套在子进程上。

### 41.2 白名单

| 路径 | 权限 | 为什么需要 |
|---|---|---|
| `/usr` `/bin` `/sbin` `/lib` `/lib64` | 读 + 目录遍历 + 执行 | 动态链接器、libstdc++、g++ 与 `as`/`ld` |
| `/etc` | 只读 | `ld.so.cache`、`nsswitch.conf`、locale/时区 |
| 本次运行的 `temp/` | 全部 | stdin/stdout/stderr、相对路径写文件、可执行文件本身 |
| `/dev/null` `/dev/zero` `/dev/urandom` `/dev/random` | 读 + 写 | 常规程序习惯；不放开会在 `fopen("/dev/urandom")` 上莫名失败 |

其余一律 `EACCES`，包括 `/proc`、`/tmp`、题库目录、`oj_server/`、`conf/judge_token`。

### 41.3 实现

新增 `compile_server/sandbox.hpp`（header-only，`ns_sandbox`）：

- `Abi()`：`syscall(444, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION)` 探测，结果静态缓存。
  Ubuntu 5.15 返回 **abi=1**；系统头文件里还没有这些常量，所以 syscall 号与权限位在本文件里自定义。
- `Restrict(rw_dir, err)`：建 ruleset（`handled_access_fs` = ABI1 全部 13 位）→ 逐条
  `landlock_add_rule(PATH_BENEATH)` → `prctl(PR_SET_NO_NEW_PRIVS)` → `landlock_restrict_self`。
- 运行侧：`run.hpp` 的 `SandboxChild()` 里新增第 5 步，在 `chdir`/`no_new_privs` 之后、`exec` 之前调用；
  失败直接 `_exit(125)`（**不跑**没上锁的程序），`CodeToDesc` 里 125 翻译成
  "运行环境初始化失败（沙箱未能启用）"。
- 编译侧：`compile.hpp` 的子进程同样上锁（g++ 也会被 `#include "/path/secret"` 当读文件原语用，
  报错信息会原样回传给提交者），并把 `TMPDIR` 指向 `temp/`，否则 g++ 的中间文件落在 `/tmp` 被拦住。

开关：`OJ_LANDLOCK=0`（或 `off`）关闭；默认"内核支持就开"。启动日志会打印
`[INFO] 文件系统沙箱: landlock(abi=1)`，不支持的核打 `[WARN]`（此时仍只剩 uid/目录权限隔离）。

### 41.4 验证

**直连判题机**（临时实例 8099，同一份二进制、自己的 temp）：

| 用例 | 期望 | 实测 |
|---|---|---|
| 读 `/proc/self/status` | 拒绝 | `PROC_DENIED` |
| 写 `/tmp/oj_sandbox_escape.txt` | 拒绝 | `WRITE_OUTSIDE_DENIED` |
| 读 `oj_server/user_model.hpp` | 拒绝 | `SECRET_DENIED` |
| 在 temp 内写 `local.txt` 再读回 | 允许 | `TEMP_RW_OK` |
| 普通 a+b（`3 4` → `7`） | 正常 | `0` + `7` |

**走完整链路**：把 `oj_server/conf/service_machine.conf` 临时指向 8099、`OJ_ASYNC_JUDGE=0` 起 oj_server，
`OJ_RUNNER=http://127.0.0.1:8099 ./test/judge_regression.sh` → **67/67**（新增 6.2 节 3 条）。
验证完把 conf 改回 8081/8082，异步回归 **22/22**。

> 注意：生产 8081 仍跑旧二进制，要 `sudo systemctl restart compile_server` 之后 `judge_regression.sh`
> 才是 67 项；没重启时新加的三条会失败，这是"代码已改、进程未换"的正常现象。

### 41.5 踩坑

1. **脚本里 `RUNNER` 写死 `http://127.0.0.1:8081`**：新加的 6.2 节绕过 oj_server 直连判题机，
   于是它打到了没重启的旧进程，三条断言全"通过不了"（`PROC_OK`）——但同一个 payload 手工打 8099
   是 `PROC_DENIED`。改成 `RUNNER="${OJ_RUNNER:-...8081}"` 才能对着临时实例验证。
2. **占位符替换把结果字符串也替换了**：用 `.replace("SECRET", path)` 生成本地路径，
   连 `printf("SECRET_DENIED\n")` 里的 `SECRET` 一起换掉，断言文本变成 `<path>_DENIED`。
   改成唯一占位符 `__SECRET_PATH__`。
3. **第 14 节身份断言取错了进程**：`ps -o uid= -C compile_server | head -1` 取的是"第一个"判题机，
   指向 8099 时拿到的是生产 998、用户程序是 1000，误报不一致。改成按 `$RUNNER` 的端口
   `ss -lntpH "sport = :$PORT"` 找 listener 的 pid，再读 `/proc/<pid>/status` 的 `Uid:`。
   顺带把"工作目录等于 repo temp"放宽成"等于 `$TEMP_ABS` 或以 `/temp` 结尾"，临时实例也能用。
4. 内核 5.15 只有 ABI 1：`REFER`（ABI 2）、`TRUNCATE`（ABI 3）都不支持。也就是说
   "把已有文件改名为白名单外路径"和"截断已有文件"这两类操作目前仍受普通权限约束，
   升级内核后才谈得上。这一点写进遗留，不假装覆盖。

5. **两个 oj_server 同时绑 8080（真实事故）**：部署后跑回归，第 1.5 节探测说"同步"，
   第 2 节却有 16 条拿到 `PENDING`。原因是重启时没杀掉旧进程：httplib 在 Linux 给监听 socket
   设了 `SO_REUSEPORT`，两个进程能同时 listen 8080，内核按连接分给任意一个——探测打到了同步实例，
   判题打到了异步实例。确认方式：`pgrep -ax oj_server` 两个 pid、`ss -lntpH 'sport = :8080'` 两行。
   处理：kill 到只剩一个再跑。**防复发**：`judge_regression.sh` / `async_regression.sh` 第 0 节
   都加了"发现多于一个 oj_server 直接 [STOP] 并打印进程列表"，不再让这种环境问题伪装成代码 bug。

### 41.6 回归

- 完整链路（临时实例）：**67/67**
- 部署后（systemd 重启、单实例、同步模式）：**67/67**
- 异步（生产默认）：**22/22**
- 管理端：**114/114**（本轮未触碰管理端代码，跑一遍确认没有连带影响）

### 41.7 遗留

1. 只有文件系统白名单，没有 seccomp（网络、`fork` 炸弹、`ptrace` 等仍靠 rlimit 和 uid 兜着）——
   N3 的"按需上 seccomp"留作后续。
2. ABI 1 不覆盖 `REFER`/`TRUNCATE`，见 41.5-4。
3. `/etc` 整目录只读，是可用性与最小权限的折中；真要收窄得逐个文件放行（`ld.so.cache`、`localtime`、`nsswitch.conf`）。
4. 编译侧同样上锁后，**题库的 `header.cpp` 里不能再用绝对路径 include 仓库内的文件**（本来就该自包含）。

## 42. 第 42 轮：N4 观测性（运行指标页 + 周期探活 + 并列轮转）

### 42.1 为什么先做观测

前面几轮都是"加能力"，但判断加得对不对，全靠翻日志和手工发请求。三件事必须先变得可看见：
队列有没有积压、一次判题到底花多久、判题机现在到底活着几台（而不是"上次请求时还活着"）。
顺带把 N1 留下的两个坑一起填上。

### 42.2 改了什么

**一、指标页 `/admin/metrics` + JSON `/admin/metrics.json`（管理员）**

| 指标 | 来源 | 说明 |
|---|---|---|
| 待判题 / 判题中 / 累计判完 / 总提交 | `submission.state` 计数 | 分成"入队未认领"和"已认领在跑"，积压到底卡在哪一段一眼能看出来 |
| 近 1 小时判完条数 / 平均耗时 / 峰值耗时 / 平均内存 | `COUNT/AVG/MAX` on `time_ms`、`memory_kb` | 只统计 `state='done'`，时间口径是 CPU 时间（与 S9 一致） |
| 判题机地址 / 在线状态 / 当前负载 / 连续探活失败次数 | `LoadBlance::Snapshot()` | `fail_streak` 是这次新加的，能解释"为什么刚被摘掉" |

- 数据由 `Control::Metrics()` 组装（只读，不动调度状态），`admin_control` 通过构造时传入的
  `metrics_json_` 回调取 JSON 再渲染 —— 管理端不需要 include `oj_control.hpp`，依赖方向保持单向。
- 统计失败时字段填 -1，页面上显示 `—`（而不是 0）：**"没查到"和"确实是 0"必须能区分**，
  否则会把人引向"队列空了"的错误结论。
- JSON 端点带 `Cache-Control: no-store`，方便以后直接挂监控抓取。

**二、周期探活：在线机器也探（修 N1 的"死机仍显示在线"）**

- `LoadBlance::ProbeAll()`：一次取全部机器（在线 + 离线）的快照 → 释放锁 → 逐台 `GET /hello`
  → 重新加锁回写。探测阶段**绝不能持锁**，否则会卡住 `SmartChoice`（每次超时 2 秒）。
- 判定带阈值：在线机器**连续 2 次**失败才摘除（`kFailThreshold`），单次抖动不至于让两台机器互相摘除；
  离线机器探测成功立即回池。`Machine::fail_streak` 实现为锁内自增/清零。
- 后台线程从"每 5 秒扫离线机器"改成"每 5 秒探全部机器"，状态有变化才打日志，避免刷屏。

**三、负载并列时轮转（修 N1 的"总选第一台"）**

`SmartChoice()` 先找最小负载，再在"同样最小"的机器里从 `rr_`（`std::atomic<size_t>`）开始轮转。
以前 `idle` 时永远压 8081、8082 只是备胎，这也正是"8082 死了没人发现"的另一半原因。

### 42.3 验证

| 场景 | 结果 |
|---|---|
| 指标页 / JSON | 200；JSON 含 `queue{ pending/judging/done/total }`、`recent{ count/avg_time_ms/avg_memory_kb/max_time_ms }`、`machines[]`、`server_time` |
| 权限 | 匿名 401、普通用户 403（HTML 与 JSON 一致） |
| 判断死机（**不发任何判题请求**） | 杀掉 8082 后 ~10 秒，`online` 变 `false`、`fail_streak=2`，日志 `连续 2 次探活失败，已摘除` |
| 恢复 | 重启 8082，~5 秒内 `online` 回 `true`、`fail_streak=0` |
| 并列轮转 | 两种机器都空闲时连发 4 次，日志依次 `8081 → 8082 → 8081 → …`（以前全是 8081） |
| 回归 | 管理端 **131/131**（新增第 16 节 8 条）、扩容自检 **12/12**（新增"不发请求也能发现死机"）、同步 **67/67**、异步 **22/22** |

### 42.4 踩坑与取舍

1. **`fail_streak` 的锁顺序**：`ProbeAll` 持 `LoadBlance::mtx` 时调 `Machine::NoteProbe()` 会再拿
   机器自己的锁。顺序固定为"先 LoadBlance::mtx、后 Machine::mtx"（`SmartChoice` 里本来就是这个顺序），
   没有反向路径，所以不会死锁 —— 但新增涉及机器状态的代码必须守住这个顺序。
2. **阈值用 2 而不是 1**：探活是 1 秒连接 + 2 秒读超时，偶发网络抖动很常见；阈值 1 会在抖动时把
   唯一健康的机器摘掉，用户立刻看到"判题服务不可用"，代价远大于"多等 5 秒发现死机"。
3. **指标页刷新频率**：页面每次打开都现查库（`COUNT`/`AVG` 各一次）。数据量到百万级后
   `COUNT(*)` 会明显变慢，届时要么加缓存、要么改成定时采样写 `metrics` 表（记进遗留）。
4. **`recent` 窗口固定 1 小时**：更长的趋势需要时序存储，现有表结构不适合做"按分钟聚合"，
   暂时不硬做。

### 42.5 遗留

1. 指标不落库、不留历史，只能看到"此刻"和"近 1 小时"，没有曲线。
2. 没有对外暴露的 `/metrics`（Prometheus 格式），监控系统要接得自己加。
3. `Stats()` 用的是 `create_time` 过滤（提交时间），不是"判完时间"；长队列下会把排队时长算进去。
   要精确得在 `Finish()` 里记 `judge_finish_time`。
4. 探活只验 `GET /hello`（不校验 token），所以"token 配错"仍会被判成"机器活着"，要到真正判题才暴露。

## 43. 第 43 轮：N5 题库服务端筛选/分页 + 标签体系

### 43.1 为什么现在做

题库页从 S4 起就是"一次返回全部题目、前端用 JS 过滤"。13 道题时确实快，但它有三个硬伤：
数据量一大首屏就重、URL 分享出去复现不了同一屏、标签功能根本没地方挂。
`problem.tags` 从 P2 就预留了，一直空着 —— 这轮把它接上，同时把筛选/分页收回服务端。

### 43.2 标签：存什么、怎么归一化

- 存储形式固定为 **`逗号分隔、不带空格`**（如 `哈希表,链表,设计`）。题库筛选用的是
  `FIND_IN_SET(tag, REPLACE(tags,' ',''))`，存法不规范就会漏 —— 所以写入时必须归一化，
  不能指望管理员手打不出空格。
- `admin_control.hpp` 新增 `NormalizeTags(raw, &out, &err)`：按逗号切 → trim → 去空 → 去重 →
  校验"单个 ≤16 字节、最多 8 个、总长 ≤120" → 用逗号拼回。空标签直接存 `''`。
- 新建/编辑两条路都过这个函数；`problem_model.hpp` 的 `Insert`/`Update` 都带上 `tags`。
- 编辑页、表单都加了标签输入框（提示"逗号分隔"），视图新增 `f_tags` 回填变量。

### 43.3 服务端筛选 + 分页

`problem_model.hpp` 新增：

```cpp
bool ListPage(const std::string &keyword, const std::string &star, const std::string &tag,
              int page, int page_size, std::vector<Problem> *out, int *total);
bool DistinctTags(std::vector<std::string> *out);
```

- `WHERE status = 0` 起步；关键词同时匹配 **题名 LIKE** 和 **题号精确相等**（只有纯数字时才加题号条件）。
  为什么不做 `number LIKE '1%'`：搜 "1" 会把 10、11、12、13 全带出来，用户只是想找第 1 题。
- 标签用 `FIND_IN_SET`；难度用 `star =`。
- 先 `SELECT COUNT(*)` 再 `LIMIT/OFFSET`，**两段共用同一个 WHERE 字符串**（和提交记录分页同样的教训：
  两段分开拼必然会漂移，出现"共 3 页、第 3 页空白"）。
- 页码在 SQL 层夹到 `[1, max_page]`，`?p=999` 落到最后一页而不是空表。
- 每页 20 条（`Control::kAllPageSize`）。

视图 `AllExpandHtml` 的签名从"一整个 vector"变成
`(rows, keyword, star, tag, page, max_page, total, all_tags, html)`：
- 回填 `keyword`、难度下拉的选中项（`sel_all/sel_easy/sel_medium/sel_hard` 四个正向 section）、
  标签下拉（`tag_list` 每项带 `selected`）；
- `query_suffix` 把当前筛选条件拼成 `&q=…&star=…&tag=…` 交给"上一页/下一页"，
  **翻页不丢条件**（这也是提交记录分页踩过的坑，直接复用写法）；
- 空结果挂 `no_result` section（ctemplate 没有 `{{^section}}`，只能正向挂）。

路由 `/all_questions` 解析 `q/star/tag/p`，全部当字符串处理、非法值当"不过滤"，不因为 URL 被手改就 500。

题目详情页：`OneExpandHtml` 把 `q.tags` 拆开，渲染成一排可点的胶囊，
链接就是 `/all_questions?tag=…`（点标签直接看同类题）。`Question` 结构体因此加了 `tags` 字段。

### 43.4 数据

`dp/008_seed_tags.sql`：给已有 13 道题补初始标签（数学/数组/字符串/链表/二叉树/动态规划/二分查找/哈希表/回溯/设计…），
`UPDATE ... WHERE (tags IS NULL OR tags = '')`，可重复执行且不会覆盖管理员后来改的内容。

### 43.5 验证

| 场景 | 结果 |
|---|---|
| `?tag=动态规划` | 共 2 道（第 5、10 题），不夹带无关题 |
| `?q=13` | 共 1 道，只有 A+B 问题 |
| `?q=1` | 只出第 1 题（`10/11/12/13` 不出现） |
| `?q=zzz_not_exist_7c1` | 空态"没有找到匹配的题目" |
| `?star=困难` | 1 道（LRU 缓存） |
| 25 条测试数据 + `?tag=测试` | 第 1/2 页，下一页链接带 `&tag=%E6%B5%8B%E8%AF%95` |
| 23 条测试数据 | 2 页；`?p=999` 夹回第 2 页 |
| 编辑标签 `' 哈希表 , 链表 ,, 设计 ,哈希表 '` | 302，库内变 `哈希表,链表,设计` |
| 单个标签超 16 字节 | 400 + "标签「…」过长（单个上限 16 字节）"，库里旧值不动 |
| 回归 | 管理端 **138/138**、同步 **75/75**、异步 **22/22** |

### 43.6 踩坑

1. **Makefile 又坑了一次**：`oj_server` 的依赖只写 `oj_server.cc`，改完 `.hpp` 直接 `make` 会说
   "up to date"，跑起来还是旧逻辑（页面没标签、编辑页不回填）。必须 `make clean && make`。
   这毛病 S1 就记过，这次又踩 —— 以后改头文件一律 clean。
2. **表单字段白名单**：`oj_server.cc` 里 create/update 用 `const char *keys[]` 逐个取参数，
   我加了输入框却没把 `"tags"` 加进这个数组，结果 `Field(form,"tags")` 永远是空串，
   **保存一次就把已有标签清空了**（而且返回 302，看起来完全成功）。凡是"新加表单字段"，
   必须同时改：模板 → 视图回填 → 路由 keys → 模型 SQL，四处缺一不可。
3. **bash case 模式里的引号**：`*"name="tags""*"$tags_before"*` 经过 python 写文件后变成
   `*"name="tags""*…`，引号被吃掉，模式实际是 `name=tags*…`，永远匹配不上。
   断言里带引号的 HTML 片段要用单引号包：`*'name="tags"'*"$tags_before"*`。

### 43.7 遗留

1. 题库页现在每次请求都查两次库（COUNT + 列表）+ 一次标签；13 题无所谓，上千题后要给
   `DistinctTags` 加缓存或单开一张 tag 表。
2. 标签是自由文本，没有"标签字典"：管理员打错一个字就多一个"标签"（如 `数组` vs `数组 `）。
   归一化只解决空格/重复，解决不了错别字 —— 后续可以考虑做标签选择器。
3. 搜索只匹配题名与题号，不搜题面正文（全文检索要上索引，暂时不做）。
4. 分页大小固定 20，没有"每页 N 条"的选项。

## 44. 第 44 轮：文档阶段回归 + 两处 UI 回归修正

### 44.1 为什么做这一轮

不是加功能，是把"文档写的"和"代码实际的样子"重新对齐一遍。从 N1 到 N5 连续五轮都在加东西，
每次只更新了 ROADMAP 的局部段落，时间一长就会留下互相矛盾的句子 —— 比如遗留清单里还写着
"题库仍是前端筛选""没有监控指标""多判题机只是配置上支持"，而这三件事在 N1/N4/N5 里都已经做完了。
文档说错了比代码写错更麻烦：后来的人会照着文档去"修"一个已经不存在的问题。

顺带修两处前端回归，都是我在 N5 / 前端改版里改出来的。

### 44.2 文档修正清单

| 文档 | 原来的问题 | 现在 |
|---|---|---|
| `ROADMAP.md` 顶部进度 | 停在"第 40 轮 N2"，断言数还是 64/123 | 补上 N3/N4/N5 三轮，断言数改为 75/138/22/8/12 |
| `ROADMAP.md` §1.2 | 标题写"现存问题"，读起来像当前状态 | 改成"基线问题清单（2026-11-13 快照，仅作对照）"，并说明已逐条解决、不要再往里追加 |
| `ROADMAP.md` §8.1 | 能力表只到管理端/前端，N1–N5 没体现 | 增加"扩容与容灾/数据一致性/隔离/可观测/题库组织"五行 |
| `ROADMAP.md` §8.2 | 7 条遗留里 5 条已经做完 | 重写为当前仍存在的 7 条（离线回归、时区、指标不落库、无缓存/标签字典、探活不验 token、搜索范围、隔离等级） |
| `ROADMAP.md` S12 可选池 | "管理端 CRUD""题目搜索/标签/分页"仍列在待做 | 划线并标注已完成阶段（P3–P7 / N5） |
| `README.md` 测试 | 写"60 项"，没有管理端回归入口 | 75 项；补 `admin_regression.sh`（138 项）一行 |
| `README.md` 进度 | 待做里还写着"用户角色与题目管理""Landlock 白名单" | 改为"已完成"，待做只剩 N6/N7；新增"已知限制"小节 |
| `FRONTEND_STYLE.md` | "只有题库这类小体量列表才允许前端筛选" | 改为"所有列表一律服务端筛选"，前端筛选仅限静态小卡片 |
| `FRONTEND_STYLE.md` 组件表 | 没有 `.tag`，也没说工具条按钮怎么写 | 补 `.tag/.tags` 与 `.toolbar-actions` 两行 + 工具条按钮写法 |

### 44.3 回归一：题库「筛选」「重置」没有按钮样、颜色丢了、还对不齐

根因是我在 N5 改题库页时**复用了 `.filter` 这个类**：

- `.filter` 是给"全部 / 简单 / 中等 / 困难"那种**无边框分段筛选**设计的（`border:0; background:none`），
  拿它当提交按钮，自然没有按钮外观 —— 用户看到的"失去 UI"就是这个。
- 「重置」是 `<a class="filter">`。`<a>` 默认是行内元素，`.filter` 里虽然写了 `min-height:36px`，
  行内元素不吃 `min-height`，于是它既没有高度也跟旁边的 `select` 对不齐；
  另外 `.filter` 只设了 `color: var(--oj-muted)`，落在 `<a>` 上时和右键/默认链接样式打架，
  看起来就是"字体颜色丢了"。
- 对齐还有第三个原因：两个下拉各自带 `margin-left:auto`（那是只有"搜索 + 排序"两件套时的写法），
  加进第三、第四件控件后，第一个下拉就把后面全推到右边，按钮被挤到下一行。

修法：

```html
<div class="toolbar-actions">
    <button class="btn primary" type="submit">筛选</button>
    <a class="btn" href="/all_questions">重置</a>
</div>
```

新增 `.toolbar-actions { display:flex; align-items:center; gap:8px; margin-left:auto; }`，
两个下拉去掉 `margin-left:auto`（只留 `.sort-control` 的排列）。`.btn` 本来就是
`inline-flex + min-height:38px`，和 `select` 同高，所以三者自然baseline对齐。

**教训**：`.filter` 只用于"当前选中项高亮"的分段控件；凡是"点了会提交/跳转"的，一律 `.btn`。

### 44.4 回归二：标签胶囊里的字偏上

标签原来是页面内的局部样式：

```css
.tag { display: inline-block; padding: 2px 8px; border-radius: 999px; font-size: 12px; }
```

`inline-block` 的高度由"行盒 + 上下 padding"撑出来，中文的字面（em box 里的实际字形）
并不居中于行盒，于是看起来贴着上边。改成统一放在 `oj.css`：

```css
.tag {
    display: inline-flex;
    align-items: center;      /* 行盒垂直居中 */
    height: 22px;             /* 固定高度，不再靠 padding 撑 */
    padding: 0 9px;
    line-height: 1;           /* 去掉字体默认行高带来的上下偏移 */
    border-radius: 999px;
    ...
}
```

同时删掉 `all_questions.html` 与 `one_question.html` 里各自那份 `.tag` 覆盖——
同一个组件留两份样式，迟早会漂。现在题库表格、题目详情页的标签都走这一份。

### 44.5 验证

- 同步 `judge_regression.sh` **75/75**、异步 `async_regression.sh` **22/22**、管理端 `admin_regression.sh` **138/138**。
- 页面结构抽查：`/all_questions` 里出现 `class="toolbar-actions"`、`class="btn primary"`、
  `class="btn" href="/all_questions">重置`；`/question/5` 的标签是 `<a class="tag" href="/all_questions?tag=…">`，
  页面内不再有局部 `.tag` 规则。
- 模板改动后已重启 `oj_server`（ctemplate 按文件名缓存，不重启看不到新结构）。

### 44.6 遗留

1. 「全部标签」下拉的空选项没有 `selected` 标记，靠浏览器默认选中第一项兜着；
   如果以后把"全部标签"从第一位挪走，这里要补一个 `sel_all_tag` section。
2. 首页推荐卡片与题库列表用的是两套渲染（前者 JS、后者服务端），短期没问题，
   但"练习推荐"点进去以后没有"再换一批"的入口，只能回首页。

## 45. 第 45 轮：题库扩充到 140 题 + N6 离线判题回归

### 45.1 为什么做

题库原来只有 13 道题（1–12 函数式、13 一道 ACM），做练习/演示都撑不起来；而判题链路的回归
又必须依赖真实判题机（systemd、ojrun、g++），换台机器就没法验。这一轮同时解决这两件事：

1. 扩充题库到 140 题，覆盖多种题型与难度；
2. N6：用"假判题机"把 oj_server 的判题链路做成完全可离线回归。

### 45.2 题库扩充

**为什么新题全部用 ACM 模式**：函数式题要为每题写 `header.cpp` + `tail.cpp` 测试骨架，
题库一多就是成倍的模板劳动；ACM 只要"读 stdin、写 stdout"，判题侧已有逐组比对（S7/S8），
用例可以由参考答案直接跑出来。现有 12 道函数式题保持不动，新题一律 `mode=acm`。

新增工具都在 `tools/gen_bank/`：

| 文件 | 作用 |
|---|---|
| `SPEC.md` | 批次文件规范：字段、标签表、题面三段式、用例 3~6 组且首组等于样例、ref 必须完整可编译 |
| `check_batch.py` | 单批自检：字段/重名/题面段落/用例组数/首组等于样例；编译 ref、跑全部用例并比对；超时/超长输出报警 |
| `build_bank.py` | 合并批次、跨批查重、从 `MAX(number)+1` 编号、写 `questions/N/`、生成幂等 SQL、直接灌库、写 `manifest.json` |
| `bank_verify.py` | 端到端校验：按 manifest 把每题参考答案提交给真实判题链路，轮询到 `done` 后断言 AC |

出题方式是 5 个 subagent 并行，各写一个批次文件、各 26 题，主题按"数组/字符串/二分/DP/图树"分工，
每个 agent 自己跑 `check_batch.py` 修到全绿才交。

合并时发现 3 道跨批重名题（`合并所有重叠区间`、`滑动窗口最大值`、`最小覆盖子串`），
保留 batch_01 的版本、删掉另外两批里的重复项（批次文件里是 `dict(...)` 调用而不是字面量，
删除脚本用 `ast.Call` + `keywords` 定位，不能用 `ast.Dict`）。最终 **127 道新题，编号 #14–#140**。

结果：

```
题库现有最大题号 13 -> 编号 14..140
难度分布：简单 44  中等 47  困难 36
端到端判题校验：合计 127 题，AC 127 题，失败 0 题，用时 210.4s
```

第一次跑端到端校验时，脚本的轮询判断写成"verdict 不是 PENDING 就返回"，而排队中的状态
`state=judging, verdict=""` 也会满足条件，于是所有题被误判成失败；改成"只有 `state == done` 才取结果"。

### 45.3 N6：假判题机 + 离线回归

`test/fake_compile_server.py`：一个不编译、不跑的假判题机，按提交代码里的注释指令返回预设结果：

```
// @status: 0         单次接口的状态码
// @statuses: 0,1,152  批量接口每组的状态码
// @reason/@stdout/@stderr/@delay
// @http: 503          直接返回这个 HTTP 状态
```

它实现 `/hello`、`/compile_and_run`、`/compile_and_run_batch`，同样校验 `X-Judge-Token`。
`test/offline_regression.sh` 用它把 `conf/service_machine.conf` 临时指过去、以同步模式重启
`oj_server`，跑完成结论映射（AC/WA/CE/TLE/MLE/RE/SE）、后端 503 摘除、落库、判题机不可用快速失败，
退出时 `trap` 还原配置并重启回异步模式。**不依赖 g++、root、systemd。**

### 45.4 这一轮踩的坑

1. **假判题机只能监听 127.0.0.1 导致全判 SE**：`service_machine.conf` 里写的是局域网 IP
   （`192.168.175.129: 8099`），假服务器只 bind `127.0.0.1`，连接直接被拒；改成 `0.0.0.0` 才通。
2. **`rename` 又被环境挡成 EXDEV**：N2 的 `apply()` 直接调 `std::rename`，在 Landlock 沙箱里
   跨目录 rename 返回 `Invalid cross-device link`，编辑题目全 400。补了 `ProblemLifecycle::MoveFile`：
   `rename` 失败且 `errno == EXDEV` 时退化成"复制 + 删源"，其他错误照旧上报（否则会把回滚掩盖掉）。
3. **ACM 题没有 `tail.cpp` 刷 127 条警告**：`Reload()` 无条件读 `tail.cpp`；改成只有 `mode != "acm"` 才读，
   启动日志终于干净。
4. **断言写死了 13 题**：`admin_regression.sh` 里"题库页渲染 13 道""列表 13 行"、`judge_regression.sh`
   的"动态规划 2 道""困难 1 道"全部失效。统一改成**从库里数**（`select count(*) ... where ...`），
   题库再扩也不用改脚本。
5. **搜索框会回显关键字**：想断言"删掉的题搜不到"，不能判断页面里有没有标题（搜索框的 `value` 也有），
   要看"没有找到匹配的题目"这个空态。
6. **分页后新题不在第 1 页**：新题编号最大、排在最后；断言得用 `-G --data-urlencode "q=标题"` 搜索，
   不能只看 `/all_questions` 首页。
7. `pkill -f "fake_compile_server.py"` 会匹配到自己的命令行把自己杀掉（老毛病），杀测试服务用
   `pgrep -x python3` + `/proc/<pid>/cmdline` 过滤。

### 45.5 回归

| 套件 | 结果 |
|---|---|
| `tools/gen_bank/bank_verify.py` | 127/127 AC |
| `test/admin_regression.sh` | 138/138 |
| `test/async_regression.sh` | 22/22 |
| `test/judge_regression.sh`（同步） | 75/75 |
| `test/offline_regression.sh`（N6） | 12/12 |

### 45.6 遗留

- 题库每页固定 20 题、筛选每次两次查库（上千题时需要缓存或标签表）；
- 标签没有字典，管理员手输错别字会产生新标签；
- 只搜题号/题名，不搜题面正文；
- 假判题机覆盖的是"结论映射"，不覆盖编译/运行本身（那部分仍由真机回归保证）。

---

## 46. 第 46 轮：回收文档遗留（reason / truncated / NUL / 探活 token）

### 46.1 为什么先做"文档回归"

用户要求（原文）："现在完成了一个大的阶段，你现在可以回归文档，查看之前记录的缺陷还存在哪些
然后判断哪些可以修复，自行修复并做好测试、更新文档"。

把 `DEVLOG.md` 第 8/10/15/42/44 节、`ROADMAP.md` §8.2、`README.md`「已知限制」里记的遗留
逐条对着代码核了一遍，挑出四个"确实还在、且修起来不牵动架构"的：

| 遗留 | 出处在哪 | 现状 | 怎么修 |
|---|---|---|---|
| 提交详情页看不到 `reason`（第几组没过） | 第 10 节 S7 遗留 | 判题响应里有 `reason`，但 `Judge` 之后只留 `verdict/stdout/stderr`，落库也不存 | 加 `submission.reason` 列，落库 + 详情页 `notice` 块 |
| 输出被截断没有任何提示 | 第 15 节 S10-3 遗留 | `MakeResult` 里算了 `truncated`，但 `AddVerdict` 之后没人读；落库 16KB 截断完全静默 | 加 `submission.truncated` 列，详情页提示 |
| `MEDIUMTEXT` 里的 `\0` 会让 `std::string(row[i])` 提前截断 | 第 8 节 S5 遗留 | `GetById` 仍用 `std::string(row[i])` | 改用 `mysql_fetch_lengths` + 带长度的构造 |
| 探活只打 `/hello`，不校验 token | §8.2 第 5 条 / 第 42 节遗留 | `ProbeOne` 只 `GET /hello`，token 配错要等真判题才炸 | 判题机加 `/ping`（受 token 保护），探活时顺手打一次，不匹配只告警 |

顺手把第 44 节记的「全部标签」下拉没有 `selected` 也修了。

### 46.2 `reason` 与 `truncated`

`dp/009_add_reason_truncated.sql`（已执行）：

```sql
ALTER TABLE submission
    ADD COLUMN reason   VARCHAR(255) NOT NULL DEFAULT '' AFTER status,
    ADD COLUMN truncated TINYINT     NOT NULL DEFAULT 0  AFTER stderr;
```

- 旧行 `reason` 为空 → 详情页不显示提示块，历史数据不用回填。
- `Submission` 结构体加 `reason`、`truncated`；`Insert` 与 `Finish` 的签名都多两个参数
  （`Finish(..., const std::string &reason, ..., bool truncated)`），所有调用点跟着改。
- `reason` 落库前走 `TruncateUtf8(..., 240)`：判题机报错可能带整段 g++ 输出，`VARCHAR(255)` 装不下。
- `RecordSubmission` 里：

  ```cpp
  s.reason = value.get("reason", "").asString();
  s.truncated = value.get("truncated", false).asBool() ||
                s.stdout_text.size() > kMaxTextBytes ||
                s.stderr_text.size() > kMaxTextBytes;
  ```

  后两个条件很重要：判题机回传时按 1MB 截断（`truncated`），落库又按 16KB 再截一次，
  第二种情况判题机是不知道的，只能在 `RecordSubmission` 里按长度判断。
- 视图：`has_reason` + `has_truncated` 两个正向 section（ctemplate 没有反向 section，
  所以"有"才挂字典，模板里不用写条件）。

### 46.3 长文本里的 `\0`

`mysql_fetch_row` 返回的是 C 字符串指针，`std::string(row[i])` 遇到 `\0` 就停。
用户程序完全可以 `write(1, "A\0B\n", 4)`，之前详情页只会显示 `A`，后面的内容凭空消失。
修法是配合 `mysql_fetch_lengths` 拿真实字节数：

```cpp
unsigned long *lens = mysql_fetch_lengths(res_);
row.code.assign(rows[0], lens[3]);   // 不能用 std::string(rows[0])
```

光存下来还不够：NUL 直接写进 HTML 会让页面在 NUL 处被截断（浏览器当废字符丢掉），
所以视图里加了 `Printable()`，把除 `\t` `\n` 外的控制字节换成 `·`（UTF-8 `\xC2\xB7`），
再走 `HtmlEscape`。实测页面 0 个 NUL 字节，显示为 `A·B`。

**列顺序也跟着变了**（`GetById` 用的是下标，最容易错）：`reason` 插在 `status` 后、
`truncated` 插在 `stderr` 后，于是 `code=7 → 8`、`stdout=8 → 9`、`stderr=9 → 10`。
改完把 SELECT 列表和下标对了一遍才算数。

### 46.4 探活 token：`/ping`

`compile_server` 新增：

```cpp
svr.Get("/ping", [](const Request &req, Response &res) {
    if (!CheckJudgeToken(req, res)) return;          // 401
    res.set_content(R"({"status":0,"reason":"pong"})", "application/json;charset=utf-8");
});
```

`Machine::ProbeOne` 先打 `/hello`（确认活着），token 非空时再打 `/ping`：

- 401 → 打一条 `LOG(WARNING)`「在线，但 X-Judge-Token 不匹配」，**5 分钟节流**（static atomic + CAS）；
- **不改在线判定**：token 配错是部署事故，机器本身没死，把它标离线只会让所有提交报"判题服务不可用"，
  反而更难定位。告警 + 真判题失败时的 `401` 日志足够定位。

`test/fake_compile_server.py` 的 `/ping` 也按 token 校验，离线回归跑在两种实现上行为一致。

### 46.5 顺手：`全部标签` 的选中态

视图早就给了 `tag_all_sel` section，模板 `<option value="">全部标签</option>` 没用它，
于是"不限标签"时下拉框看起来像没选中任何东西。补上 `{{#tag_all_sel}} selected{{/tag_all_sel}}`。

### 46.6 踩坑

1. **改模板/改视图必须重启 `oj_server`**：ctemplate 按文件名缓存已解析模板，改完不重启，
   浏览器看到的还是旧页面（这轮又白跑一次验证）。
2. **`pkill -f "fake_compile_server.py"` 又把自己杀了**：命令行里带的字符串也会被匹配。
   杀测试进程统一用 `pgrep -x python3` + `/proc/<pid>/cmdline` 过滤。
3. **脚本挂住不是脚本逻辑，是后台进程没真正脱离**：`( cmd & )` 里的 `setsid` 在某些情况下
   仍然让 `oj_server` 成为脚本的直接子进程，脚本退出时它还在，于是通过管道读输出的
   `grep` 永远等不到 EOF，表现为"回归跑完但不返回"。改用 `setsid --fork`（父进程立即退出，
   子进程被 init 收养）后正常；这个坑在 `offline_regression.sh` 里出现了两次。
4. **打补丁的锚点要带真实缩进**：`oj_view.hpp` 里的成员函数是 4 空格缩进，我按 8 空格写
   `old` 字符串，`assert old in s` 直接失败（好在有 assert，不然又是一次"静默没改"）。

### 46.7 回归

| 套件 | 结果 |
|---|---|
| `test/judge_regression.sh`（同步） | **77/77**（新增 reason / 截断提示 2 条） |
| `test/async_regression.sh` | **22/22** |
| `test/admin_regression.sh` | **140/140** |
| `test/offline_regression.sh`（假判题机） | **12/12** |

### 46.8 遗留

- 生产环境的 `compile_server` 还是旧二进制，`/ping` 要 `sudo systemctl restart compile_server` 才生效
  （不重启也能跑，探活打 `/ping` 得到 404，不会误报）；
- `reason` 只留 255 字符（`TruncateUtf8` 到 240），超长的编译错误还是要去 `stderr` 看；
- 列表页没有"输出被截断"的标识，只有详情页有；
- 历史记录的 `reason` 是空串，属于正常现象。

## 47. 第 47 轮：账号闭环第一阶段（E0 身份模型 + E1 邮箱验证）

### 47.1 为什么做
成熟度评估里"账号体系"只打了 4 分，最扎眼的三个缺口：注册根本不要邮箱（`user.email` 一直没人填）、
没有改密码/找回密码、封禁虽然即时生效但账号生命周期不闭环。E0/E1 先把"注册 → 验证 → 可提交"这条线补上，
E2（找回/改密）有了 `token_version` 与 `email_token` 两张底牌之后可以随时接。

### 47.2 E0：身份模型（`dp/010_add_identity.sql`）
- 新表 `user_identity(id, user_id, type, value, verified, is_primary, create_time, UNIQUE(type,value), KEY(user_id))`；
  `user` 加 `token_version INT NOT NULL DEFAULT 0`、删掉 `email` 列（避免双写漂移）。
- `user_model.hpp`：`Register` 改成事务（`INSERT user` → `INSERT user_identity`，1062 分别映射"用户名已存在"与"邮箱已注册"）；
  所有单行查询收敛到 `FetchOneLocked(where)`，统一 `LEFT JOIN user_identity ... type='email' AND is_primary=1`，
  `User` 里的 `email/verified` 就是这个主邮箱的投影；新增 `SelectByEmail/SelectByAccount/EmailExists/BumpTokenVersion`。
  `ListUsers` 也改成 join，关键词同时匹配用户名与邮箱。
- `user_control.hpp`：注册必填邮箱并 `lower(trim)`；登录字段兼容 `username`/`account`，含 `@` 走邮箱；
  JWT 里加 `tv`（token_version），`CheckToken` 验签后再查库比一次 —— **改密/重置/降权后旧 token 立即失效**。
- 验证：邮箱登录、用户名登录、大小写邮箱注册撞 1006、旧 Cookie 在 `token_version+1` 后立刻 401。

### 47.3 E1：发信与验证
- `comm/CryptoUtil.hpp` 加 `Sha256Hex`；`oj_server/mail_sender.hpp` 提供 `MailSender`：
  `log` 后端（写日志，测试用）与 `curl` 后端（`mkstemp` 写信 + curl 配置，`fork/exec curl --config`，0600 临时文件），
  配置优先级 环境变量 > `conf/mail.conf` > 默认，`backend` 配错自动退回 `log`。
- `oj_server/email_model.hpp`：`email_token` 只存 `sha256(token)`；`Consume` 用一条
  `UPDATE ... SET used=1 WHERE token_hash=? AND purpose=? AND used=0 AND expire_time>NOW()` 原子防双花。
- `dp/011_create_email_token.sql`：`email_token(user_id, email, token_hash UNIQUE, purpose, expire_time, used, create_time)`。
- `user_control.hpp`：`SendVerifyMail`（24h、链接 `base_url + /verify-email?token=`）、`VerifyEmail`（成功页/失败页）、
  `ResendVerify`（60s 冷却、已验证拒绝）、`CanSubmit` 提交闸门。
- 路由：`GET /verify-email`、`POST /resend-verify`；`/judge` 在封禁检查之后加 403 `4004`；
  `/me` 返回 `email` 与 `verified`；`navbar.js` 对未验证用户弹右下角提示条 + "重发验证邮件"。
- 前端：注册页加邮箱字段（必填），登录页文案改"用户名或邮箱"。

### 47.4 关键决定
1. **提交闸门放行规则 = `email.empty() || verified || role==1`**：存量 5 个账号没有邮箱，一刀切会把自己锁死；
   新注册用户必有邮箱，所以这个豁免没有绕过口子。管理员始终可提交（避免策略把自己关在后台外）。
2. **发信失败不阻断注册**：邮件只是通知，失败落 `LOG(WARNING)`，用户可点"重发"。
3. **验证页不走上 ctemplate**：字符串拼极简 HTML，模板坏了也要能显示结果。
4. **令牌一次性 + 只存哈希**：库里泄了也换不出可用链接；`purpose` 区分 verify/reset，将来 E2 复用同一张表。

### 47.5 踩坑
- httplib 对**无 body 的 POST 直接返回 400**，`/resend-verify` 的 curl 测试必须 `-d ''`（否则看起来像业务 400）。
- `log` 后端第一版把正文原样打进日志，正文有换行 → 链接落在**下一行**，回归脚本按行 grep 取不到；
  改成把 `\n` 转义成字面 `\n`，一封邮件一行。
- 注册本身就算"发了一封"，注册后立刻点重发会命中 60 秒冷却（429）——这是预期行为，测试里把令牌
  `create_time` 往前拨 120 秒再验证重发成功。
- 异步判题的响应**没有** `code` 字段（只有 `status/verdict/state`），断言别照抄注册接口的 `code==0`。

### 47.6 测试
- 新增 `test/email_regression.sh`（22 项）：注册/邮箱归一化/重复邮箱 1006/非法邮箱 1001、未验证提交 403 4004、
  日志取链接 → 验证成功 → 同链接二次 400 → 验证后可提交、已验证不能重发 400、注册后立即重发 429、
  回拨时间后重发 200、伪造/残缺令牌 400；跑完清理测试账号。
- 既有回归：`async_regression` 22/22、`admin_regression` 140/140、`judge_regression`（同步）77/77。

### 47.7 遗留与下一步
- E2：找回密码（`purpose=reset`，30–60 分钟）+ 改密码（登录态 + 旧密码）+ 成功后 `BumpTokenVersion` 并作废旧令牌。
- E3：前端"忘记密码/重置密码"两页。
- 未做：换绑邮箱、手机号、发信失败重试队列、按 IP 的发信配额；存量账号补邮箱目前只能管理员手工 SQL。
- 生产要用真发信：`conf/mail.conf` 配 `backend=curl`、`url/user/pass/from/base_url`，或用同名环境变量覆盖。

## 48. 第 47 轮补充：注册改 6 位验证码（E1.5）

### 48.1 为什么改
第 47 轮的邮箱验证是"先注册、再点邮件链接验证"：账号能建出来，但没验证前不能交题。
用户（m05638）提出四点：①验证码方案接受；②注册成功后要有提示再跳登录页（约 1s，提示框风格统一）；
③先用个人账号小范围试，配置由我填好并删掉明文；④`base_url` 暂用局域网地址，后续换公网再改。
于是把注册改成**邮箱验证码（OTP）**：点"发送验证码"→ 邮箱收 6 位数字 → 填码注册，注册完即为已验证状态。

### 48.2 数据层
`dp/012_add_token_attempts.sql`（已执行）：
```sql
ALTER TABLE email_token
    ADD COLUMN attempts TINYINT NOT NULL DEFAULT 0 AFTER used,
    ADD COLUMN ip VARCHAR(64) NOT NULL DEFAULT '' AFTER attempts;
```
- 复用 `email_token` 表，`purpose='register'`，`user_id=0`（注册前还没有账号）。
- 只存 `token_hash = sha256(pepper | email | code)`，`pepper` 取 `OJ_MAIL_PEPPER`，默认值写在代码里。
- `attempts` 记录错误次数，`ip` 用于按 IP 限流。

### 48.3 服务端
- `oj_server/email_model.hpp`：新增 `InsertCode / VerifyCode / CountByEmail / CountByIp / InvalidateEmail`
  - `VerifyCode(email, hash)`：取该邮箱最新一条未用未过期记录；已错 5 次直接作废；命中则置 `used=1` 返回 1；
    未命中则 `attempts+1`，第 5 次同时置 `used=1`（这一条码彻底作废）。
- `oj_server/user_control.hpp`：
  - `SendRegisterCode(in_json, client_ip, ...)`：校验邮箱格式 → `EmailExists` 查重（1006）→ 冷却 60s（1007）
    → 单邮箱 10 封/天、单 IP 20 封/小时（1008）→ `SixDigitCode()` → `InsertCode(..., 600s)` → 发信。
    发信失败 `InvalidateEmail` 并把码作废（避免占着 60 秒冷却却收不到信）。
  - `Register(...)`：要求 `code` 为 6 位数字（1009），`VerifyCode` 通过才建账号；`model_.Register(..., 1)`
    直接把身份标成已验证——**不会产生"半成品待验证账号"**。
  - `SixDigitCode()` 用 `CryptoUtil::RandomHex(4)` 取 32 位随机数再 `% 1000000` 补零，不用 `rand()`。
- `oj_server/user_model.hpp`：`Register(..., uint64_t *out_user_id, int email_verified = 0)`，身份行按参数写 `verified`。
- 路由：`POST /register/send-code`（`oj_server.cc`，透传 `req.remote_addr`，`Cache-Control: no-store`）。

### 48.4 前端
- `wwwroot/register.html`：邮箱下方加"邮箱验证码"行（`input#code` + `button#send_code`），
  `.code-row` 用 `flex` 把输入压成 `flex:1`、按钮 `white-space:nowrap`（通用 `input{width:100%}` 不能直接并排）。
- 发送按钮 60 秒倒计时（`60s 后重发`），成功后弹出 toast；`oj.css` 新增 `.toast`（底部居中、浅绿/浅红两态、`show` 类淡入）。
- 注册成功：`toast('注册成功，正在前往登录页…')` → **1s 后** `location.href='/login.html'`，不再用 `alert`。
- 提交时校验 6 位数字再发 `POST /register`（body 带 `code`）。

### 48.5 发信配置（重要，未真正发信）
- `oj_server/conf/mail.conf`（0600，已 gitignore）已按用户提供的 QQ 账号与授权码填好：
  `url=smtps://smtp.qq.com:465`、`user/from=3543853670@qq.com`、`base_url=http://192.168.175.129:8080`。
- 实测：**IMAP 登录成功**（`imaps://imap.qq.com:993` 能 `LIST`），但 **SMTP 登录被拒**
  （`curl: (67) Login denied`，465/587、带不带域名都试过）——说明该邮箱的 **SMTP 服务尚未开启**。
- 因此当前 `backend = log`：验证码写进 `oj_server` 日志（`[MAIL][log] ... 验证码是：123456`），
  站点可正常注册；用户在 QQ 邮箱「设置 → 账号 → POP3/IMAP/SMTP 服务」里开启 SMTP 后，
  把 `mail.conf` 的 `backend` 改成 `curl` 即真实发信（授权码通常可继续用，不行就重新生成）。
- 明文处理：授权码已从 `mail.conf.example` 删掉，模板恢复成占位；真实值只在 0600 的 `mail.conf` 里。

### 48.6 测试
- `test/email_regression.sh` 重写为 OTP 流程，**27/27**：发码 200/非法邮箱 1001/60s 冷却 1007/错误码 1009/
  正确注册、邮箱归一化与 `verified=1`/验证码一次性/已注册邮箱 1006/用户名重复 1002/邮箱登录/
  `/me` 带 verified/注册即可提交/错 5 次后正确码也拒/手工造未验证账号提交 403 4004。
- `judge_regression.sh`、`admin_regression.sh` 增加 `reg_code()`（先发码、再从日志抽 6 位），注册 body 带 `code`。
- 结果：`email` 27/27、`async` 22/22、`admin` 140/140、`judge`（同步）77/77。

### 48.7 踩坑
- `input{width:100%}` 是全站默认，验证码输入 + 按钮并排必须放进 `.code-row` 改 `flex`，否则按钮被挤到下一行。
- `conf/mail.conf` 一开始没被忽略：`.gitignore` 写在 `OnlineJudge/` 里却用了 `OnlineJudge/...` 前缀，
  相对路径变成 `OnlineJudge/OnlineJudge/...` —— 已改成相对路径（`oj_server/conf/mail.conf`）。
- 冷却按库统计（`create_time` 窗口），所以"发码 → 立刻改库时间"可以复现重发成功，测试就靠这个。

### 48.8 遗留
- 真发信等用户开通 QQ SMTP；开通后跑一次真实注册验证。
- E2（忘记密码/重置）、E3（前端重置页）仍未做；换绑邮箱、手机号、发信重试队列未做。

### 48.9 真实发信打通：QQ 只认 AUTH LOGIN（2026-11-22）

用户更新了授权码并要求用 `392460746@qq.com`（小号）做注册测试、删除该邮箱此前注册的账号。结果分三步：

1. **新授权码仍然 SMTP 登录失败**（`curl: (67) Login denied`，465/587、带不带域名、PLAIN/CRAM 都试过），
   但同一份凭据 **IMAP 能登录**（`LIST` 出 INBOX）——说明码有效，问题出在认证机制。
2. 用 `--login-options "AUTH=LOGIN"` 再试：**rc=0**。根因是 curl 默认先尝试 `AUTH PLAIN`，
   QQ 邮箱只接受 `AUTH LOGIN`，被拒后不会自动降级，于是报 Login denied。
   `oj_server/mail_sender.hpp` 的 curl 配置里固定加一行：
   ```
   login-options = "AUTH=LOGIN"
   ```
3. 把 `conf/mail.conf` 的 `backend` 改成 `curl`，真实发信全链路验证：
   - `POST /register/send-code` → 200，QQ 返回接受（curl rc=0）；
   - 取码（见下方调试开关）→ `POST /register` 200、`verified=1`；
   - 邮箱登录 200、`/me` 带 `verified=1`、提交第 13 题进入队列（PENDING）。
   - 测试完毕删除该测试账号（`user_identity`/`user`/`submission`/`email_token`），小号邮箱保持未注册状态。

**调试开关**：`oj_server` 以环境变量 `OJ_MAIL_ECHO=1` 启动时，`curl` 后端发信成功后会把正文也打进日志
（`[MAIL][echo] ... 验证码是：123456`）。**默认关闭**，只在联调 SMTP 时临时开；生产不要开。
这次就是靠它取码完成真实验证，验证完已重启为不带该变量的进程。

**其它**：
- `email_regression.sh` 仍然要求 `backend=log`（它按日志抽码，且会用 `example.com` 这种不可投递地址
  连续发信，走真 SMTP 会被 QQ 拒绝）。跑该脚本前把 `backend` 临时改 `log`，或直接用 env
  `OJ_MAIL_BACKEND=log` 启动。
- `conf/mail.conf` 权限 600、已 gitignore；`mail.conf.example` 只有占位，可安全提交。

## 49. 第 48 轮：账号闭环第二阶段（E2 找回密码 + 改密）

### 49.1 为什么是这一步

E1 交付后按"先核对再推进"的约定做了完整性检查：

- 验证码注册、`/judge` 未验证闸门（403 `4004`）、`/resend-verify`、一次性验证链接都能走通；
- 但回归脚本在 E1.5 改 OTP 之后把**链接流程漏掉了**——`/verify-email`、`/resend-verify` 只能手工验证，
  等于存量未验证账号的补验证通路没有保护。先补 7 条断言（见 49.6），再进 E2。

E2 的目标是补齐计划里的两个缺口：**忘记密码**（不受"是否登录"影响）和**登录态改密**，
并且两件事都必须让旧会话立即失效，否则改完密码等于没改。

### 49.2 设计决定

| 问题 | 决定 | 理由 |
|---|---|---|
| 找回密码用什么凭据 | 邮箱 6 位验证码（`purpose='reset'`） | 与注册同一套 `email_token` 与用户体验；链接流程只保留给存量补验证 |
| 未知邮箱怎么回 | 同样 200 + "如果该邮箱已注册，验证码会发送到邮箱"，**不写库不发信** | 否则这个接口就是"邮箱是否注册"的查询器 |
| 冷却与配额 | 60 秒冷却 / 单邮箱 10 封每天 / 单 IP 20 封每小时 | 与注册一致，且都按库统计（重启不失效） |
| 码的生命周期 | 600 秒、5 次尝试、成功即 `used=1` | 复用 `VerifyCode` 的"错 5 次作废"逻辑 |
| 重置后旧会话 | `token_version + 1` | `CheckToken` 现查库比对 `tv`，旧 JWT 立即 401，且不用重启/黑名单 |
| 改密后当前会话 | 立刻重签 JWT 并 `Set-Cookie` | 不把用户自己踢出；同时把旧 `jti` 拉黑 |
| 改密校验 | 旧密码必须对；新密码不得与旧密码相同，且过强度校验 | 防"改密接口被 CSRF 直接接管账号"，也防手滑 |

### 49.3 改动

- `oj_server/email_model.hpp`：`InsertCode / VerifyCode / CountByEmail / CountByIp / InvalidateEmail`
  增加 `purpose` 参数（默认 `"register"`），SQL 里不再写死用途；`reset` 复用同一张表。
- `oj_server/user_model.hpp`：新增 `SetPassword(id, password_hash)`（`mysql_real_escape_string` 后更新）。
- `oj_server/user_control.hpp`：
  - `SendResetCode(in_json, client_ip, ...)`：格式校验 → IP 配额 → 查用户（不存在则"静默 200"）→
    60 秒/10 封配额 → `SixDigitCode()` + `CodeHash(email, code)` → `InsertCode(..., "reset")` → 发信；
    发信失败 `InvalidateEmail(email,"reset")` 并回 502 `5001`。
  - `ResetPassword(in_json, ...)`：校验 → `VerifyCode(email, hash, "reset")` → `SetPassword` →
    `BumpTokenVersion` → `InvalidateEmail(email,"reset")`。
  - `ChangePassword(cookie, in_json, ...)`：`CheckToken` → 旧密码校验 → 强度/相同性校验 →
    `SetPassword` + `BumpTokenVersion` + 拉黑旧 `jti` → 用新 `token_version` 重签 JWT、下发新 Cookie。
  - 抽出 `IssueToken(u)` / `SessionCookie(token)`，与 `Login` 的 payload 格式保持一致（含 `tv`）。
- `oj_server/oj_server.cc`：`POST /reset/send-code`、`POST /reset`、`POST /account/password`
  （后两者 `Cache-Control: no-store`，改密成功回 `Set-Cookie`）。
- 前端：新增 `wwwroot/reset.html`（邮箱 + 验证码 + 新密码，60 秒倒计时、toast、成功 1 秒跳登录）、
  `wwwroot/account_password.html`（旧密码 + 新密码 + 确认，未登录自动跳登录页）；
  `login.html` 加"忘记密码？"；`navbar.js` 下拉菜单加"修改密码"（`.um-link`，🔒 前缀）。

### 49.4 踩坑

1. **httplib 对无 body 的 POST 直接 400**：`curl -X POST /resend-verify` 不带 `-d ''` 根本到不了业务层，
   测试里必须先加空 body，否则会误判成"接口坏了"。
2. **从日志抽验证码要匹配全角冒号**：正文是 `本次验证码是：123456`，用半角 `:` 的 grep 永远空；
   另外重置/注册两类邮件同时存在，必须先按行筛 `重置密码` 再取最后一条，否则会抽到注册码。
3. **登录失败限流会干扰回归**：同一"账号+IP"连错 5 次锁 10 分钟，改密/重置用例里故意用错密码的次数要克制，
   成功登录会清零计数。
4. **验证"改密后仍登录"必须保存响应里的 Set-Cookie**：`curl -c` 指向新文件，否则下一个请求还用旧 cookie，
   看到的 401 是"旧 cookie 生效"而不是"新 cookie 没下发"。
5. `reset.html`/`account_password.html` 的 toast 与倒计时是从 `register.html` 复制的同一套实现——
   目前没抽公共 JS，属于已知重复（见 49.6）。

### 49.5 测试

| 脚本 | 结果 | 说明 |
|---|---|---|
| `test/account_regression.sh`（新增） | **32/32** | 未知邮箱不泄露、冷却 1007、错码 1009、弱密码 1001、重置成功、旧密码/旧 cookie 失效、验证码一次性；改密未登录 401、旧密码错 1003、新旧相同 1001、成功换发 cookie、旧 cookie 401、新密码可登录 |
| `test/email_regression.sh` | **34/34**（原 27，+7） | 补上 E1 链接流程：重发 200、日志取链接、链接 200 且提示验证成功、`verified=1`、链接一次性 400、补验证后可提交 |
| `test/async_regression.sh` | 22/22 | 判题链路未受影响 |
| `test/admin_regression.sh` | 140/140 | 用户管理/审计未受影响 |
| `test/judge_regression.sh`（同步） | 77/77 | 同上 |

跑完后已把 `conf/mail.conf` 改回 `backend = curl`、恢复默认异步启动。

### 49.6 遗留

- 换绑邮箱、手机号、发信重试队列、`/admin/mail-test` 自检仍未做（§10.8 backlog）。
- 重置码与登录失败限流没有联动：攻击者可以每个码试 5 次，但受"单邮箱 10 封/天 + 10 分钟有效"约束。
- 前端 toast/倒计时在两个页面重复，后续可抽到 `wwwroot/ui.js`。
- 管理员目前不能强制某用户下线（`token_version` 已具备能力，缺一个管理端按钮与审计动作）。

## 50. 第 49 轮：管理员强制下线（token_version 接入）

### 50.1 要解决的问题

E2 做完后，`token_version` 只在"用户自己改密/重置"时递增，管理员没有任何手段让一个**正在登录**的账号
立刻退出——封禁虽然也会让旧 Cookie 失效（`/judge` 现查库），但那是"封号"语义，用户申诉/误操作时太重。
补一个"强制下线"：只断会话，不封号、不改角色，用户可立即重新登录。

### 50.2 改动

- `oj_server/user_control.hpp`：新增透传方法 `bool BumpTokenVersion(uint64_t id)`。
- `oj_server/admin_control.hpp`：新增 `bool KickUser(uint64_t id, const User &admin, std::string *err)`：
  - 目标不存在 → 400「用户不存在」；
  - 目标是管理员自己 → 400「不能强制自己下线（请直接退出登录）」（踢自己等价于退出登录，误点概率高）；
  - 其余 → `token_version + 1`，`LOG(INFO)` 记录管理员与被踢用户。
- `oj_server/oj_server.cc`：新增 `POST /admin/users/(\d+)/kick`，成功后写审计
  `action=user_kick`、`detail=强制下线`，然后 302 回 `/admin/users`。
- `oj_server/templatehtml/admin_users.html`：每行操作列加「强制下线」表单（`confirm` 提示"会话立即失效、账号不受影响"）。

### 50.3 为什么用 token_version 而不是黑名单

`CheckToken` 每次请求都现查库并比对 JWT 里的 `tv`，递增即让该用户**所有**已签发 token 同时失效：
不需要维护"被踢 jti 列表"、不依赖过期时间、重启也不丢（版本在库里）。代价是每个请求多一次
`SelectById`——本来就要查（角色/状态现查库），没有额外开销。

### 50.4 测试

`admin_regression.sh` 第 12 节新增 8 条：

| 断言 | 结果 |
|---|---|
| 被踢前会话可用（`/me` 200） | PASS |
| 强制下线返回 302 且 `token_version` 恰好 +1 | PASS |
| 被踢后旧 Cookie 立即 401 | PASS |
| 强制下线不改变账号状态（`status` 仍为 0） | PASS |
| 被踢后可以重新登录，新 Cookie 可用 | PASS |
| 不能踢自己（400 + 文案，管理员会话仍 200） | PASS |
| 踢不存在的用户（400 + 「用户不存在」） | PASS |
| 审计记录 `user_kick` | PASS |

合计：管理端 **148/148**、异步 22/22、同步判题 77/77。

### 50.5 踩坑

- **强制下线会打断回归脚本自己的共享 Cookie**：`admin_regression.sh` 的 `$NORMAL_COOKIE` 是脚本开头登录
  得到的，踢人后 `token_version` 变了，这个 Cookie 全局失效，后面"普通用户访问指标页应 403"等用例
  全变成 401（一次跑出 2 条 FAIL）。修法：踢完立刻用同一个 cookie jar 重新登录，让后续用例有有效会话。
  教训：**任何递增 `token_version` 的测试都必须刷新脚本里的共享 Cookie**。
- `curl -X POST` 不带 body 会被 httplib 判 400，测试里统一补 `-d ''`（与 E1 的 `/resend-verify` 同一个坑）。
- 第一次跑异步回归出现 1 条瞬时失败，紧接着连跑两次均 22/22——大概率是管理端用例刚提交完题目、
  worker 还在收尾造成的时序抖动，不是本轮改动引入的。

### 50.6 遗留

- 没有"会话列表/单设备下线"：`token_version` 是全量失效，粒度到用户。
- 管理员不能踢自己（设计如此）；如果确实想退出，用导航栏的「退出登录」。
- 封禁与强制下线目前是两套语义，管理端界面上并列展示，文案已区分（"封禁"改状态、"强制下线"断会话）。
