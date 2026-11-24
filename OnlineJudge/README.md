# OnlineJudge

一个用 C++11 从零实现的在线判题系统（Online Judge）。前端是服务端渲染的 HTML 页面，后端拆成
「调度（oj_server）」和「编译运行（compile_server）」两部分，通过 HTTP 通信，支持多判题机负载均衡。

> 项目定位是**学习用**：代码量可控、每一步改动都有记录，重点在把判题链路（编译 → 沙箱运行 → 结果判定
> → 落库 → 展示）拆开看清楚。完整演进过程见 [`ROADMAP.md`](ROADMAP.md) 与 [`DEVLOG.md`](DEVLOG.md)。

## 功能特性

- **题库**：共 140 道题 —— 12 道函数式题（服务端拼 `tail.cpp` 中的测试用例）+ 128 道 ACM 题（读 stdin、out 逐组比对）；覆盖数组/字符串/二分/DP/图树等题型，支持按题号、题名、难度、标签筛选与分页
- **判题**：编译错误、答案错误、超时、内存超限、运行错误、系统错误六类结论；CPU 时间与峰值内存度量
- **管理端**：管理员（`user.role=1`）可进入 `/admin`，查看题库列表与"库表 ↔ 磁盘"一致性自检，并新增、编辑、下线/恢复题目（函数式 / ACM），ACM 用例可逐组增改删，所有管理操作写审计日志（可按动作/管理员/对象/日期筛选并分页）；判题机掉线后自动探活恢复；后台可管理用户角色与封禁，并可强制用户下线（`token_version` 递增，已登录会话立即失效、账号不受影响），用户列表支持搜索、状态筛选与分页；题目写入走"暂存区 + 快照回滚"（新增/编辑中途失败不会留下半道题），孤儿目录可一键归档
- **提交记录**：每次提交落库，支持列表页 `/submissions` 与详情页 `/submission/{id}`（代码、输出、耗时内存）
- **用户系统**：用户名 + 邮箱（6 位验证码）注册、用户名或邮箱登录、未验证不能提交、注销；**忘记密码**（邮箱验证码重置）与**登录态改密**（校验旧密码）；PBKDF2 密码哈希 + JWT 会话（带 `token_version`，改密/重置后旧会话立即失效）+ 登录/发码限流
- **异步判题**（默认开启）：提交先入队立刻返回（约 15ms），后台 worker 判完回填，前端轮询进度
- **多判题机**：最小负载选择、故障摘除与恢复、共享 token 鉴权
- **运行沙箱**：独立用户身份运行用户代码、关闭继承 fd、切换工作目录、`umask` 收紧、`RLIMIT_CPU/AS/FSIZE`
- **前端**：提交记录服务端分页与筛选；编辑器本地托管（ACE/jQuery 不再走 CDN）；服务端渲染 + 一套统一的设计系统（`wwwroot/oj.css`，风格约定见 `FRONTEND_STYLE.md`），全站一条导航栏；首页练习推荐按难度轮转随机取题（`GET /api/recommend`）

## 系统架构

```
浏览器
  │  HTTP :8080
  ▼
oj_server（调度层）
  │  ├── 题目/提交渲染（ctemplate）
  │  ├── 用户与鉴权（MySQL + JWT）
  │  └── 负载均衡 ── HTTP :8081 / :8082 ──► compile_server（编译运行层）
  │                                              ├── g++ 编译（fork + execlp）
  └── MySQL（l_oj 库）                           └── 沙箱运行用户程序（fork + rlimit）
```

| 模块 | 职责 |
| --- | --- |
| `comm/` | 公共设施：日志、文件/时间工具、PBKDF2、JWT、判题机 token、`httplib`（header-only） |
| `compile_server/` | 接收代码 → 编译 → 在受限子进程中运行 → 回传 stdout/stderr/状态/耗时/内存 |
| `oj_server/` | 题库与题目渲染、用户与鉴权、判题结果判定（verdict）、提交记录、负载均衡 |

## 目录结构

```
OnlineJudge/
├── comm/                      公共模块（Log / Util / Crypto / Jwt / JudgeToken / httplib）
├── compile_server/            编译运行服务
│   ├── compile_server.cc       HTTP 入口（/hello、/compile_and_run、/compile_and_run_batch）
│   ├── compile.hpp / run.hpp   编译、沙箱运行
│   ├── compile_run.hpp         编译+运行的编排与结果 JSON
│   ├── conf/judge_token        判题机共享口令（不进版本库）
│   └── temp/                   编译产物与运行输出（运行用户独占）
├── oj_server/                 调度服务
│   ├── oj_server.cc            HTTP 入口与路由
│   ├── problem_model.hpp       题目元数据访问（problem 表）
│   ├── oj_model.hpp            题库组装（元数据查库 + 正文读文件）
│   ├── oj_view.hpp             ctemplate 渲染
│   ├── oj_control.hpp          判题编排 / 负载均衡 / 队列 worker
│   ├── user_model.hpp          user 表访问
│   ├── admin_control.hpp       管理端鉴权与页面编排（角色现查库）
│   ├── admin_model.hpp         题库一致性自检（只读）
│   ├── submission_model.hpp    submission 表访问（落库、列表、详情、队列）
│   ├── db_conf.hpp             数据库连接配置
│   ├── questions/              题库（每题一个目录，ACM 题另有 cases/）
│   ├── templatehtml/           ctemplate 模板（含 admin*.html 管理页）
│   ├── wwwroot/                静态页面（首页 / 登录 / 注册）
│   └── conf/                   判题机列表、判题机 token
├── dp/                         数据库脚本（建库 + 各阶段升级脚本）
├── deploy/                     systemd 单元与切换脚本
├── test/                       回归脚本与数据层单测
├── ROADMAP.md                  拓展路线（已完成 / 待做）
└── DEVLOG.md                   每一步改动的思路、关键函数与踩坑记录
```

## 依赖

| 依赖 | 用途 | 说明 |
| --- | --- | --- |
| g++（C++11） | 编译本项目和用户代码 | |
| MySQL 5.7+ / 8.x | 用户与提交记录 | 库名 `l_oj` |
| jsoncpp | 请求/响应 JSON | `-ljsoncpp` |
| ctemplate | 服务端模板渲染 | `-lctemplate` |
| libmysqlclient | 数据库访问 | `-lmysqlclient` |
| OpenSSL | PBKDF2 / HMAC | `-lcrypto` |
| systemd（可选） | 以专用用户跑判题服务 | 见「部署」 |

## 快速开始

### 1. 准备数据库

```bash
# 全新安装：建库、建表、建账号（需要 root，脚本内含 CREATE USER）
sudo mysql < dp/init.sql

# 已有库升级：按顺序执行增量脚本（用有权限的账号即可）
mysql -uoj -p -D l_oj < dp/002_create_submission.sql
mysql -uoj -p -D l_oj < dp/003_add_time_memory.sql
mysql -uoj -p -D l_oj < dp/004_add_submission_state.sql
```

数据库连接信息在 `oj_server/db_conf.hpp`。

### 2. 编译

两个模块各自一个 Makefile：

```bash
cd compile_server && make && cd ..
cd oj_server      && make && cd ..
```

> `oj_server/Makefile` 只依赖 `oj_server.cc`，**改了 `.hpp` 必须 `make clean && make`**，否则会拿到旧二进制。

### 3. 启动

```bash
# 判题机（多台就多开几个端口，并写进 oj_server/conf/service_machine.conf）
cd compile_server && ./compile_server 8081

# 调度服务
cd oj_server && ./oj_server        # 监听 8080
```

打开 <http://127.0.0.1:8080> 即可。

### 4. 判题机地址

`oj_server/conf/service_machine.conf`，每行 `ip: 端口`：

```
127.0.0.1: 8081
127.0.0.1: 8082
```

### 题库与标签

题库页的搜索、难度、标签筛选与分页都在服务端完成（`/all_questions?q=&star=&tag=&p=`），
URL 直接分享就能复现同一屏。标签存在 `problem.tags`（逗号分隔、无空格），
管理端编辑题目时填写，最多 8 个；已有题目可用 `dp/008_seed_tags.sql` 补一批初始标签。

### 运行指标

`/admin/metrics`（管理员）展示队列积压、近 1 小时判题耗时/内存、判题机在线状态；
同一份数据也以 JSON 形式提供在 `/admin/metrics.json`，方便接监控。
判题机每 5 秒被探活一次（`GET /hello`），在线机器连续失败 2 次才摘除，避免了
"机器死了但没被选中、状态页一直显示在线"的盲区。

### 运行沙箱（Landlock）

判题机的运行/编译子进程默认启用 Landlock 文件系统白名单（Linux 5.13+）：
只读 `/usr /bin /sbin /lib /lib64 /etc`，只写本次运行的 `temp/`，其余路径（含 `/proc`、`/tmp`、
题库与 `oj_server` 源码、`conf/judge_token`）一律拒绝。启动日志会打印
`[INFO] 文件系统沙箱: landlock(abi=1)`；内核不支持时打 `[WARN]` 并退化为 uid/目录权限隔离。
排查问题时可用 `OJ_LANDLOCK=0` 启动判题机临时关闭。

## 配置项

| 配置 | 位置 | 作用 |
| --- | --- | --- |
| `OJ_JUDGE_TOKEN` / `conf/judge_token` | 环境变量 / 两侧各自的文件 | 判题机共享口令，配了才校验；空 = 单机开发模式不校验 |
| `OJ_ASYNC_JUDGE` | 环境变量，`0` 关闭 | 异步判题默认开启；设成 `0` 退回同步判题（排查链路时用） |
| `OJ_MAX_CONCURRENT` | 环境变量，默认 `4` | 单台判题机的并发上限，超了返回「判题机繁忙」 |
| 题库元数据 | MySQL `l_oj.problem` 表 | 题号 / 标题 / 难度 / 时间与内存限制 / `mode`(func·acm) / `status`(0 在线·1 下线) / `tags`(预留)；迁移脚本 `dp/005_create_problem.sql` |
| 题目正文 | `oj_server/questions/N/` | `desc.txt`、`header.cpp`、`tail.cpp`，ACM 题另有 `cases/N.in`、`cases/N.out` |
| 题目内容 | `oj_server/questions/{题号}/` | `desc.txt` 描述、`header.cpp` 初始模板、`tail.cpp` 测试；ACM 题用 `cases/N.in`、`cases/N.out` |
| 发信后端 | 环境变量 / `oj_server/conf/mail.conf` | `backend=log|curl`、`url`(smtps://…)、`user`、`pass`、`from`、`base_url`；可用同名环境变量 `OJ_MAIL_BACKEND`/`OJ_SMTP_URL`/`OJ_SMTP_USER`/`OJ_SMTP_PASS`/`OJ_MAIL_FROM`/`OJ_BASE_URL` 覆盖。默认 `log`（邮件写进日志，供本地验证）；`curl` 后端固定 `AUTH=LOGIN`（QQ/网易邮箱只接受它，PLAIN 会被判 Login denied）。调试可用 `OJ_MAIL_ECHO=1` 让 curl 后端把正文也写进日志（默认关） |

未配置 token 时两侧各自打印一条 `[WARN]`；配了之后所有判题请求都要带 `X-Judge-Token` 头。

## 判题结果

| verdict | 含义 | status 约定 |
| --- | --- | --- |
| `AC` | 通过 | `0` |
| `WA` | 答案错误 | `1`（函数式：`tail.cpp` 有用例没过就 `return 1`） |
| `CE` | 编译错误 | `-3`，代码过长 `-4` |
| `TLE` | 超时 | `152`（`128 + SIGXCPU`） |
| `MLE` | 内存超限 | `134`（`128 + SIGABRT`） |
| `RE` | 运行错误 | `2~127`；被信号杀死为 `128 + 信号值` |
| `SE` | 系统错误 | `-1` 请求/题目问题，`-2` 判题机不可用或繁忙 |
| `PENDING` | 排队中（仅异步模式） | `0` |

## 测试

```bash
# 同步模式回归：判题矩阵、落库、列表页、详情页、XSS、stdin、批量接口、ACM、耗时内存、上限、沙箱
# 同步链路回归（需要 OJ_ASYNC_JUDGE=0 重启 oj_server，脚本会自己探测并提示）
./test/judge_regression.sh            # 77 项
./test/judge_regression.sh --offline  # 额外测「判题机全部下线」（需要能重启判题机）

# 异步模式回归（默认形态，直接跑）
./test/async_regression.sh            # 22 项：入队、排队、回填、轮询接口、"判题中"页面

# 数据层单测（提交队列）
cd oj_server && g++ -std=c++11 -I. -I../comm -o ../test/queue_model_test \
    ../test/queue_model_test.cc -lmysqlclient -lpthread && cd ..
./test/queue_model_test               # 8 项

# 管理端回归（角色/题目 CRUD/用例/审计/指标/用户/标签/强制下线，共 148 项）
./test/admin_regression.sh            # 148 项，需要 admin01 管理员账号，脚本会自己创建

# 离线判题回归（N6）：假判题机，不需要 g++ / root / 真实判题机
./test/offline_regression.sh          # 12 项，跑完自动还原 service_machine.conf 并重启

# 邮箱验证码注册回归（E1.5）：需要发信后端为 log，脚本从 oj_server 日志里取 6 位验证码
./test/email_regression.sh            # 34 项：发码/冷却/错码上限/注册/邮箱登录/未验证禁提交/补验证链接

# 账号安全回归（E2）：找回密码与改密，同样需要 log 后端（脚本会自行检查并提示）
./test/account_regression.sh          # 32 项：重置验证码/防枚举/旧会话失效/改密换发 Cookie
```

题库扩充工具（新增题目时用）：

```bash
python3 tools/gen_bank/check_batch.py tools/gen_bank/batch_XX.py   # 单批自检
python3 tools/gen_bank/build_bank.py                               # 预览（不写文件）
python3 tools/gen_bank/build_bank.py --write --sql --insert        # 落盘 + 生成 SQL + 灌库
python3 tools/gen_bank/bank_verify.py                              # 提交参考答案，要求全部 AC
```

## 部署（systemd + 专用用户）

判题服务运行用户代码，不应该和调度服务同权限，更不应该以 root 跑。仓库提供：

- `deploy/compile_server.service`：以 `ojrun` 身份运行，`NoNewPrivileges`、`ProtectSystem=strict`、
  `PrivateTmp`、只放开 `temp/` 可写；
- `deploy/switch_to_ojrun.sh`（root 执行）：逐级确认 `ojrun` 能进入工作目录（必要时补 `x`）、
  收紧 `temp/` 为 `700`、token 文件 `640`、`oj_server/` 为 `750`，然后安装并启动 systemd 单元，最后健康检查。

```bash
sudo ./deploy/switch_to_ojrun.sh
```

### 起第二台判题机

`compile_server@.service` 是同一份单元的模板版，实例名就是端口：

```bash
sudo cp deploy/compile_server@.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now compile_server@8082     # 8082 必须是空号
```

`oj_server/conf/service_machine.conf` 里写好这台机器后重启 `oj_server`，`GET /admin/machines`
就能看到两台；调度按"最少负载"选机器，单台并发上限由 `OJ_MAX_CONCURRENT`（默认 4）控制，
两台即 8 个名额。某台挂掉会被立即摘除、恢复后约 5 秒内自动回到调度池。

扩容自检脚本（**需要在同步模式下跑**，异步是单 worker、看不到分流）：

```bash
cd oj_server && OJ_ASYNC_JUDGE=0 ./oj_server &
./test/scale_check.sh        # 起临时 8082 → 分流 → 杀进程 → 自动恢复 → 清理
```

切到 systemd 之后，`--offline` 回归要用 `OJ_START_CMD` 覆盖启动方式：

```bash
OJ_START_CMD='sudo systemctl restart compile_server' sudo -E ./test/judge_regression.sh --offline
```

## 进度

- 已完成：判题链路清障、结果规范化、提交落库、列表/详情页、stdin 通路、ACM 模式、一次编译多组运行、
  时间内存度量、请求/代码/输出/并发四道上限、判题机 token、子进程沙箱与专用用户部署、
  异步判题（数据层 + worker + 前端轮询，默认开启）；用户角色与题目管理（P1–P7，含用例管理、
  下线归档、操作日志）、判题机自动恢复、统一前端设计系统（含练习推荐动态取题）。
- 已完成（N 系列）：N1 横向扩容演练、N2 题目一致性事务化、N3 Landlock 文件系统沙箱、
  N4 `/admin/metrics` 观测性与全量探活、N5 题库服务端筛选/分页 + 标签体系、N6 离线判题回归。
- 题库扩充：新增 127 道 ACM 题（#14–#140），端到端判题校验 127/127 AC。
- 待做：N7 时区改造（统一存 UTC、展示层换算）；详见 [`ROADMAP.md`](ROADMAP.md) 第八节。
  详见 [`ROADMAP.md`](ROADMAP.md) 第八节。

## 已知限制

- 题库查询每次请求两次查库（COUNT + 列表）+ 一次标签查询，题目上千后需要缓存或 tag 表。
- 标签是自由文本，没有字典，打错字会产生新标签；`dp/008_seed_tags.sql` 只补初始值。
- 指标是即时查询，没有历史曲线，也没有 Prometheus 格式。
- 离线回归只覆盖"结论映射/落库/调度"这一段，编译与运行仍靠真机回归。

## 文档

| 文档 | 内容 |
| --- | --- |
| [`ROADMAP.md`](ROADMAP.md) | 慢速拓展路线：每一步的目标、改动面、验收标准 |
| [`DEVLOG.md`](DEVLOG.md) | 已落地改动的记录：为什么改、改了哪些函数、怎么测的、踩过的坑 |
