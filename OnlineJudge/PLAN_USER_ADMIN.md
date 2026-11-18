# 用户权限与题目管理：阶段计划

> 状态：**P1（鉴权地基）、P2（题目元数据入库）已完成**，下一步 P3（题目管理只读页 + 一致性自检）。决策已拍板，见下文「决策记录」。
> 相关文档：[`ROADMAP.md`](ROADMAP.md)（总路线）、[`DEVLOG.md`](DEVLOG.md)（已落地改动）。

---

## 一、目标

1. **用户有角色**：普通用户 / 管理员。管理员能看到并操作管理入口，普通用户看不到也用不了。
2. **管理员能管理题目**：查看、新增、编辑、删除（下线）题目，含 ACM 题目的测试用例。
3. 不破坏现有判题链路：题目仍然是判题服务读取的那份文件，判题逻辑不重写。

## 一·补、决策记录（已拍板）

| 编号 | 问题 | 结论 |
| --- | --- | --- |
| D1 | 题目存文件还是进数据库 | **进数据库**（方案 B）：元数据入库，方便后续标签/分类；正文与用例仍留在文件里 |
| D2 | 题面格式 | **纯文本**，保存时把换行转成 `<br>`；不接图片/富文本 |
| D3 | 删除语义 | **软删 + 目录归档**（`questions/_deleted/N-时间戳/`），历史提交仍可打开 |
| D4 | 管理员怎么产生 | **手工 SQL**：`UPDATE l_oj.user SET role=1 WHERE username='...'` |
| D5 | 管理操作审计 | 先**写日志文件**（`LOG(INFO)` 带 user_id / 动作 / 题号），暂不入库 |
| D6 | 管理入口位置 | **导航栏**加"管理"链接（只有 role=1 才显示） |

D1 选了方案 B，所以下面的阶段顺序和第五节都按 B 重写过。

## 二、先看清现状（已经有的，比想象的多）

| 事实 | 位置 | 对计划的影响 |
| --- | --- | --- |
| `user` 表**已有** `role tinyint`、`status tinyint` 两列 | `l_oj.user` | 不用改表结构，省掉一次迁移 |
| `User` 结构体**已经**读出了 `role`/`status` | `oj_server/user_model.hpp:21-22,103-104` | 模型层不用动，只要在鉴权处用起来 |
| 登录态是 JWT（`sub` = user.id），Cookie 带 `HttpOnly; SameSite=Lax` | `oj_server/user_control.hpp:160` | 跨站 POST 不会自动带 Cookie，CSRF 风险大幅降低 |
| `CheckToken()` 只验签名与黑名单，**不查库** | `oj_server/user_control.hpp:183` | 角色必须现查库，不能塞进 JWT 快照，否则撤权不生效 |
| 题库是**文件**：`questions.list` + `questions/N/{desc.txt,header.cpp,tail.cpp}` + ACM 的 `cases/N.in/out` | `oj_server/questions/` | 题目管理的"真数据"在文件系统上，数据库里没有题目表 |
| 判题时**现场读文件**：`GetOneQuestion()` 读 desc/tail/hander | `oj_server/oj_model.hpp` | 文件写的原子性会直接影响判题正确性 |
| 描述以**原始 HTML** 渲染（`desc` 未转义） | `oj_server/oj_view.hpp:153` | 管理员写入的内容等于可以注入脚本，必须处理 |
| 提交记录用 `question_number` 字符串关联题目 | `submission` 表 | 删题会产生"悬空引用"，详情页会 404 |

**结论**：这一轮不涉及表结构迁移，工作量主要在「鉴权 + 文件写入 + 三套页面」。

## 三、边界：做什么，不做什么

### 做

- 两个角色，权限只有两级（不做多角色、不做按题库分权）
- 题目的增 / 改 / 删 / 隐藏，ACM 用例的增删改
- 管理入口在导航栏按角色显隐；所有 `/admin/*` 路由服务端二次校验
- 判题 / 提交记录 / 用户注册登录的行为保持不变

### 不做（明确划出去，避免范围膨胀）

| 不做 | 原因 / 何时再做 |
| --- | --- |
| 出题人 / 审核员等多角色、题目审核流 | 当前就一个人维护，多角色只会增加状态机复杂度 |
| 富文本 / Markdown 编辑器、图片上传 | 题面现在就是手写 HTML，先给个纯文本域够用 |
| 在线用例可视化（逐行 diff、批量导入 zip） | 用例是文本，先用 textarea 一行一组 |
| 题目导入导出、跨库搬家 | 等真的有第二套环境再说 |
| 把题目**正文**（描述/模板/用例）迁进数据库 | D1 只迁元数据；正文是判题时按文件路径读的，继续留文件，省一次大改 |
| 标签/分类功能本身 | 这次只在表里预留 `tags` 列，功能排到管理端稳定之后 |
| 管理员操作的双人复核 / 二次授权 | 单管理员场景下没有意义 |

## 四、权限模型

```
user.role = 0  普通用户：看题、提交、看自己的记录（和现在一样）
user.role = 1  管理员：以上全部 + /admin/*
user.status = 0 正常；非 0 视为停用（登录时拒绝，顺带把已有的字段用起来）
```

三条设计约定：

1. **角色现查库，不进 JWT。** `CheckAdmin(cookie, &user)` 里拿到 `sub` 后查一次 `user` 表。管理员接口调用频率极低，
   查库成本可以忽略；好处是把 `role` 改回 0 之后，**下一次请求立刻失效**，不用等 token 过期。
2. **守卫放在路由第一行，不靠前端隐藏。** 导航栏只是"看不见"，`/admin/*` 每个 handler 开头都必须再判一次，
   否则直接敲 URL 就能进。
3. **状态码分层**：未登录 `401`（跳登录页）、已登录但非管理员 `403`（一个"无权访问"页面，不跳转）。

## 五、题目存储方案（已拍板：方案 B，元数据入库）

```
problem 表（新增）
  id           INT AUTO_INCREMENT PK
  number       INT NOT NULL UNIQUE     -- 题号，判题/提交记录都用它关联
  title        VARCHAR(128)
  star         VARCHAR(16)             -- 难度，沿用现在 questions.list 里的写法
  cpu_limit    INT
  mem_limit    INT
  mode         VARCHAR(8) DEFAULT 'func'   -- func / acm
  status       TINYINT DEFAULT 0       -- 0 正常 / 1 已下线（软删）
  tags         VARCHAR(255) NULL       -- 先留列，标签功能后续再做
  create_time  DATETIME DEFAULT CURRENT_TIMESTAMP
  update_time  DATETIME DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP
```

**分工**：`problem` 表管"有哪些题、什么参数"；文件管"题面长什么样"：

```
questions/N/desc.txt      题面正文（纯文本，渲染时换行转 <br>）
questions/N/header.cpp    函数式题的模板前半
questions/N/tail.cpp      函数式题的测试调用后半
questions/N/cases/*.in     ACM 用例输入
questions/N/cases/*.out    ACM 用例期望输出
```

**为什么这么切**：判题要在毫秒级读 `tail.cpp`/用例，放文件最直接；而"列表、分页、标签、按难度筛"这类
查询是数据库的强项。两边各做自己擅长的事，判题链路里只有"取元数据"这一步从读列表文件变成查库。

**迁移方式**（P2 要做的）：

1. `dp/005_create_problem.sql`：建表 + 把现有 13 道题按 `questions.list` 的当前内容逐行 INSERT
   （脚本由我生成，保证题号/难度/限制/mode 与原文件逐字段一致）
2. `oj_server/oj_model.hpp`：`GetAllQuestions()` / `GetOneQuestion()` 改成查 `problem` 表（`status=0`），
   `desc/header/tail` 仍按 `number` 拼路径读文件
3. `questions.list` 退役：代码不再读它；文件保留一个版本做对照，P3 的"一致性自检"会拿它核对迁移是否完整

**风险与对策**：

| 风险 | 对策 |
| --- | --- |
| 迁移漏题 / 参数搬错 | P3 的一致性自检逐字段比对"库 vs questions.list vs 目录" |
| 判题读库变慢或连接被占 | 元数据极少变动，`oj_model` 里加一层**进程内缓存**（题目数少，全量缓存 + 管理端写操作后失效） |
| 库和文件不同步（有表无目录） | 列表页自检标红；`GetOneQuestion` 读文件失败按"题目不存在"处理，不让判题崩 |

## 六、模块设计

不新建服务，仍然在 `oj_server` 里加一个"管理面"，和现有调度逻辑分开文件：

```
oj_server/
├── admin_control.hpp       新增：管理员鉴权 + 题目增删改的业务编排
├── admin_model.hpp         新增：题库的文件级读写（创建目录、原子写、重写 questions.list、一致性自检）
├── oj_server.cc            改动：注册 /admin/* 路由（每个 handler 第一行鉴权）
├── oj_view.hpp             改动：渲染管理页
├── templatehtml/
│   ├── admin_problems.html 新增：题目列表（含一致性自检结果、增删改入口）
│   └── admin_problem_edit.html 新增：新增/编辑表单（元信息 + 三段正文 + 用例）
└── questions/              数据目录（写入目标）
```

职责切分：

- `admin_model`：只管"怎么安全地读写题库文件"，不懂权限、不懂 HTML
- `admin_control`：鉴权、参数校验、调用 model、拼结果
- `oj_view`：只渲染，不做业务判断（空值兜底这类判断仍放 C++ 侧，沿用现有约定）

复用而不是新造：`user_model_.GetById()` 取用户、`Control::MakeResult/MakeJudgeError` 的 JSON 风格、
`oj_view.hpp` 的 `HtmlEscape`、现有的 `LOG` 宏与 `test/` 回归脚本风格。

## 七、安全清单（每一阶段都要对着过一遍）

| 风险 | 具体表现 | 对策 |
| --- | --- | --- |
| 越权 | 普通用户直接访问 `/admin/problems/add` | 每个 handler 第一行 `CheckAdmin`；回归里用普通账号逐个 URL 试 |
| 路径穿越 | 题号填 `../../etc`，或用例文件名带 `/` | 题号必须 `^[0-9]+$`；文件名固定 `N.in`/`N.out`，N 为数字；拒绝任何 `..` |
| 存储型 XSS | 题面里写 `<script>`，所有访问者中招 | 现状：`desc` 原样输出。管理页保存前必须处理：白名单过滤 or 只允许纯文本 + 换行转 `<br>`（**D2**） |
| CSRF | 诱导管理员点链接提交表单 | Cookie 已是 `SameSite=Lax`（跨站 POST 不带 Cookie）；另外管理写操作**只用 POST**，不用 GET |
| 原子性 | 判题线程正在读 `tail.cpp`，管理员正在改它 | 写入一律「临时文件 + rename」；rename 在同一文件系统上是原子的，读到的要么旧要么新 |
| 索引不一致 | `questions.list` 有 14 题，目录里没有 14 | 列表页做一致性自检；删除时先改列表再删目录，失败要能回滚提示 |
| 悬空引用 | 删了题，历史提交详情页打不开 | 采用**软删除**（D3）：题目下线但目录保留，详情页仍可显示"该题已下线" |
| 误删 | 手滑删掉整道题 | 删除 = 移到 `questions/_deleted/N-时间戳/`，不 `rm -rf`；管理页二次确认 |
| 参数滥用 | 描述填 5MB、用例填 10 万行 | 服务端限长（描述 ≤ 64KB、代码模板 ≤ 64KB、用例 ≤ 100 组、单组 ≤ 64KB），超了返回 400 |
| 日志泄露 | 管理操作把 token 打进日志 | 只记 `user_id + 动作 + 题号`，不记表单原文 |

## 八、阶段计划（每阶段一个可验收的小目标）

节奏沿用现有约定：**单阶段改动 ≤ 3~4 个文件、≤ 200 行，改完立刻跑回归**。

### P0 前置：造一个管理员（0 行代码，5 分钟）

```sql
UPDATE l_oj.user SET role = 1 WHERE username = 'lsir';
```

验收：`select id,username,role from user` 能看到一个 `role=1`；此时前台行为**不应该有任何变化**（还没有人读 role）。

### P1 鉴权地基（最小可用）✅ 已完成

- 改动：`oj_server.cc`（`/me` 返回 `role`；新增 `/admin` 首页 + 守卫）、`user_control.hpp` 或新增
  `admin_control.hpp` 里的 `CheckAdmin()`、`templatehtml/*.html` 导航栏按 role 显隐"管理"
- 验收（三种身份 × 三个 URL）：

| 身份 | `/admin` | `/admin/problems` | `/judge/1` |
| --- | --- | --- | --- |
| 未登录 | 401 | 401 | 401 |
| 普通用户 | 403 | 403 | 200 |
| 管理员 | 200 | 200 | 200 |

- 风险点：别把 `role` 塞进 JWT（撤权不生效）；别只在前端隐藏入口

### P2 题目元数据入库（D1 带来的新阶段）✅ 已完成

- 改动：`dp/005_create_problem.sql`（建表 + 迁移 13 道题）、新增 `oj_server/problem_model.hpp`
  （`List()` / `GetByNumber()` / `Create()` / `Update()` / `Disable()`，带进程内缓存）、
  `oj_model.hpp` 改成查库、`test/` 加"迁移一致性"断言
- 关键实现点：
  - 迁移脚本从 `questions.list` 逐行生成 INSERT，**不手抄**，避免第 13 题这种新题漏掉
  - `oj_model` 的缓存以 `number` 为键、整表缓存；管理端写操作后调 `ReloadCache()`
  - `questions.list` 保留但代码不再读，P3 用它做迁移核对
- 验收：`/all_questions` 与迁移前**逐字段一致**（题号/标题/难度/限制）；13 道题都能正常判题；
  ACM 第 13 题仍走批量比对；`select count(*) from problem` = 13
- 风险点：这是**第一次动判题链路的输入**，必须先在 `plan` 里跑一遍全量回归再合并

### P3 题目管理只读页

- 改动：`admin_model.hpp`（`ListProblems()` + `CheckConsistency()`：库 / `questions.list` / 目录三方核对）、
  `admin_control.hpp`、`templatehtml/admin_problems.html`、`oj_server.cc` 一条路由
- 页面内容：题号 / 标题 / 难度 / 限制 / 模式 / 用例数 / **一致性状态**（目录缺失、用例缺失、列表里没有的孤儿目录）
- 验收：13 道题全部列出；故意删一个 `cases/3.out` 后页面标红提示；普通用户访问 403
- 这一步只读，风险最低，但能把现有题库的坏数据先暴露出来

### P4 新增题目

- 改动：`admin_model.hpp`（`CreateProblem()`：分配题号、建目录、写三份文件、更新 `questions.list`）、
  `admin_control.hpp`（参数校验）、`templatehtml/admin_problem_edit.html`（表单）、路由
- 关键实现点：
  - 题号：扫描现有最大题号 +1，**在锁内分配**，不信任表单传上来的题号
  - `questions.list`：读全量 → 追加一行 → 写临时文件 → `rename`（不能 `echo >>`，中断会写坏）
  - 顺序：先建目录写文件，最后才改 `questions.list`；中途失败就把半成品目录清掉
  - 模式选 `acm` 时必须至少给一组用例，否则拒绝创建（否则这题永远判不出结果）
- 验收：新增一道函数式题 → 题库页能看到 → 提交能判 AC/WA；新增一道 ACM 题 + 3 组用例 → 逐组比对生效；
  重复提交同名题目不会覆盖；非法题号/超长描述被 400 拒绝
- 风险点：写完没更新列表（题不出现）；列表写了但目录没建（列表页自检要报警）

### P5 编辑题目

- 改动：复用 P4 的表单 + `UpdateProblem()`；路由 `/admin/problems/{n}/edit`
- 只允许改：标题、难度、时间/内存限制、正文三段、ACM 用例；**不允许改题号**（提交记录引用的是字符串）
- 模式从 `acm` 改 `func`（或反之）：先检查用例是否齐全，再改 `mode` 列
- 验收：改一道题的限制后，新提交按新限制判（老提交记录保留当年的限制值）；改坏 `tail.cpp` 后判题为 CE；
  普通用户 403
- 风险点：判题线程正在读文件 → 依赖原子写；编辑期间有人提交，可能拿到旧内容（可接受，记录在案）

### P6 删除 / 下线题目

- 改动：`admin_model.hpp`（`DisableProblem()`）、管理列表页按钮、路由
- 语义（D3）：**软删除**。`questions.list` 里加一个隐藏标记（第 7 列 `hidden`）或移到一个 `hidden.list`，
  目录整体移到 `questions/_deleted/N-time/`；前台题库不再列出；**历史提交详情页仍可打开**，题目链接显示"该题已下线"
- 验收：下线后题库页看不到；直接访问 `/question/N` 返回 404 而不是 500；历史提交详情页可打开且标"已下线"；
  恢复操作能把题放回来
- 风险点：硬删除会让历史提交的 `question_number` 悬空 → 详情页 500；这是必须避开的

### P7 用例管理 + 管理操作审计（收尾）

- 用例：ACM 题单独一个页签，逐组增删改；保存时重写 `cases/` 下的文件（同样原子写）
- 审计：每次管理操作写一行 `admin_log(id, user_id, action, target, detail, create_time)`，
  管理页能看最近 50 条（D5：落库还是只写文件日志）
- 验收：增/改/删用例后判题结果随之变化；审计表能查到"谁在什么时候动了哪道题"

## 九、测试策略

沿用"每步回归 + 每 3~4 步一次完整回归"：

- 新增 `test/admin_regression.sh`（只测管理面）：
  1. 身份矩阵：匿名 / 普通 / 管理员 × 管理 URL 的状态码
  2. 新增 → 判题 → 编辑 → 再判题 → 下线 → 前台不可见（一条完整生命周期）
  3. 非法输入：题号 `abc`、`../x`、超长描述、ACM 无用例
  4. 一致性：手工破坏一个用例文件，列表页必须报出来
- 每次跑完清理测试题目（`_deleted/` 下留痕即可），不污染真实题库
- 现有 `judge_regression.sh` / `async_regression.sh` 必须保持全绿（题目管理不能影响判题）

## 十、决策记录（已拍板，留档）

| 编号 | 问题 | 结论 |
| --- | --- | --- |
| **D1** | 题目存文件还是进数据库 | **进数据库**（方案 B）：元数据入库，正文/用例留文件 |
| **D2** | 题面格式 | **纯文本**，渲染时换行转 `<br>` |
| **D3** | 删除语义 | **软删 + 目录归档** |
| **D4** | 管理员怎么产生 | **手工 SQL** |
| **D5** | 审计 | 先写**日志文件** |
| **D6** | 管理入口 | **导航栏**（role=1 才显示） |

## 十一、节奏建议

按上面的顺序做，**P1 是最关键的一步**（鉴权错了后面全是漏洞），P2 只读零风险，P3/P4 是主要工作量，
P5/P6 收尾。每一步都能独立上线、独立回滚，不会出现"做一半没法用"的中间态。

如果按当前节奏（一次一个模块 + 一轮回归 + 一次提交），预计：

| 阶段 | 预计改动量 | 说明 |
| --- | --- | --- |
| P1 | ~120 行 / 4 文件 | 鉴权 + 导航栏 + 一个空白管理页（**已完成**） |
| P2 | ~200 行 / 5 文件 | 元数据入库 + 迁移脚本 + 读库改造 |
| P3 | ~200 行 / 4 文件 | 列表 + 一致性自检 |
| P4 | ~250 行 / 4 文件 | 新增题目（含表单） |
| P5 | ~150 行 / 3 文件 | 复用 P4 表单 |
| P6 | ~120 行 / 3 文件 | 软删 + 归档 |
| P7 | ~200 行 / 5 文件 | 用例管理 + 审计 + 标签列 |

P4 会略超"单步 ≤ 200 行"的约定，到时候可以拆成「建题目录与文件」和「表单页面」两次提交。
