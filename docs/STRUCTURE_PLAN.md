# 结构重排方案（S 阶段）

> 状态：S1–S2d 已执行（2026-12-07）；S3 完成（S3a infra、S3b model、S3c view、S3d control、S3e app/routes、S3f compile_server，2026-12-07）；S4 完成（assets 收拢 + 导航 partial）；S5 完成（死代码清理、依赖规则、结构验收，2026-12-07）。S 阶段结束。
> 决策依据：用户 2026-12-07 决定「做大重排（顶层 `apps/` + `libs/`），同步所有文件中的路径，
> 每片重排后跑全量回归，无用脚本可删除」。
> 基线：`c521951`，全量回归 569 项全绿（judge 79 / scale 12 / judge_offline 80 / offline 12 /
> async 22 / admin 158 / forum 154 / email 34 / account 44）。

## 1. 原则

1. **纯移动切片不改行为**：`git mv` + include/路径修正，不夹带逻辑修改；发现 bug 单独提交。
2. **每片可独立回滚**：一个切片一个 commit，`git revert` 后能回到可用状态（含 systemd 单元重装）。
3. **每片全量回归**：`sudo ./scripts/test/run_regression.sh --with-offline` 必须 EXIT=0、0 失败、0 跳过；
   结束后 4 个服务、conf、`/admin` 页面正常。
4. **执行顺序保护可用性**：先移共享库与构建依赖，再移 compile_server，最后移 oj_server；
   任何中间提交都保证服务能编译/启动/回归。
5. **不做的事**：不改判题协议/DB schema/接口语义；不引入 CMake 或新框架；不做 UI 重写；
   资产目录收拢放到 S4（避免 S2 同时改 C++ 常量）。

## 2. 现状盘点（S1 前）

| 位置 | 内容 | 问题 |
| --- | --- | --- |
| 根目录 | `cpp-httplib-v0.7.15.zip`、`third_path/`、`.setup/`、`LOCAL_SETUP.md`、`docs/`、`README.md` | 源码/第三方/本机资料混放；zip 与 `third_path` 重复 |
| `OnlineJudge/` | `comm/`、`oj_server/`、`compile_server/`、`dp/`、`deploy/`、`test/`、`tools/`、`FRONTEND_STYLE.md` | 工程根命名不直观；文档分散 |
| `oj_server/` | 24 个头文件 + Makefile + conf + questions + templatehtml + wwwroot + 二进制平铺 | 路由/控制/模型/视图/基础设施无目录边界 |
| `comm/` | `Log/Util/Jwt/Crypto/JudgeToken` 与第三方 `httplib.h` 混放 | 第三方与自研库未分离 |
| `test/` | 12 个回归脚本 + 单测 cc + 编译产物 + `fake_compile_server.py` | 脚本/单测/产物混放 |
| `tools/` | `gen_bank/`、`cleanup_test_data.sh`、`cleanup_backups/` | 工具与运行期备份混放 |
| `third_path/` | 55 个 tracked 文件（cpp-httplib 全源码 2.2M） | 仅需一个 `httplib.h`，其余为冗余；`comm/httplib.h` 与其完全一致（md5 相同） |

代码热点：`oj_server.cc` 1256 行含 69 条路由；`oj_control`/`forum_control`/`admin_model`/`user_control`/`forum_model` 均 1100–1300 行；
模板 21 个（188K）。路径引用：`OnlineJudge/` 约 92 处、`/home/lsir` 约 54 处，分布在 deploy 单元、备份/恢复、回归脚本、README/docs、`.gitignore`。

## 3. 目标结构

```text
my-oj/
├── apps/
│   ├── oj_server/
│   │   ├── app/            # main.cc + routes/（S3 拆分路由）
│   │   ├── control/        # user/forum/admin/oj_control（S3）
│   │   ├── model/          # user/forum/submission/problem/admin/admin_log/email_model（S3）
│   │   ├── view/           # oj_view/forum_view/markdown（S3）
│   │   ├── infra/          # db_conf/mail_sender/mail_queue（S3）
│   │   ├── conf/ questions/
│   │   ├── assets/{templates,static}/   # S4 已收拢
│   │   └── Makefile
│   └── compile_server/
│       ├── app/compile_server.cc
│       ├── core/           # compile/compile_run/run/sandbox（S3）
│       ├── conf/ temp/
│       └── Makefile
├── libs/
│   ├── common/             # CryptoUtil/JudgeToken/JwtUtil/Log/Util（原 comm 去掉 httplib.h）
│   └── vendor/httplib.h    # 仅保留单头文件；third_path 删除
├── db/migrations/          # 原 dp/001–015
├── deploy/                 # systemd 单元、backup/restore、switch_to_ojrun、db.env.example
├── scripts/
│   ├── test/               # 原 test/（回归脚本 + 单测 cc + fixtures）
│   └── tools/              # 原 tools/（gen_bank、cleanup_test_data）
├── docs/                   # 全部文档（FRONTEND_STYLE 移入）
└── README.md
```

依赖规则（写入 `docs/architecture.md`）：
`app/routes` 只做解析/鉴权 → `control` 编排 → `model` 只碰 DB → `view` 只渲染；`infra` 不依赖业务；`libs/common` 不依赖业务。

## 4. 文件映射（S2 执行）

| 现在 | 目标 |
| --- | --- |
| `OnlineJudge/comm/*.hpp`（除 httplib.h） | `libs/common/` |
| `OnlineJudge/comm/httplib.h` | `libs/vendor/httplib.h` |
| `third_path/cpp-httplib-v0.7.15/`（tracked） | 删除；`third_path/ctemplate/` 空目录删除 |
| `OnlineJudge/compile_server/` | `apps/compile_server/` |
| `OnlineJudge/oj_server/` | `apps/oj_server/` |
| `OnlineJudge/dp/` | `db/migrations/` |
| `OnlineJudge/deploy/` | `deploy/` |
| `OnlineJudge/test/` | `scripts/test/` |
| `OnlineJudge/tools/` | `scripts/tools/`（`cleanup_backups/` 仍本地 gitignore） |
| `OnlineJudge/FRONTEND_STYLE.md` | `docs/frontend-style.md` |
| `OnlineJudge/` 顶层 | 删除空壳 |
| `ollama` 等无关文件 | 无 |

## 5. 路径同步清单（每片必须逐项核对）

| 文件/位置 | 需要改的内容 |
| --- | --- |
| `apps/oj_server/Makefile`、`apps/compile_server/Makefile` | `-I` 指向 `libs/common`、`libs/vendor`；源码路径 |
| `deploy/oj_server.service`、`compile_server.service`、`compile_server@.service` | `ExecStart`、`WorkingDirectory`、`ReadWritePaths`、`Documentation`、`EnvironmentFile`；改完 `cp` 到 `/etc/systemd/system` + `daemon-reload` + `restart` |
| `deploy/my-oj-backup.service/.timer`、`backup.sh`、`restore.sh` | 仓库根、题库路径、conf 路径、README 路径、tar 内容 |
| `deploy/switch_to_ojrun.sh` | ACL 的源码/二进制/temp 路径 |
| `scripts/test/*.sh`、`run_regression.sh`、`db_env.sh` | `ROOT`/`OJ_DIR`/`CS_DIR`/二进制/conf/日志路径；systemd 单元名不变 |
| `scripts/tools/cleanup_test_data.sh`、`gen_bank/*.py` | 题目目录、DB 参数、SPEC 引用 |
| `README.md`、`docs/*.md`、`LOCAL_SETUP.md`（本地） | 所有目录树、命令、链接 |
| `.gitignore` | `apps/oj_server/oj_server`、`apps/compile_server/compile_server`、`apps/*/temp/`、`*/questions/_deleted`、`*/questions/.staging`、`**/queue_model_test`、`**/markdown_test`、`**/seccomp_test` 等 |
| `db/migrations/*.sql` 注释、ROADMAP 引用 | 路径更新 |
| `.vscode/launch.json`（本地未跟踪） | 可选更新 |

执行后自查：
```bash
grep -rn "/home/lsir" --exclude-dir=.git --exclude-dir=third_path .   # 只应剩 LOCAL_SETUP/.setup 等本地文件
grep -rn "OnlineJudge/" --exclude-dir=.git --exclude-dir=third_path . # 应为 0
```

## 6. 分片计划与回归

| 切片 | 内容 | 上限 | 回归 |
| --- | --- | --- | --- |
| **S1**（已完成） | 盘点 + 本方案 + ROADMAP/README 更新；删除重复 zip、测试产物、空目录 | 文档/清理 | 全量回归基线 |
| **S2a**（已完成 2026-12-07） | 建 `libs/`，`comm/`→`libs/common`，`httplib.h`→`libs/vendor`；删除 `third_path`；改源码 include（两 Makefile 本无 `-I`）；构建 | ≤300 行 | 全量 |
| **S2b**（已完成 2026-12-07） | `compile_server/`→`apps/compile_server/`；deploy 两单元路径同步并重装；`test/fake_compile_server.py`、`offline_regression.sh`、README 同步 | ≤350 行 | 全量 + 三台判题机 active |
| **S2c**（已完成 2026-12-07） | `oj_server/`→`apps/oj_server/`；deploy `oj_server.service` 路径同步并重装；runner/备份/清理脚本/文档全量同步；二进制重编译 | ≤500 行 | 全量 |
| **S2d**（已完成 2026-12-07） | `dp/`→`db/migrations/`；`test/`→`scripts/test/`；`tools/`→`scripts/tools/`；`FRONTEND_STYLE.md`→`docs/frontend-style.md`；`deploy/` 提升到根；`.vscode` 提根；删除 `OnlineJudge/` 空壳与子 `.gitignore`；`.gitignore` 更新 | ≤400 行 | 全量 |
| **S3** | `oj_server.cc` 拆 `app/`+`routes/`；control/model/view/infra 分目录（纯移动）；**S3a infra、S3b model、S3c view、S3d control、S3e app/routes、S3f compile_server 已完成 2026-12-07** | 每 commit ≤300 行 | 每个域 commit 后全量 |
| **S4** | `templatehtml/`+`wwwroot/`→`assets/{templates,static}/`；C++ 常量同步；导航 partial 抽取（S4b）；页脚各页不同，UI 阶段再统一 | ≤400 行 | 全量 |
| **S5**（已完成 2026-12-07） | 死代码/无用脚本清理；`docs/architecture.md` 依赖规则；结构验收 | ≤250 行 | 全量 |

每个切片完成后固定检查：
1. `make clean && make` 两个应用均成功；
2. `sudo ./scripts/test/run_regression.sh --with-offline` → EXIT=0、0 失败、0 跳过；
3. `systemctl is-active oj_server compile_server compile_server@8082 compile_server@8083` 全 active；8080/8081-8083 监听符合预期；首页 200；
4. `git diff --check`；diff 里除路径/include/构建行外无语义改动；
5. 备份演练：至少 S2c 后手动跑一次 `deploy/backup.sh` 并 `restore.sh` 临时库验证。

## 7. 回滚

- 单个切片：`git revert <commit>`；若切片改了 systemd 单元，需把 revert 后的 `deploy/*.service` 重新 `cp` 到 `/etc/systemd/system` 并 `daemon-reload`，再重启服务。
- 走到 S2c 中途服务异常：`git checkout <上一个绿 commit>` + 重装对应单元 + `make clean && make`，然后恢复。
- 数据无风险：重排不动 DB、题库内容与运行期数据；`backup.sh` 在 S2c 前先手动备份一次。

## 8. 验收标准（S 阶段完成）

- [x] `OnlineJudge/`、`third_path/`、根目录 zip 均不存在（`git ls-files` 已无这些路径）；
- [x] 目标结构（apps/libs/db/deploy/scripts/docs）就位，README 目录树一致；
- [x] 活跃代码/配置里 `OnlineJudge/` 与旧 `/home/lsir/MyOnlineJudge` 引用为 0；例外仅两类且有意保留：`deploy/*.service` 中 systemd 必须的绝对安装路径，以及 ROADMAP/STRUCTURE_PLAN 中描述历史迁移过程的记录文字；
- [x] 两个应用从新路径构建成功，4 个 systemd 服务从新单元启动；
- [x] 全量回归 569 项全绿，备份/恢复演练通过；
- [x] `docs/architecture.md` 写明分层依赖规则，`docs/STRUCTURE_PLAN.md` 标记完成。
- 遗留（不阻塞 S 阶段）：页脚 partial 原计划留到 UI/UX 阶段，2026-12-10 已由 `partials/footer.html` + `{{FOOT}}` 完成；`test_jwt.cc` 已接入 runner；`testcryptoutil.cc` 仍为手动自检程序，未纳入 runner。

## 9. 风险

| 风险 | 应对 |
| --- | --- |
| systemd 已安装单元仍指旧路径 → 服务起不来 | 每片改完 repo 单元立即重装/daemon-reload/restart，先 `systemctl status` 再跑回归 |
| 脚本用相对路径推断仓库根，移动后算错 | 统一改成从脚本位置向上两级/三级推导，跑全量回归验证 |
| 备份/恢复路径漏改，灾备失效 | S2c 后手动备份 + 恢复演练；检查归档 MANIFEST |
| git 重命名识别丢失历史 | 全程 `git mv`；单 commit 内不夹带内容修改 |
| 大 commit 超出用户 ≤1000 行约束 | 按 S2a–d 拆分，每片单独回归；纯 rename 不计行数 |

## 10. 回归基线（S1）

- 提交：`c521951`（M1-6）
- 命令：`sudo ./test/run_regression.sh --with-offline`
- 结果：EXIT=0、0 失败、0 跳过；judge 79 / scale 12 / judge_offline 80 / offline 12 / async 22 / admin 158 / forum 154 / email 34 / account 44
- 服务：oj_server/compile_server/compile_server@8082/8083 active；8081–8083 回环；备份 timer active
