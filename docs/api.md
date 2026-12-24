# 接口参考

系统对外提供两类接口：

- **页面与业务接口**（`oj_server`，端口 8080）：返回 HTML 页面，或返回 `{"code","msg","data"}` 结构的 JSON；
- **判题机内部接口**（`compile_server`，端口由启动参数决定）：只接受带 `X-Judge-Token` 的请求，返回扁平 JSON。

## 约定

- 认证：登录成功后下发 `oj_token` Cookie（`HttpOnly`、`SameSite=Lax`，有效期 2 小时），
  需要登录的接口直接带 Cookie 即可，没有 `Authorization` 头。
- 业务响应（用户/账号类接口）：

  ```json
  { "code": 0, "msg": "登录成功", "data": { } }
  ```

  `code=0` 表示成功；非 0 为业务错误码（见文末），HTTP 状态码同时会反映大类（400/401/403/429/502）。
- 判题接口 `/judge/{题号}` 返回**扁平 JSON**，没有 `code` 包裹，字段见下文。
- 管理端页面与表单提交返回 HTML；表单成功时 `302` 跳回列表页，失败时 `400` 并直接在页面顶部显示原因。
- 管理端表单接口接受 `application/x-www-form-urlencoded`；前端 JS 接口接受 `application/json;charset=utf-8`；草稿接口只接受 JSON。

## 页面路由

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/` | 首页：今日推荐、题单、热门标签、每日一题（浏览器端拉取 `/api/*` 填充） |
| GET | `/all_questions?q=&star=&tag=&p=` | 题库列表，服务端筛选与分页；登录用户多一列状态（匿名"—"） |
| GET | `/question/{题号}` | 作答页（ACE 编辑器；登录后自动保存草稿；难度旁展示该用户状态徽标） |
| GET | `/submissions?q=&star=&p=` | 提交记录，服务端分页 |
| GET | `/submission/{id}` | 提交详情：代码、输出、耗时、内存、失败原因 |
| GET | `/problem_sets` | 公开题单列表（匿名可访问；登录后列表与详情显示完成度） |
| GET | `/problem_set/{id}` | 题单详情：题目列表、登录用户完成度与每题通过标记；不存在或私有返回 404 |
| GET | `/api/recommend?count=3` | 首页练习推荐 JSON：每条含 `number/title/star/status/status_text/status_class`（匿名 status=0） |
| GET | `/api/daily` | 每日一题 JSON：`{status:0,data:{number,title,star,done,status,status_text,status_class,logged_in}}`，按本地日期确定性选取 |
| GET | `/api/problem_sets` | 首页题单入口 JSON：最新 20 个公开题单（首页按左栏高度截取展示），每条含 `id/title/description/item_count/done_count/logged_in` |
| GET | `/api/hot-tags?limit=12` | 首页热门标签 JSON：`{status:0,data:[{name,count}]}`，按题目数量降序，`limit` 取值 1–30，默认 12 |
| GET | `/user/{username}` | 用户主页：做题数、已解决、通过率、最近提交、最近 365 天提交热力图；用户不存在或已封禁返回 404 |
| GET | `/login.html` / `/register.html` | 登录 / 注册页 |
| GET | `/reset.html` / `/account_password.html` | 找回密码 / 修改密码页 |
| GET | `/logout` | 清 Cookie 并跳回首页 |
| GET | `/me` | 当前登录用户信息（导航栏使用） |

状态字段说明（`/api/recommend`、`/api/daily` 及页面状态胶囊共用）：`status` 取 `1` 通过（有 AC）、`2` 尝试过（无 AC 但已有任意提交，含在途/CE/SE/WA/TLE/MLE/RE）、`0` 无记录或匿名（草稿不参与状态）；旧值 `3` 已废弃，`2` 不再是"尝试中"。匿名接口只返回 `0` 且 status 文案为"—"。

## 账号接口

| 方法 | 路径 | 请求体 | 说明 |
| --- | --- | --- | --- |
| POST | `/register/send-code` | `{"email":"a@b.com"}` | 发送注册验证码；60 秒冷却、单邮箱 10 封/天、单 IP 20 封/时 |
| POST | `/register` | `{"username","password","email","code"}` | 注册；验证码正确即视为邮箱已验证 |
| POST | `/login` | `{"account","password"}` | `account` 可以是用户名或邮箱；成功下发 Cookie |
| POST | `/reset/send-code` | `{"email"}` | 发送找回密码验证码；未注册邮箱也返回成功话术（防枚举） |
| POST | `/reset` | `{"email","code","password"}` | 用验证码重置密码；成功后该用户所有旧会话失效 |
| POST | `/account/password` | `{"old_password","new_password"}` | 登录态改密；成功后重签 Cookie，其它设备的旧会话失效 |
| POST | `/account/email/send-code` | `{"email"}` | 给待绑定的新邮箱发验证码；邮箱已被占用返回 `1006` |
| POST | `/account/email` | `{"email","code","password"}` | 换绑主邮箱；验证码 + 当前密码；成功后旧邮箱立即失效 |
| GET | `/verify-email?token=...` | — | 补验证链接（存量未验证账号）；一次性 |
| POST | `/resend-verify` | 空 body | 给当前登录用户重发验证邮件 |

注册/登录/发码均有限流：登录同账号+IP 连错 5 次锁定 10 分钟；验证码 10 分钟有效、错 5 次作废。

## 判题接口

### POST `/judge/{题号}`

需要登录，且账号未被封禁、邮箱已验证。

```json
{ "code": "int main(){ ... }", "input": "可选，自定义输入", "language": "cpp" }
```

异步模式（默认）返回：

```json
{
  "status": 0,
  "verdict": "PENDING",
  "state": "pending",
  "submission_id": 123,
  "reason": "已进入判题队列",
  "stdout": "", "stderr": "", "time": 0, "memory": 0
}
```

`language` 可选，默认 `cpp`，当前支持 `cpp` 与 `python3`；Python 支持 ACM 题与提供 `header.py`/`tail.py` 的函数式题，缺少模板的函数式题返回 `CE`（status `-4`）。

同步模式（`OJ_ASYNC_JUDGE=0`）返回最终结果，另含 `verdict / reason / stdout / stderr / time / memory`：

```json
{ "status": 0, "verdict": "AC", "reason": "答案正确", "stdout": "", "stderr": "", "time": 3, "memory": 1560, "compile_time_ms": 320, "wall_time_ms": 8 }
```

`time` 仍是用户程序的 CPU 时间；`compile_time_ms` 是编译/语法检查耗时（含 Python `py_compile`，编译失败也返回已花费时间），`wall_time_ms` 是运行阶段墙钟时间（ACM 多组用例取最大值）。旧判题机或不支持计时的响应缺省按 0 处理。

错误示例：

| 场景 | HTTP | body |
| --- | --- | --- |
| 未登录 | 401 | `{"code":4001,"msg":"请先登录后再提交代码","data":null}` |
| 账号被封禁 | 403 | `{"code":4003,"msg":"账号已被封禁，请联系管理员","data":null}` |
| 邮箱未验证 | 403 | `{"code":4004,"msg":"请先完成邮箱验证后再提交代码","data":null}` |
| 代码超过 64 KB | 200 | `{"status":-4,"verdict":"CE","reason":"提交的代码过长（上限 64KB）",...}` |
| 不支持的语言 | 200 | `{"status":-1,"verdict":"SE","reason":"不支持的语言：ruby",...}` |
| 函数式题没有 Python 模板 | 200 | `{"status":-4,"verdict":"CE","reason":"本题暂不支持 Python 提交",...}` |
| 题目不存在 | 200 | `{"status":-1,"verdict":"SE","reason":"题目 999 不存在",...}` |

### GET `/submission/{id}/status`

前端轮询用。`state=done` 时一并返回 stdout/stderr、耗时与内存：

```json
{
  "state": "done",
  "verdict": "WA",
  "status": 1,
  "reason": "答案错误：第 2 组测试用例未通过",
  "stdout": "...", "stderr": "",
  "time": 12, "memory": 2048
}
```

## 草稿接口（M4-4a / A1）

登录用户在作答页编辑代码时自动保存；接口只从 HttpOnly Cookie 的 JWT 取身份，**不接受 user_id 参数**，
因此 A 无法读写 B 的草稿。草稿按 **用户 + 题号 + 语言** 隔离，每道题每种语言一份；缺省语言为 `cpp`，
当前支持 `cpp` / `python3`，其它值返回 `1006`。响应统一为 `{"code":0,"msg":"ok","data":{...}}`，
`code!=0` 表示业务失败；所有响应带 `Cache-Control: no-store`。

| 方法 | 路径 | 请求 | 成功响应 | 失败 |
| --- | --- | --- | --- | --- |
| GET | `/api/draft/{题号}?language=cpp` | — | `code=0`，`data={exists,number,language,code,updated_at}`；无草稿时 `exists=false` | 401 未登录；400 题号/语言非法 |
| POST | `/api/draft/{题号}?language=python3` | JSON `{"code":"..."}` | `code=0`，`data={number,language,saved_at,bytes}` | 401；400 题号/语言/JSON 错误/超 64KB/题目不存在；429 同题同语言 1 秒内重复保存 |
| DELETE | `/api/draft/{题号}?language=cpp` | — | `code=0`，`data={number,language,deleted:true}`（幂等，无草稿也返回成功） | 401 未登录；400 语言非法 |

`language` 可省略，省略时按旧客户端行为落到 `cpp`；保存/删除只影响指定语言，读取只返回指定语言。
限制与错误码：未登录 `4001`、封禁 `4003`、参数/JSON `1001~1003`、题目不存在 `1004`、草稿数超 600 份
`1005`、语言非法 `1006`、保存过频 `4290`、内部错误 `5000`。注意：草稿接口的 `1001~1006` 是接口内独立语义，
与全局账号错误码同号不同义（例如 `1004` 在账号接口表示登录失败过多），客户端需按接口域解释。
同一用户同一题同一语言 1 秒内只接受一次保存；单份正文上限 64KB（路由层对 >128KB 的请求体直接 413）。
配额按行（语言 × 题目）计数，覆盖已有草稿不占新名额；旧 key `oj_draft_v1:<uid>:<num>` 只作为 cpp 的本地兜底。

## 管理端接口

管理端全部要求 `user.role=1`，权限与封禁状态每次现查库（不信 JWT 快照）。
未登录返回 401，非管理员返回 403。

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/admin` | 管理首页 |
| GET | `/admin/problems` | 题库列表 + 一致性自检 |
| GET | `/admin/problems/new` | 新增题表单 |
| POST | `/admin/problems/create` | 新增题（先写暂存区，失败回滚） |
| GET | `/admin/problems/{题号}/edit` | 编辑题表单 |
| POST | `/admin/problems/{题号}/update` | 保存编辑 |
| POST | `/admin/problems/{题号}/offline` | 下线并归档到 `_deleted/` |
| POST | `/admin/problems/{题号}/restore` | 从归档恢复 |
| GET | `/admin/problems/{题号}/cases` | ACM 用例列表 |
| POST | `/admin/problems/{题号}/cases/add` | 新增一组用例（≤64 KB，≤200 组） |
| POST | `/admin/problems/{题号}/cases/{序号}/update` | 修改一组用例 |
| POST | `/admin/problems/{题号}/cases/{序号}/delete` | 删除一组用例 |
| POST | `/admin/problems/clean-orphans` | 归档"磁盘有、库里无"的孤儿目录 |

| POST | `/admin/reload` | 重新加载题库（改完题目/模板后用） |
| POST | `/admin/markdown-preview` | 题面 Markdown 预览：`{"text": "..."}` → `{"status":0,"html":"..."}` |
| GET | `/admin/users?q=&status=&p=` | 用户列表（搜索、状态筛选、分页） |
| POST | `/admin/users/{id}/role` | 调整角色（不能改自己、不能降最后一个管理员） |
| POST | `/admin/users/{id}/status` | 封禁/解封（不能封自己、不能封最后一个管理员） |
| POST | `/admin/users/{id}/kick` | 强制下线：递增 `token_version`，旧会话立即失效，账号不受影响 |
| GET | `/admin/machines` | 判题机在线状态与负载 |
| POST | `/admin/recovery` | 手动触发离线判题机恢复探测 |
| GET | `/admin/metrics` | 运行指标页面 |
| GET | `/admin/metrics.json` | 同一份指标的 JSON |
| GET | `/admin/logs?action=&admin=&target=&date=&p=` | 审计日志筛选与分页 |
| GET | `/admin/mail` | 邮件自检：发信配置、后台重试队列计数 |
| POST | `/admin/mail/test` | 发送测试邮件（表单 `to`；失败返回 502 并在页面提示） |
| POST | `/admin/rejudge/submission/{id}` | M3-1 重判单条已判完的提交；异步模式专用，返回 JSON `{status,count,detail}` 或 `{status,reason}` |
| GET | `/admin/problem_sets?q=&p=` | 题单管理列表（含私有；搜索标题、分页） |
| GET | `/admin/problem_sets/new` | 新建题单表单 |
| POST | `/admin/problem_sets/create` | 新建题单（`title`/`description`/`is_public`） |
| GET | `/admin/problem_sets/{id}/edit` | 编辑题单表单 |
| POST | `/admin/problem_sets/{id}/update` | 保存题单信息 |
| POST | `/admin/problem_sets/{id}/delete` | 删除题单及其条目 |
| GET | `/admin/problem_sets/{id}/items` | 题单条目管理页 |
| POST | `/admin/problem_sets/{id}/items/add` | 按题号加题（校验在架与重复） |
| POST | `/admin/problem_sets/{id}/items/{题号}/remove` | 移除条目 |
| POST | `/admin/problem_sets/{id}/items/{题号}/move` | 上移/下移条目（`dir=-1`/`dir=1`） |
| POST | `/admin/rejudge/problem/{题号}` | M3-1 按题批量重判（单次上限 500 条；pending+judging>200 时拒绝） |

题目新增/编辑表单支持可选的 `header_py` / `tail_py` 字段（函数式题）：两者必须同时提供，单份 ≤64KB，
内容原样写入/读取题目目录的 `header.py` / `tail.py`；ACM 题忽略并清空这两个字段。旧调用方提交表单时
不带这两个字段则保留磁盘上已有模板；显式提交空值才会清空。题目页的语言下拉根据磁盘模板派生
（函数式题两文件成对即支持 Python，ACM 题恒支持），不新增数据库列。

重判接口是 JSON 接口，与表单类管理接口不同：成功 `{"status":0,"count":N,"detail":"原结论 AC×3"}`；
被拒绝（同步模式、队列积压、状态已在队列中）返回 HTTP 400 + `{"status":400,"reason":"..."}`；
内部错误返回 500。原结论会写入审计日志（`admin_log.action=rejudge`）。

`/admin/metrics.json` 的 `queue`/`recent`/`machines` 字段与页面同源；M2-1 起 `recent` 额外包含
`failed`（近 1 小时 SE 数）与 `fail_pct`（SE / 已判完），顶层额外包含 `machines_online`/`machines_total`。
D3-b 起 `recent` 还包含 `avg_wait_ms`/`max_wait_ms`、`avg_compile_ms`/`max_compile_ms`、
`avg_run_wall_ms`/`max_run_wall_ms`、`requeues`、`backend_failures`；顶层新增 `distributions`
（`language`/`mode`/`verdict`/`termination` 数组，每项 `key`/`count`/`pct`，termination 另含 `label`）、
`failures`（`total` 与最近失败 `events`）、机器对象新增 `has_stats`/`disk_free_mb`/`temp_bytes`/`running`/
`max_concurrent`，以及 `alerts.active`（活动告警 kind/since/last_notify/detail）和
`alerts.config`（pending_threshold/offline_threshold/fail_rate_pct/fail_min_done/remind_sec）。
指标采样每 60 秒落一条 `metric_sample`（可用 `OJ_METRIC_SAMPLE_INTERVAL_SEC` 调整，`0` 关闭）。

`curl` 示例：

```bash
# 登录并保存 Cookie
curl -s -c /tmp/oj.cookie -X POST http://127.0.0.1:8080/login \
     -H 'Content-Type: application/json' \
     -d '{"account":"alice","password":"Passw0rd123"}'

# 异步提交，拿 submission_id
curl -s -b /tmp/oj.cookie -X POST http://127.0.0.1:8080/judge/13 \
     -H 'Content-Type: application/json' \
     -d '{"code":"#include <iostream>\nint main(){std::cout<<1;}"}'

# 轮询状态
curl -s -b /tmp/oj.cookie http://127.0.0.1:8080/submission/123/status
```

## 论坛接口

论坛页面由服务端渲染 HTML，未登录可读；写操作只接受 `POST`，统一要求登录、账号未封禁、
至少一个已验证邮箱（管理员不豁免）。未登录的写请求返回 `302` 到 `/login.html?next=...`，
其余错误以 HTML 页面呈现并带对应状态码。

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| `GET` | `/forum` | 论坛首页：版块列表、最新讨论、热门讨论 |
| `GET` | `/forum/b/{slug}?sort=latest\|hot&p={page}` | 版块主题列表；`slug` 只允许小写字母、数字、短横线 |
| `GET` | `/forum/q/{number}?kind=all\|solution&sort=latest\|hot&p={page}` | 题目讨论区；`kind=solution` 只看题解 |
| `GET` | `/forum/p/{id}?p={page}` | 帖子详情与回复分页 |
| `GET` | `/forum/new?board={slug}` 或 `?q={number}&kind=solution` | 发帖页；目标版块或题目二选一 |
| `GET` | `/forum/p/{id}/edit` | 编辑页；仅作者或管理员 |
| `POST` | `/forum/posts` | 发帖，字段 `board`/`number`、`kind`、`title`、`body` |
| `POST` | `/forum/p/{id}/edit` | 保存标题与正文（不改变目标） |
| `POST` | `/forum/p/{id}/delete` | 软删除主题（表单需带 `confirm=1`） |
| `POST` | `/forum/p/{id}/replies` | 回复主题，字段 `body` |
| `POST` | `/forum/r/{id}/delete` | 软删除回复 |
| `POST` | `/forum/p/{id}/like` | 点赞/取消主题；JSON，返回 `{"status":0,"liked":true,"like_count":N}` |
| `POST` | `/forum/r/{id}/like` | 点赞/取消回复，返回同上 |
| `POST` | `/forum/p/{id}/accept` | 楼主采纳回复，字段 `reply_id`；仅讨论帖 |
| `GET` | `/forum/mine?tab=posts\|replies&p={page}` | 我的主题 / 我的回复，需登录 |
| `POST` | `/forum/preview` | 预览 Markdown；JSON `{"text":"..."}` → `{"status":0,"html":"..."}` |
| `GET` | `/forum/search?q={keyword}&p={page}` | 搜索未删除主题的标题与正文；关键词 ≤100 字节，`%`/`_` 按字面处理 |
| `POST` | `/forum/p/{id}/report` | 举报主题，字段 `reason`（1..255 字符）；同人同目标只能一次 |
| `POST` | `/forum/r/{id}/report` | 举报回复，字段同上 |

| 状态码 | 含义 |
| --- | --- |
| `302` | 成功（发帖/编辑/删除/回复后跳转）或未登录跳登录页 |
| `400` | 参数校验失败（空白、超长、目标非法），页面保留草稿并给出原因 |
| `401` | 点赞、预览等 JSON 接口未登录 |
| `403` | 邮箱未验证、账号被封禁、无该版块权限、题解无 AC、非作者编辑 |
| `404` | 版块/题目/帖子/回复不存在，或已被软删除（作者与管理员可见「已删除」） |
| `409` | 重复举报同一内容 |
| `429` | 触发频率限制（发帖 60 秒/帖、20 帖/日；回复 20 秒/条、200 条/日；举报 20 条/日） |
| `500` | 数据库或模板异常 |

发帖标题 1..120 字符、正文 1..20000 字节；回复正文 1..10000 字节。频率阈值可用
`OJ_FORUM_POST_INTERVAL`、`OJ_FORUM_POST_DAILY`、`OJ_FORUM_REPLY_INTERVAL`、
`OJ_FORUM_REPLY_DAILY`、`OJ_FORUM_PREVIEW_HOURLY` 覆盖（单位：秒/条/小时）。

### 管理端论坛接口

需要管理员角色；动作成功后 `302` 回管理页，并写入 `admin_log`（`forum_post_hide/restore/pin/unpin/feature/unfeature`、`forum_reply_hide/restore`、`forum_report_resolve/dismiss`，`target` 形如 `post:12`）。

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| `GET` | `/admin/forum?q=&status=-1\|0\|1&p=` | 主题列表；`status` 省略为全部，`0` 正常，`1` 已隐藏 |
| `GET` | `/admin/forum/reports?status=0\|1\|2\|-1&p=` | 举报队列；默认 `0` 待处理，`1` 已处理，`2` 已驳回，`-1` 全部 |
| `POST` | `/admin/forum/p/{id}/hide\|restore\|pin\|unpin\|feature\|unfeature` | 主题治理；隐藏后游客 404 |
| `POST` | `/admin/forum/r/{id}/hide\|restore` | 回复治理；隐藏/恢复同步维护 `reply_count` 与采纳状态 |
| `POST` | `/admin/forum/reports/{id}/resolve\|dismiss` | 处理/驳回举报，字段 `note` 可选 |

## 判题机接口（内部）

所有请求需带 `X-Judge-Token: <judge_token>`；两侧口令为空时不校验。

可选请求头 `X-OJ-Trace-Id`：判题调度层传入的 trace 标识，仅保留字母/数字/`_.=;:-` 并截断到 96 字符；鉴权通过后判题机日志带上该上下文，并输出不含代码/输入输出正文的请求摘要。该头只是日志关联信息，缺失不影响请求成功。

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET | `/hello` | 存活探测，返回 `{"status":0,...}` |
| GET | `/ping` | 带 token 的探测；返回 `status/reason` 与 `temp_bytes`（temp 目录占用）、`disk_free_mb`（磁盘空闲 MB）、`running`/`max_concurrent`（当前/并发上限）；token 不匹配返回 401 |
| POST | `/compile_and_run` | 编译并运行一次（函数式题） |
| POST | `/compile_and_run_batch` | 编译一次、运行多组输入（ACM 题） |

`/compile_and_run_batch` 请求：

```json
{ "code": "...", "inputs": ["1 2\n", "3 4\n"], "language": "cpp" }
```

响应：

```json
{
  "status": 0,
  "reason": "编译成功",
  "compile_time_ms": 320,
  "results": [
    {"status": 0, "reason": "运行成功", "stdout": "3\n", "stderr": "", "truncated": false, "time": 2, "memory": 1024, "wall_time_ms": 5},
    {"status": 1, "reason": "答案错误", "stdout": "", "stderr": "", "truncated": false, "time": 2, "memory": 1024, "wall_time_ms": 4}
  ]
}
```

`status=-2` 表示判题机繁忙（并发已达上限），调度层会把该次提交记为 `SE`。`language` 默认 `cpp`；传 `python3` 时用 Python 解释器运行（ACM 与函数式题）。函数式题由调度层把 `header.py + 用户代码 + tail.py` 组合成完整脚本，`tail.py` 以退出码 0/1/2 表示 AC/WA/RE；`MemoryError` 归一为 `MLE`（status `134`），顶层未捕获异常（stderr 含 Traceback 的退出码 1）归一为 `RE`（status `2`）。`compile_time_ms` 为编译/语法检查墙钟时间，`wall_time_ms` 为本次运行的墙钟时间；`time` 仍为 CPU 时间，`status=-2` 时这些计时字段为 0。

## 业务错误码

| code | HTTP | 含义 |
| --- | --- | --- |
| `0` | 200 | 成功 |
| `1001` | 400 | 参数缺失/格式错误、用户名或密码不符合规则 |
| `1002` | 400 | 用户名已被注册 |
| `1003` | 401 | 用户名或密码错误 |
| `1004` | 429 | 登录失败次数过多，稍后再试 |
| `1005` | 403 | 账号已被封禁 |
| `1006` | 400 | 邮箱已被注册 |
| `1007` | 429 | 验证码发送太频繁（60 秒冷却） |
| `1008` | 429 | 验证码发送量已达上限 |
| `1009` | 400 | 验证码缺失、错误、过期或已使用 |
| `4001` | 401 | 未登录 / 账号不存在 |
| `4003` | 403 | 提交时账号已被封禁 |
| `4004` | 403 | 邮箱未验证，禁止提交 |
| `5000` | 500 | 服务器内部错误（数据库等） |
| `5001` | 502 | 验证码邮件发送失败 |

> `1001~1009` 在账号/注册接口使用；草稿接口复用 `1001~1006` 编号但含义不同（见「草稿接口」节），不要跨接口按编号套用。
