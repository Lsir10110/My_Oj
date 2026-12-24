#!/bin/bash
# ============================================================
# 判题链路回归脚本（S1 + S2）
#
# 覆盖点：
#   1. 判题矩阵：AC / WA / CE / TLE / MLE / RE / SE×2（status 用 shell 约定，见 DEVLOG S4.1）
#   2. 落库校验：本次矩阵恰好新增 6 条，SE 不落库，大输出按 UTF-8 边界截断到 16KB
#   3. 提交记录列表页 /submissions：行数与库一致、verdict 有配色
#   4. 提交详情页 /submission/{id}：正常渲染、404、代码里的 HTML 被转义（防 XSS）
#   5. 标准输入通路：input 真的能送进子进程 stdin，空 input 立即 EOF 不阻塞
#   6. --offline：判题机全下线 -> verdict SE 且 5s 内返回（S1 修复：不再死循环）
#
# 用法：
#   ./scripts/test/judge_regression.sh              # 常规回归（不动服务）
#   ./scripts/test/judge_regression.sh --offline    # 额外测"判题机下线"，会重启 compile_server
#
# 前置：
#   oj_server 监听 $OJ_BASE（默认 8080），compile_server 监听 $OJ_RUNNER（默认 8081），
#   脚本会自己 cd 到项目根目录
#
# 临时环境（scripts/test/test_env.sh）会导出 OJ_BASE/OJ_RUNNER/OJ_JUDGE_TOKEN/OJ_LOG；
# 临时环境下的 --offline 会被拒绝，因为该分支会 pkill 全部 compile_server。
# ============================================================
set -u

cd "$(dirname "$0")/../.." || exit 1
REPO_ABS="$(pwd)"

if [ "${1:-}" = "--offline" ] && [ "${OJ_TEST_ENV:-}" = "1" ]; then
    echo "[STOP] 临时环境不支持 --offline：该分支会 pkill 全部 compile_server，可能误伤生产实例。" >&2
    exit 1
fi

OJ="${OJ_BASE:-http://127.0.0.1:8080}"
# 默认打本机的 8081；排查/灰度时可以指到别的实例（例如临时起的 8099：OJ_RUNNER=http://127.0.0.1:8099）
RUNNER="${OJ_RUNNER:-http://127.0.0.1:8081}"
# 判题机共享口令（S10d）：环境变量优先（临时环境走这里），否则取 compile_server 的本地配置。
TOKEN="${OJ_JUDGE_TOKEN:-}"
[ -z "$TOKEN" ] && TOKEN="$(cat "$(cd "$(dirname "$0")/../.." && pwd)/apps/compile_server/conf/judge_token" 2>/dev/null || true)"
# 判题机的启动命令（--offline 分支恢复环境时用），生产上可覆盖成 systemctl 形式
OJ_START_CMD="${OJ_START_CMD:-}"
USER_NAME="regress01"
USER_PASS="Test12345"
# 带上 uid：root 与 lsir 会分别跑本脚本（runner 的 judge_offline 相位是 root），
# 共用 /tmp/oj_regress_cookie.txt 会因属主 600 导致后来者写不进 cookie、所有提交变成 401。
COOKIE="/tmp/oj_regress_cookie.$(id -u).txt"
TMPD="/tmp/oj_regress_payload"   # email_regression.sh 会复用这里的 acm payload，保持路径不变
PASS=0
FAIL=0
rm -f "$COOKIE"

pick() { python3 -c 'import json,sys;d=json.load(sys.stdin);print(d.get(sys.argv[1],""))' "$1"; }
ok()   { PASS=$((PASS + 1)); echo "  [PASS] $1"; }
bad()  { FAIL=$((FAIL + 1)); echo "  [FAIL] $1"; }

# sql <查询>：直接查库，用来验证"落库"这类 HTTP 层看不到的效果
# 数据库连接参数：环境变量 / /etc/my-oj/db.env 优先，默认本机开发库
. "$(cd "$(dirname "$0")" && pwd)/db_env.sh"
sql() { mysql_oj -N -B -e "$1" 2>/dev/null; }

# check <用例名> <题目号> <payload文件> <期望verdict> <期望status>
check() {
    local name="$1" number="$2" payload="$3" want_v="$4" want_s="$5"
    local resp
    resp=$(curl -s -m 30 -X POST "$OJ/judge/$number" -b "$COOKIE" \
                -H 'Content-Type: application/json' --data-binary "@$payload")
    local got
    got=$(printf '%s' "$resp" | python3 -c '
import json,sys
try:
    d = json.load(sys.stdin)
except Exception:
    print("PARSE_ERROR|-999"); sys.exit()
print("%s|%s" % (d.get("verdict"), d.get("status")))
')
    if [ "$got" = "$want_v|$want_s" ]; then
        ok "$name  (verdict=$want_v status=$want_s)"
    else
        bad "$name  期望 $want_v|$want_s，实际 $got"
    fi
}

cleanup_cookie() { rm -f "$COOKIE"; }
trap cleanup_cookie EXIT

# ---------- 0. 前置检查 ----------
echo "== 0. 服务连通性 =="
if ! curl -s -m 3 -o /dev/null "$OJ/all_questions"; then
    echo "  [FAIL] oj_server($OJ) 未响应，请先启动：cd oj_server && ./oj_server"
    exit 1
fi
ok "oj_server $OJ 可达"
if ! curl -s -m 3 -o /dev/null "$RUNNER/hello"; then
    echo "  [FAIL] compile_server($RUNNER) 未响应，请先启动：cd compile_server && ./compile_server 8081"
    exit 1
fi
ok "compile_server $RUNNER 可达"
ping_json=$(curl -s -m 3 -H "X-Judge-Token: $TOKEN" "$RUNNER/ping" || true)
got=$(printf '%s' "$ping_json" | python3 -c '
import json,sys
try: d = json.load(sys.stdin)
except Exception: print("BAD_JSON"); sys.exit()
vals = [d.get(k) for k in ("temp_bytes", "disk_free_mb", "running", "max_concurrent")]
ok = (d.get("status") == 0 and all(isinstance(v, int) and v >= 0 for v in vals)
      and isinstance(d.get("max_concurrent"), int) and d.get("max_concurrent") >= 1)
print("OK" if ok else "BAD")
' 2>/dev/null || true)
if [ "$got" = "OK" ]; then ok "compile_server /ping 返回资源字段"; else
    bad "compile_server /ping 资源字段异常：期望 OK，实际 ${got:-EMPTY}"
fi

# 0) 单实例检查：httplib 在 Linux 给监听 socket 设了 SO_REUSEPORT，两个 oj_server 能同时绑 8080，
#    内核把请求分给任意一个。若一个是同步、一个是异步，就会出现"探测说同步、判题却拿到 PENDING"的怪象。
#    用 OJ_BASE 指向临时实例时跳过：生产 8080 + 临时 18080 会同时存在，这是测试隔离，不是冲突。
if [ -z "${OJ_BASE:-}" ]; then
    OJ_COUNT=$(pgrep -x oj_server 2>/dev/null | wc -l)
    if [ "$OJ_COUNT" -gt 1 ]; then
        echo "[STOP] 发现 $OJ_COUNT 个 oj_server 进程（SO_REUSEPORT 允许同时绑 8080），结果会随机分到不同实例。"
        echo "       请先 kill 到只剩一个再跑："
        pgrep -ax oj_server | sed 's/^/       /'
        exit 1
    fi
fi

# ---------- 1. 准备测试账号 ----------
# 注册需要邮箱验证码：先发码，再从 log 后端日志里取（accounts 已存在时发码会 1006，忽略即可）
reg_code() {
    curl -s -m 8 -o /dev/null -X POST "$OJ/register/send-code" -H 'Content-Type: application/json' \
        -d "{\"email\":\"$1\"}"
    local i c
    for i in $(seq 1 10); do
        c=$(grep -a "to=$1" "${OJ_LOG:-/tmp/oj.log}" | tail -1 | sed -n 's/.*验证码是：\([0-9]\{6\}\).*/\1/p')
        [ -n "$c" ] && { echo "$c"; return; }
        sleep 0.2
    done
}

echo "== 1. 准备测试账号 =="
REG_EMAIL="$USER_NAME@example.com"
REG_CODE=$(reg_code "$REG_EMAIL")
curl -s -m 5 -o /dev/null -X POST "$OJ/register" -H 'Content-Type: application/json' \
     -d "{\"username\":\"$USER_NAME\",\"password\":\"$USER_PASS\",\"email\":\"$REG_EMAIL\",\"code\":\"$REG_CODE\"}"   # 已存在会返回 1002/1006，忽略
code=$(curl -s -m 5 -o /tmp/oj_regress_login.json -w '%{http_code}' -X POST "$OJ/login" \
       -H 'Content-Type: application/json' \
       -d "{\"username\":\"$USER_NAME\",\"password\":\"$USER_PASS\"}" -c "$COOKIE")
if [ "$code" = "200" ]; then ok "登录成功($USER_NAME)"; else
    bad "登录失败 HTTP $code: $(cat /tmp/oj_regress_login.json)"; exit 1
fi
uid=$(sql "select id from user where username='$USER_NAME'")
if [ -n "$uid" ]; then ok "拿到测试账号 id=$uid"; else
    bad "查不到 $USER_NAME 的 id（app 可能连的不是 l_oj）"; exit 1
fi

# ---------- 2. 生成 payload ----------
mkdir -p "$TMPD"
python3 - "$TMPD" <<'PY'
import json, sys
out = sys.argv[1]
body = """    {
%s
    }
"""
head = """#include <bits/stdc++.h>
using namespace std;
class Solution
{
public:
    bool isPalindrome(int x)
%s
};
"""
def w(name, code, language="cpp"):
    json.dump({"code": code, "input": "", "language": language}, open(out + "/" + name, "w"))

w("ac.json", head % body % "        if (x < 0) return false;\n"
                            "        string s = to_string(x), r = s;\n"
                            "        reverse(r.begin(), r.end());\n"
                            "        return s == r;")
w("ce.json", "#include <bits/stdc++.h>\nint main(){ this_is_not_cpp }\n")
w("tle.json", head % body % "        while (true) {}")
w("mle.json", head % body % "        vector<char> v(100ULL * 1024 * 1024, 1);\n"
                            "        return v[0] == 1;")
w("re.json",  head % body % "        int a = 1, b = 0;\n"
                            "        return a / b == 0;")
# 20000 个中文 = 60000 字节，用来验证落库时的 UTF-8 安全截断
# 只过一半用例：121 判 false（错），-10 判 true（对）-> 应判 WA
w("wa.json", head % body % "        if (x == 121) return false;\n"
                           "        return true;")
# 代码里塞一段 <script>，检查详情页有没有做 HTML 转义
w("xss.json", head % body % "        // <script>alert(1)</script>\n"
                            "        return false;")
w("big.json", head % body % "        for (int i = 0; i < 20000; i++) cout << \"测\";\n"
                            "        return false;")
open(out + "/notjson.txt", "w").write("this is not json")

# ---- ACM 模式（第 13 题 A+B）----
# 这一组是"完整程序 + 读 stdin + 比标准输出"，跟函数式的代码形状完全不同
acm_acm = "#include <iostream>\nusing namespace std;\n" \
          "int main(){long long a=0,b=0;cin>>a>>b;cout<<a+b<<endl;return 0;}\n"
w("acm_ac.json", acm_acm)
w("acm_wa.json", acm_acm.replace("a+b", "a-b"))
w("acm_ce.json", "#include <iostream>\nint main(){ this_is_not_cpp }\n")
w("acm_tle.json", "int main(){ while(true){} }\n")
# 退出码 1：函数式里约定是 WA，ACM 下没有这个约定，应算 RE
w("acm_exit1.json", acm_acm.replace("return 0;", "return 1;"))
# 行尾空格 + 末尾多个空行，应该被抹平后判 AC
w("acm_ws.json", "#include <iostream>\nusing namespace std;\n"
                 "int main(){long long a=0,b=0;cin>>a>>b;cout<<a+b<<\"   \"<<endl<<endl<<endl;return 0;}\n")

# ---- Python 3（M3-2a）ACM ----
# 用第 13 题 A+B 的 3 组用例覆盖 AC/WA/CE/TLE/MLE/RE。
w("py_ac.json", "import sys\na,b=map(int,sys.stdin.read().split())\nprint(a+b)\n", "python3")
w("py_wa.json", "print(0)\n", "python3")
w("py_ce.json", "print(\n", "python3")
w("py_tle.json", "while True:\n    pass\n", "python3")
w("py_mle.json", "a = bytearray(200 * 1024 * 1024)\nprint(len(a))\n", "python3")
w("py_re.json", "raise RuntimeError('boom')\n", "python3")
w("py_badlang.json", "print(1)\n", "ruby")

# ---- Python 函数式题（A3）----
# 12 道函数题都提供 header.py/tail.py：调度层把用户代码与 tail.py 拼起来交给
# compile_server，判题机按完整 Python 脚本运行（退出 0=AC、1=WA、2=RE）。
pyfunc_solutions = {
    1: """class Solution:
    def isPalindrome(self, x: int) -> bool:
        s = str(x)
        return s == s[::-1]
""",
    2: """class Solution:
    def Max(self, v):
        return max(v)
""",
    3: """class Solution:
    def sumArray(self, nums):
        return sum(nums)
""",
    4: """class Solution:
    def twoSum(self, nums, target):
        seen = {}
        for i, x in enumerate(nums):
            if target - x in seen:
                return [seen[target - x], i]
            seen[x] = i
        return []
""",
    5: """class Solution:
    def fib(self, n: int) -> int:
        a, b = 0, 1
        for _ in range(n):
            a, b = b, a + b
        return a
""",
    6: """class Solution:
    def reverseString(self, s):
        s.reverse()
""",
    7: """class ListNode:
    def __init__(self, val=0, next=None):
        self.val = val
        self.next = next
class Solution:
    def mergeTwoLists(self, list1, list2):
        dummy = ListNode()
        cur = dummy
        while list1 and list2:
            if list1.val <= list2.val:
                cur.next = list1; list1 = list1.next
            else:
                cur.next = list2; list2 = list2.next
            cur = cur.next
        cur.next = list1 or list2
        return dummy.next
""",
    8: """class Solution:
    def search(self, nums, target):
        return nums.index(target) if target in nums else -1
""",
    9: """class TreeNode:
    def __init__(self, val=0, left=None, right=None):
        self.val = val
        self.left = left
        self.right = right
class Solution:
    def maxDepth(self, root):
        if not root: return 0
        return 1 + max(self.maxDepth(root.left), self.maxDepth(root.right))
""",
    10: """class Solution:
    def lengthOfLIS(self, nums):
        import bisect
        tails = []
        for x in nums:
            i = bisect.bisect_left(tails, x)
            if i == len(tails): tails.append(x)
            else: tails[i] = x
        return len(tails)
""",
    11: """class Solution:
    def permute(self, nums):
        import itertools
        return [list(p) for p in itertools.permutations(nums)]
""",
    12: """class LRUCache:
    def __init__(self, capacity: int):
        from collections import OrderedDict
        self.capacity = capacity
        self.cache = OrderedDict()
    def get(self, key: int) -> int:
        if key not in self.cache: return -1
        self.cache.move_to_end(key)
        return self.cache[key]
    def put(self, key: int, value: int) -> None:
        if key in self.cache: self.cache.move_to_end(key)
        self.cache[key] = value
        if len(self.cache) > self.capacity:
            self.cache.popitem(last=False)
""",
}
for q, sol in pyfunc_solutions.items():
    w("pyf_%d.json" % q, sol, "python3")

# 第 1 题的 Python 函数式错误矩阵：WA / CE / TLE / MLE / 顶层异常 RE / 方法异常 RE
w("pyf_wa.json", "class Solution:\n    def isPalindrome(self, x: int) -> bool:\n        return False\n", "python3")
w("pyf_ce.json", "class Solution:\n    def isPalindrome(self, x: int) -> bool:\n        return (\n", "python3")
w("pyf_tle.json", "while True:\n    pass\n", "python3")
w("pyf_mle.json", "x = bytearray(200 * 1024 * 1024)\n", "python3")
w("pyf_re.json", "raise RuntimeError('boom')\n", "python3")
w("pyf_re_method.json", "class Solution:\n    def isPalindrome(self, x: int) -> bool:\n        raise RuntimeError('boom')\n", "python3")
w("pyf_re_sysexit.json", "import sys\nclass Solution:\n    def isPalindrome(self, x: int) -> bool:\n        sys.exit(0)\n", "python3")
PY

# ---------- 3. 判题结果矩阵 ----------
# 本脚本断言的是"提交一次、立刻拿到结论"的同步链路（包括"判题机全下线时 10ms 内快速失败"这类
# 时序断言）。异步模式下 /judge 一律先返回 PENDING，这些断言没有意义，所以先探一下模式，
# 不对劲就明确停下来，而不是让 20 多条断言报出看不懂的 SE|-2。
echo "== 1.5 判题模式探测 =="
probe=$(curl -s -m 20 -X POST "$OJ/judge/1" -b "$COOKIE" \
             -H 'Content-Type: application/json' --data-binary "@$TMPD/ac.json")
if [ "$(printf '%s' "$probe" | pick verdict)" = "PENDING" ]; then
    echo "  [STOP] 当前 oj_server 运行在异步模式（现在是默认）。"
    echo "         本脚本测的是同步链路，请这样重启后再跑："
    echo "           OJ_ASYNC_JUDGE=0 ./oj_server"
    echo "         异步模式请跑：./scripts/test/async_regression.sh"
    exit 1
fi
ok "当前是同步模式（verdict=$(printf '%s' "$probe" | pick verdict)）"
if grep -aF "[trace req=" "${OJ_LOG:-/tmp/oj.log}" >/dev/null 2>&1; then
    ok "同步判题日志带 trace req=..."
else
    bad "同步判题日志缺少 trace req=..."
fi

echo "== 2. 判题结果矩阵 =="
before=$(sql "select count(*) from submission")
check "正常提交"      1 "$TMPD/ac.json"  AC  0
# WA 单独发一次：除了结论，还要确认"未通过"的用例信息能带回来
wa_pick=$(curl -s -m 30 -X POST "$OJ/judge/1" -b "$COOKIE" \
          -H 'Content-Type: application/json' --data-binary "@$TMPD/wa.json" \
          | python3 -c 'import json,sys;d=json.load(sys.stdin);print(d["verdict"],d["status"],d["stdout"].count("未通过"))')
if [ "$wa_pick" = "WA 1 2" ]; then ok "部分用例未通过 (WA/1，两条未通过信息可见)"; else
    bad "部分用例未通过 期望 WA 1 2，实际 $wa_pick"
fi
check "编译错误"      1 "$TMPD/ce.json"  CE  -3
check "运行超时"      1 "$TMPD/tle.json" TLE 152
check "内存超限"      1 "$TMPD/mle.json" MLE 134
check "运行错误"      1 "$TMPD/re.json"  RE  136
check "题目不存在"    999 "$TMPD/ac.json" SE  -1
check "请求体非JSON"  1 "$TMPD/notjson.txt" SE -1

# ---------- 4. 落库校验 ----------
echo "== 3. 提交记录落库 =="
after=$(sql "select count(*) from submission")
delta=$(( after - before ))
if [ "$delta" -eq 6 ]; then ok "本次判题新增 $delta 条记录（AC/WA/CE/TLE/MLE/RE）"; else
    bad "落库条数应为 6，实际 $delta"
fi

rows=$(sql "select verdict from submission where user_id=$uid order by id desc limit 6" | paste -sd, -)
if [ "$rows" = "RE,MLE,TLE,CE,WA,AC" ]; then ok "最近 6 条结论与提交顺序一致 ($rows)"; else
    bad "最近 6 条结论异常：$rows"
fi

se_cnt=$(sql "select count(*) from submission where user_id=$uid and question_number='999'")
if [ "${se_cnt:-1}" = "0" ]; then ok "题目不存在不落库"; else
    bad "题目不存在也落库了（$se_cnt 条）"
fi

# 大输出：HTTP 返回完整 60000 字节，落库被截断到 16KB，且不能切坏中文
resp_bytes=$(curl -s -m 30 -X POST "$OJ/judge/1" -b "$COOKIE" \
             -H 'Content-Type: application/json' --data-binary "@$TMPD/big.json" \
             | python3 -c 'import json,sys; print(len(json.load(sys.stdin).get("stdout","").encode()))')
stored=$(sql "select length(stdout) from submission where user_id=$uid order by id desc limit 1")
chars=$(sql "select char_length(stdout) from submission where user_id=$uid order by id desc limit 1")
if [ "$resp_bytes" -gt 60000 ] && [ "$stored" = "16383" ] && [ "$chars" = "5461" ]; then
    ok "大输出截断正确（响应 ${resp_bytes}B，落库 ${stored}B / ${chars}字，未切坏 UTF-8）"
else
    bad "大输出截断异常：响应 ${resp_bytes}B，落库 ${stored}B / ${chars}字"
fi

# ---------- 4. 提交记录列表页（S4）----------
echo "== 4. 提交记录列表页 =="
page=$(curl -s -m 10 "$OJ/submissions")
if echo "$page" | grep -q "提交记录"; then ok "/submissions 正常渲染"; else
    bad "/submissions 没有渲染出页面"
fi
# 服务端分页：每页 20 条，行数 = min(库里的条数, 20)
expect_rows=$(( $(sql "select count(*) from submission") ))
[ "$expect_rows" -gt 20 ] && expect_rows=20
got_rows=$(echo "$page" | grep -c 'class="idlink"')
if [ "$got_rows" -eq "$expect_rows" ]; then
    ok "列表行数与库一致（${got_rows} 条）"
else
    bad "列表行数应为 ${expect_rows}，实际 ${got_rows}"
fi
if echo "$page" | grep -q 'class="pill v-'; then ok "verdict 带上了配色 class"; else
    bad "verdict 没有配色 class"
fi

# 服务端分页与筛选（第 36 轮改造：从前端筛一屏改成后端分页）
total_rows=$(( $(sql "select count(*) from submission") ))
if [ "$total_rows" -gt 20 ]; then
    page2=$(curl -s -m 10 "$OJ/submissions?p=2")
    if echo "$page2" | grep -q '第 2 / '; then ok "第 2 页可访问"; else bad "翻到第 2 页失败"; fi
    rows2=$(echo "$page2" | grep -c 'class="idlink"')
    expect2=$((total_rows - 20))
    [ "$expect2" -gt 20 ] && expect2=20
    if [ "$rows2" -eq "$expect2" ]; then ok "第 2 页也是 ${expect2} 条"; else bad "第 2 页行数应为 ${expect2}，实际 ${rows2}"; fi
else
    ok "提交不足 20 条，跳过分页断言"
fi
wa_total=$(sql "select count(*) from submission where verdict='WA'")
if [ "$wa_total" -gt 0 ]; then
    wapage=$(curl -s -m 10 "$OJ/submissions?verdict=WA")
    if echo "$wapage" | grep -q 'class="pill v-WA"' && ! echo "$wapage" | grep -q 'class="pill v-AC"'; then
        ok "结论筛选只返回 WA"
    else
        bad "结论筛选没有生效"
    fi
else
    ok "库里没有 WA 记录，跳过结论筛选断言"
fi
if curl -s -m 10 "$OJ/submissions?q=zzz_not_exist_9f3a" | grep -q "没有匹配的提交记录"; then
    ok "关键词无结果时显示空态"
else
    bad "关键词筛选没有生效"
fi

# ---------- 5. 提交详情页 ----------
echo "== 5. 提交详情页 =="
sid=$(sql "select max(id) from submission where user_id=$uid")
detail=$(curl -s -m 10 "$OJ/submission/$sid")
if echo "$detail" | grep -q "提交 #$sid"; then ok "详情页正常渲染 (id=$sid)"; else
    bad "详情页没有渲染出 #$sid"
fi
if echo "$detail" | grep -q 'class="pill v-'; then ok "详情页带结论配色"; else
    bad "详情页没有结论配色"
fi
if echo "$detail" | grep -q 'class="stdout"'; then ok "详情页显示了运行输出"; else
    bad "详情页没有输出块"
fi
code404=$(curl -s -o /dev/null -w '%{http_code}' "$OJ/submission/999999")
if echo "$detail" | grep -q "答案错误：部分测试用例未通过"; then ok "详情页展示结论说明（reason）"; else
    bad "详情页没有展示结论说明"
fi
if echo "$detail" | grep -q "输出过长"; then ok "详情页提示输出被截断"; else
    bad "详情页没有提示输出截断"
fi
if [ "$code404" = "404" ]; then ok "不存在的记录返回 404"; else
    bad "不存在的记录应返回 404，实际 $code404"
fi

# XSS：代码原样写进 <pre>，必须转义，否则详情页会执行别人的脚本
curl -s -m 30 -X POST "$OJ/judge/1" -b "$COOKIE" \
     -H 'Content-Type: application/json' --data-binary "@$TMPD/xss.json" >/dev/null
xid=$(sql "select max(id) from submission")
xpage=$(curl -s -m 10 "$OJ/submission/$xid")
if echo "$xpage" | grep -q '&lt;script&gt;' && ! echo "$xpage" | grep -q '<script>alert'; then
    ok "代码里的 HTML 被转义（防 XSS）"
else
    bad "详情页把 <script> 原样输出了"
fi

# ---------- 6. 标准输入通路 ----------
# 这一节直接打 compile_server，绕过 oj_server：现在题库全是"函数式"判题，
# tail.cpp 不读 stdin，只有直接调 compile_server 才能验证 input 字段有没有生效。
echo "== 6. 标准输入通路 =="
python3 - "$TMPD" <<'PYEOF'
import json, sys
out = sys.argv[1]
prog = '''#include <iostream>
int main() {
    long long a = 0, b = 0;
    if (!(std::cin >> a >> b)) { std::cout << "READ_FAIL" << std::endl; return 0; }
    std::cout << a + b << std::endl;
    return 0;
}
'''
json.dump({"code": prog, "input": "3 4\n", "cpu_limit": 1, "mem_limit": 30000}, open(out + "/stdin_ok.json", "w"))
json.dump({"code": prog, "input": "", "cpu_limit": 1, "mem_limit": 30000}, open(out + "/stdin_eof.json", "w"))
PYEOF
pick_runner() { python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("status"), (d.get("stdout") or "").strip()))'; }

got=$(curl -s -m 30 -X POST "$RUNNER/compile_and_run" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/stdin_ok.json" | pick_runner)
if [ "$got" = "0|7" ]; then ok "input 送进了子进程 stdin（3 4 -> 7）"; else
    bad "stdin 没生效：期望 0|7，实际 $got"
fi

got=$(curl -s -m 30 -X POST "$RUNNER/compile_and_run" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/stdin_eof.json" | pick_runner)
if [ "$got" = "0|READ_FAIL" ]; then ok "空 input 时立刻 EOF（不会去读服务端的终端）"; else
    bad "空 input 表现异常：期望 0|READ_FAIL，实际 $got"
fi

got=$(curl -s -m 30 -X POST "$RUNNER/compile_and_run" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/stdin_ok.json" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("compile_time_ms",0) > 0, d.get("wall_time_ms",0) > 0))')
if [ "$got" = "True|True" ]; then ok "compile_server 单次接口返回 compile_time_ms / wall_time_ms"; else
    bad "compile_server 单次接口缺少 D3 计时字段：期望 True|True，实际 $got"
fi

# ---------- 6.1 批量接口（编译一次、跑多组） ----------
echo "== 6.1 批量接口 =="
python3 - "$TMPD" <<'PYEOF'
import json, sys
out = sys.argv[1]
prog = """
#include <iostream>
int main() {
    int n = 0;
    if (!(std::cin >> n)) return 0;
    for (int i = 0; i < n; i++) std::cout << "AB";
    std::cout << std::endl;
    return 0;
}
"""
json.dump({"code": prog, "inputs": ["100\n", "1\n"], "cpu_limit": 1, "mem_limit": 30000}, open(out + "/batch.json", "w"))
json.dump({"code": "int main(){ this_is_not_cpp }", "inputs": ["1\n"], "cpu_limit": 1, "mem_limit": 30000}, open(out + "/batch_ce.json", "w"))
PYEOF
pick_batch() { python3 -c 'import json,sys; d=json.load(sys.stdin); rs=d.get("results") or []; print("%s|%s|%s" % (d.get("status"), len(rs), ",".join(str(len((r.get("stdout") or "").encode())) for r in rs)))'; }

got=$(curl -s -m 60 -X POST "$RUNNER/compile_and_run_batch" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/batch.json" | pick_batch)
if [ "$got" = "0|2|201,3" ]; then
    ok "批量接口：编译一次跑 2 组，后一组输出不含上一组残留（201,3）"
else
    bad "批量接口异常：期望 0|2|201,3，实际 $got"
fi

got=$(curl -s -m 60 -X POST "$RUNNER/compile_and_run_batch" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/batch_ce.json" | pick_batch)
if [ "$got" = "-3|0|" ]; then
    ok "批量接口：编译失败时 results 为空数组"
else
    bad "批量接口编译失败处理异常：期望 -3|0|，实际 $got"
fi

got=$(curl -s -m 60 -X POST "$RUNNER/compile_and_run_batch" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/batch.json" | python3 -c 'import json,sys; d=json.load(sys.stdin); rs=d.get("results") or []; print("%s|%s|%s|%s|%s" % (d.get("compile_time_ms",0) > 0, len(rs) == 2, all(r.get("wall_time_ms",0) > 0 for r in rs), d.get("wall_time_ms",0) > 0, d.get("wall_time_ms",0) == max([r.get("wall_time_ms",0) for r in rs], default=0)))')
if [ "$got" = "True|True|True|True|True" ]; then
    ok "批量接口返回顶层 compile_time_ms、wall_time_ms（用例最大值）与各用例 wall_time_ms"
else
    bad "批量接口 D3 计时字段异常：期望 True|True|True|True|True，实际 $got"
fi

# ---------- 6.2 文件系统沙箱（N3） ----------
# 这几条直接打 compile_server：用户程序应当只能读系统目录、只能写自己的 temp。
# /proc 与 /tmp 都是"权限上人人可读可写"、但不在白名单里的路径，所以能区分出
# "是 Landlock 在拦"而不是"碰巧目录权限不让进"。
echo "== 6.2 文件系统沙箱（N3） =="
SECRET_PATH="$REPO_ABS/apps/oj_server/user_model.hpp" python3 - "$TMPD" <<'PYEOF'
import json, os, sys
out = sys.argv[1]
secret = os.environ.get("SECRET_PATH", "/tmp/secret")
def w(name, code):
    json.dump({"code": code, "input": "", "cpu_limit": 1, "mem_limit": 30000}, open(out + "/" + name, "w"))

w("sb_proc.json", r'''
#include <cstdio>
int main() {
    FILE *f = fopen("/proc/self/status", "r");
    if (f) { fclose(f); printf("PROC_OK\n"); } else { printf("PROC_DENIED\n"); }
    return 0;
}
''')
w("sb_write.json", r'''
#include <cstdio>
int main() {
    FILE *f = fopen("/tmp/oj_sandbox_escape.txt", "w");
    if (f) { fclose(f); printf("WRITE_OUTSIDE_OK\n"); } else { printf("WRITE_OUTSIDE_DENIED\n"); }
    return 0;
}
''')
w("sb_secret.json", r'''
#include <cstdio>
int main() {
    FILE *f = fopen("__SECRET_PATH__", "r");
    if (f) { fclose(f); printf("SECRET_OK\n"); } else { printf("SECRET_DENIED\n"); }
    return 0;
}
'''.replace("__SECRET_PATH__", secret))
PYEOF

got=$(curl -s -m 30 -X POST "$RUNNER/compile_and_run" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/sb_proc.json" | pick_runner)
if [ "$got" = "0|PROC_DENIED" ]; then ok "/proc 不在白名单，用户程序读不到"; else
    bad "读 /proc 没有被沙箱拦住：期望 0|PROC_DENIED，实际 $got"
fi

got=$(curl -s -m 30 -X POST "$RUNNER/compile_and_run" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/sb_write.json" | pick_runner)
if [ "$got" = "0|WRITE_OUTSIDE_DENIED" ]; then ok "temp 之外不可写（/tmp 被拦）"; else
    bad "写 temp 之外没有被拦住：期望 0|WRITE_OUTSIDE_DENIED，实际 $got"
fi

got=$(curl -s -m 30 -X POST "$RUNNER/compile_and_run" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/sb_secret.json" | pick_runner)
if [ "$got" = "0|SECRET_DENIED" ]; then ok "题目之外的源码（oj_server）读不到"; else
    bad "能读到 oj_server 源码：期望 0|SECRET_DENIED，实际 $got"
fi

# ---------- 6.3 Python 3 判题（M3-2a）----------
echo "== 6.3 Python 3 判题 =="
# 第 13 题是 ACM A+B，3 组用例；Python 走同一套 batch 接口。
check "Python AC"          13 "$TMPD/py_ac.json"  AC  0
check "Python WA"          13 "$TMPD/py_wa.json"  WA  1
check "Python CE"          13 "$TMPD/py_ce.json"  CE  -3
check "Python TLE"         13 "$TMPD/py_tle.json" TLE 152
check "Python MLE"         13 "$TMPD/py_mle.json" MLE 134
check "Python RE"          13 "$TMPD/py_re.json"  RE  2
check "Python 非法语言"     13 "$TMPD/py_badlang.json" SE -1
for q in 1 2 3 4 5 6 7 8 9 10 11 12; do
    check "Python 函数题 AC #$q" "$q" "$TMPD/pyf_$q.json" AC 0
done
check "Python 函数题 WA"      1 "$TMPD/pyf_wa.json" WA 1
check "Python 函数题 CE"      1 "$TMPD/pyf_ce.json" CE -3
check "Python 函数题 TLE"     1 "$TMPD/pyf_tle.json" TLE 152
check "Python 函数题 MLE"     1 "$TMPD/pyf_mle.json" MLE 134
check "Python 函数题顶层异常" 1 "$TMPD/pyf_re.json" RE 2
check "Python 函数题方法异常" 1 "$TMPD/pyf_re_method.json" RE 2
check "Python 函数题方法内 SystemExit" 1 "$TMPD/pyf_re_sysexit.json" RE 2

pylang=$(sql "select language from submission where user_id=$uid order by id desc limit 1")
if [ "$pylang" = "python3" ]; then ok "Python 提交 language 落库"; else
    bad "Python 提交 language 落库异常：$pylang"
fi
pyid=$(sql "select max(id) from submission where user_id=$uid and language='python3'")
pydetail=$(curl -s -m 10 "$OJ/submission/$pyid")
if echo "$pydetail" | grep -q "Python 3"; then ok "Python 详情页显示语言"; else
    bad "Python 详情页没有显示 Python 3"
fi
pylist=$(curl -s -m 10 "$OJ/submissions")
if echo "$pylist" | grep -q "Python 3"; then ok "Python 列表页显示语言"; else
    bad "Python 列表页没有显示 Python 3"
fi

# 直接打 compile_server 的 Python 批量接口，确认语言参数在 API 层也生效。
python3 - "$TMPD" <<'PYEOF'
import json, sys
out = sys.argv[1]
json.dump({"code": "import sys\nprint(sum(map(int, sys.stdin.read().split())))\n",
           "inputs": ["1 2\n", "3 4\n"], "language": "python3",
           "cpu_limit": 1, "mem_limit": 30000}, open(out + "/py_batch.json", "w"))
PYEOF
got=$(curl -s -m 30 -X POST "$RUNNER/compile_and_run_batch" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
        --data-binary "@$TMPD/py_batch.json" | python3 -c 'import json,sys; d=json.load(sys.stdin); rs=d.get("results") or []; print("%s|%s|%s" % (d.get("status"), len(rs), ",".join(str(len((r.get("stdout") or "").encode())) for r in rs)))')
if [ "$got" = "0|2|2,2" ]; then ok "compile_server Python 批量接口（2 组输出 3/7）"; else
    bad "compile_server Python 批量接口异常：期望 0|2|2,2，实际 $got"
fi

# ---------- 7. 判题机下线 ----------
OFFLINE_SKIPPED=0
if [ "${1:-}" = "--offline" ]; then
    echo "== 7. 判题机下线（S1 死循环回归）=="
    # 判题机可能不属于当前用户（systemd 以 ojr run 拉起），kill 不掉就不能做本节：
    # 悄悄杀不掉会让后面"应该快速失败"的断言变成假失败，所以先探测再决定做不做。
    if [ -n "$(pgrep -x compile_server)" ] && ! kill -0 "$(pgrep -x compile_server | head -1)" 2>/dev/null; then
        echo "  [SKIP] 当前用户 ($(id -un)) 无权停止 compile_server（归 $(ps -o user= -C compile_server | head -1 | tr -d ' ') 所有）。"
        echo "         想看本节，用 root 跑："
        echo "         OJ_START_CMD='sudo systemctl restart compile_server' sudo -E ./scripts/test/judge_regression.sh --offline"
        OFFLINE_SKIPPED=1
    fi
    if [ -z "$OFFLINE_SKIPPED" ]; then
    pkill -x compile_server
    sleep 1
    start=$(date +%s%N)
    resp=$(curl -s -m 30 -X POST "$OJ/judge/1" -b "$COOKIE" \
                -H 'Content-Type: application/json' --data-binary "@$TMPD/ac.json")
    end=$(date +%s%N)
    cost_ms=$(( (end - start) / 1000000 ))
    got=$(printf '%s' "$resp" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("verdict"), d.get("status")))')
    if [ "$got" = "SE|-2" ] && [ "$cost_ms" -lt 5000 ]; then
        ok "判题机全下线时快速失败 (verdict=SE status=-2, ${cost_ms}ms)"
    else
        bad "判题机全下线时表现异常：$got, ${cost_ms}ms"
    fi

    # 恢复环境：重启 compile_server，并给 oj_server 发 SIGQUIT 触发 OnlineMachine
    # 注意：必须 setsid + disown + 三件套重定向，否则子进程会继承脚本的 stdout 管道，
    #       脚本看似跑完了、终端却一直挂着不返回。
    # 启动方式可以用 OJ_START_CMD 覆盖：生产上如果判题机是 systemd 拉起的（以 ojr run 运行），
    # 直接 ./compile_server 会以当前用户重启，和线上身份不一致；这时设
    #   OJ_START_CMD="sudo systemctl restart compile_server"
    # 即可。默认值保持单机开发的用法不变。
    if [ -n "$OJ_START_CMD" ]; then
        ( cd "$REPO_ABS/apps/compile_server" && eval "$OJ_START_CMD" ) </dev/null >>/tmp/compile_server.log 2>&1
    else
        cd "$REPO_ABS/apps/compile_server"
        setsid ./compile_server 8081 </dev/null >/tmp/compile_server.log 2>&1 &
        disown
        cd "$REPO_ABS"
    fi
    # 等 8081 真的开始 accept 再恢复：只 sleep 固定秒数会遇到"机器被标记在线但其实还没监听"
    for _ in $(seq 1 40); do
        [ "$(curl -s -o /dev/null -m 1 -w '%{http_code}' "$RUNNER/hello")" = "200" ] && break
        sleep 0.2
    done
    kill -QUIT "$(pgrep -x oj_server)" 2>/dev/null
    # SIGQUIT 只是把两台机器都标回在线（它不会去探测），所以第一次可能正好挑到没起的 8082，
    # 允许它内部重试一次；这里再兜 3 轮，避免偶发的"恢复后仍判 SE"
    got=""
    for _ in 1 2 3; do
        got=$(curl -s -m 30 -X POST "$OJ/judge/1" -b "$COOKIE" \
                    -H 'Content-Type: application/json' --data-binary "@$TMPD/ac.json" \
                    | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("verdict"), d.get("status")))')
        [ "$got" = "AC|0" ] && break
        sleep 1
    done
    if [ "$got" = "AC|0" ]; then ok "恢复后再判 (verdict=AC status=0)"; else
        bad "恢复后再判 期望 AC|0，实际 $got"
    fi
    fi   # OFFLINE_SKIPPED
fi

# ---------- 8. ACM 模式（第 13 题试点）----------
echo "== 8. ACM 模式 =="
if curl -s "$OJ/all_questions" | grep -q "A+B问题"; then ok "题库里能看到 ACM 试点的第 13 题"; else
    bad "题库里没有 A+B问题"
fi
if curl -s "$OJ/question/13" | grep -q "ACM 模式"; then ok "题目页标明了 ACM 模式"; else
    bad "题目页没有 ACM 模式说明"
fi
check "ACM 全部通过"   13 "$TMPD/acm_ac.json" AC  0
resp=$(curl -s -m 30 -X POST "$OJ/judge/13" -b "$COOKIE" -H 'Content-Type: application/json' \
            --data-binary "@$TMPD/acm_ac.json")
got=$(printf '%s' "$resp" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s|%s" % (d.get("verdict"), d.get("compile_time_ms",0)>0, d.get("wall_time_ms",0)>0))')
if [ "$got" = "AC|True|True" ]; then
    ok "ACM 响应包含 compile_time_ms / wall_time_ms"
else
    bad "ACM 响应缺少 D3 计时字段：期望 AC|True|True，实际 $got"
fi
acm_lastid=$(sql "select max(id) from submission where question_number='13'")
acm_mode=$(sql "select mode from submission where id=$acm_lastid")
if [ "$acm_mode" = "acm" ]; then
    ok "ACM 提交落库 mode=acm（id=$acm_lastid）"
else
    bad "ACM 提交 mode 快照不对：id=$acm_lastid 读到 '$acm_mode'"
fi
check "ACM 答案错误"   13 "$TMPD/acm_wa.json" WA  1
check "ACM 编译错误"   13 "$TMPD/acm_ce.json" CE  -3
check "ACM 运行超时"   13 "$TMPD/acm_tle.json" TLE 152
check "ACM 退出码 1"   13 "$TMPD/acm_exit1.json" RE 1
check "ACM 行尾空白"   13 "$TMPD/acm_ws.json"  AC 0

# K2：题面走 Markdown 渲染（第 14 题含 "<=" 文本，可顺带验证转义）
md_page=$(curl -s "$OJ/question/14")
echo "$md_page" | grep -q 'class="copy md"' && ok "题面用 Markdown 容器渲染" \
    || bad "题面没有 Markdown 容器"
echo "$md_page" | grep -q '<p>给定一个长度为 n 的整数数组' && ok "题面段落被渲染成 <p>" \
    || bad "题面段落没有渲染成 <p>"
echo "$md_page" | grep -q '1 &lt;= n' && ok "题面里的 < 被转义（防注入）" \
    || bad "题面里的 < 没有被转义"

# WA 的返回里应该带回"你的输出 / 期望输出"，方便用户自己对
acm_diff=$(curl -s -m 30 -X POST "$OJ/judge/13" -b "$COOKIE" \
           -H 'Content-Type: application/json' --data-binary "@$TMPD/acm_wa.json" \
           | python3 -c 'import json,sys;d=json.load(sys.stdin);print(d["verdict"], "第 1 组" in d["reason"], "期望输出" in d["stdout"])')
if [ "$acm_diff" = "WA True True" ]; then ok "ACM 答案错误时带回第几组 + 输出对比"; else
    bad "ACM 答案错误详情 期望 'WA True True'，实际 $acm_diff"
fi

# ACM 的提交也要落库，且能按题号查出来
acm_rows=$(sql "select count(*) from submission where question_number='13'")
if [ "$acm_rows" -ge 7 ]; then ok "ACM 提交已落库（$acm_rows 条）"; else
    bad "ACM 提交落库条数不足，实际 $acm_rows"
fi

# ---------- 9. 耗时 / 内存度量（S9） ----------
echo "== 9. 耗时 / 内存度量 =="
resp=$(curl -s -m 30 -X POST "$OJ/judge/1" -b "$COOKIE" -H 'Content-Type: application/json' \
            --data-binary "@$TMPD/ac.json")
got=$(printf '%s' "$resp" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("time",0) > 0, d.get("memory",0) > 0))')
if [ "$got" = "True|True" ]; then
    ok "AC 提交带回了耗时与峰值内存"
else
    bad "耗时/内存缺失：$got"
fi
got=$(printf '%s' "$resp" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("compile_time_ms",0) > 0, d.get("wall_time_ms",0) > 0))')
if [ "$got" = "True|True" ]; then
    ok "函数式 AC 响应包含 compile_time_ms / wall_time_ms"
else
    bad "函数式 AC 响应缺少 D3 计时字段：期望 True|True，实际 $got"
fi

lastid=$(sql "select max(id) from submission")
row=$(sql "select time_ms, memory_kb from submission where id=$lastid")
if [ -n "$row" ] && [ "$row" != "0	0" ]; then
    ok "耗时/内存已落库（id=$lastid: $row）"
else
    bad "耗时/内存没落库：id=$lastid 的 time_ms/memory_kb 是 '$row'"
fi
row=$(sql "select compile_time_ms, run_wall_ms, mode from submission where id=$lastid")
d3_ok=$(printf '%s' "$row" | awk -F'\t' '{print ($1 > 0 && $2 > 0 && $3 == "func") ? "1" : "0"}')
if [ "$d3_ok" = "1" ]; then
    ok "编译/墙钟计时与 mode=func 已落库（id=$lastid: $row）"
else
    bad "编译/墙钟计时或 mode 没落库：id=$lastid 读到 '$row'"
fi

page=$(curl -s "$OJ/submission/$lastid")
if echo "$page" | grep -q "峰值内存" && echo "$page" | grep -qE "[0-9]+ ms / [0-9]+(\.[0-9]+)? MB"; then
    ok "详情页显示了运行耗时与峰值内存"
else
    bad "详情页没有显示耗时/内存"
fi

resp=$(curl -s -m 30 -X POST "$OJ/judge/1" -b "$COOKIE" -H 'Content-Type: application/json' \
            --data-binary "@$TMPD/ce.json")
got=$(printf '%s' "$resp" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("verdict"), d.get("time",-1)))')
if [ "$got" = "CE|0" ]; then
    ok "编译错误没有运行过，耗时为 0"
else
    bad "编译错误的耗时不对：$got"
fi
got=$(printf '%s' "$resp" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("compile_time_ms",0) > 0, d.get("wall_time_ms",-1)))')
if [ "$got" = "True|0" ]; then
    ok "编译错误仍有 compile_time_ms，且 wall_time_ms=0"
else
    bad "编译错误计时不对：期望 True|0，实际 $got"
fi

# ---------- 10. 代码大小 / 请求体上限（S10-1） ----------
echo "== 10. 代码大小与请求体上限 =="
python3 - "$TMPD" <<'PYEOF'
import json, sys
out = sys.argv[1]
huge = "int main(){return 0;}\n" + "// padding\n" * 8000   # 约 86KB，超过 64KB 上限
json.dump({"code": huge}, open(out + "/code_too_long.json", "w"))
PYEOF

resp=$(curl -s -m 30 -X POST "$OJ/judge/1" -b "$COOKIE" -H 'Content-Type: application/json' \
            --data-binary "@$TMPD/code_too_long.json")
got=$(printf '%s' "$resp" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s|%s" % (d.get("verdict"), d.get("status"), "代码过长" in d.get("reason","")))')
if [ "$got" = "CE|-4|True" ]; then
    ok "超过 64KB 的代码直接被拒（CE，不发往判题机）"
else
    bad "超大代码处理异常：期望 CE|-4|True，实际 $got"
fi

# 后端自己也要挡住：绕过 oj_server 直连 8081
resp=$(curl -s -m 30 -X POST "$RUNNER/compile_and_run" -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
            --data-binary "@$TMPD/code_too_long.json")
got=$(printf '%s' "$resp" | python3 -c 'import json,sys; d=json.load(sys.stdin); print("%s|%s" % (d.get("status"), "代码过长" in d.get("reason","")))')
if [ "$got" = "-4|True" ]; then
    ok "compile_server 自己也挡住超大代码（双保险）"
else
    bad "compile_server 没有挡住超大代码：期望 -4|True，实际 $got"
fi

# ---------- 11. 并发上限（S10-2） ----------
echo "== 11. 并发上限 =="
counts=$(python3 - "$TMPD" "$RUNNER" "$TOKEN" <<'PYEOF'
import json, subprocess, sys, concurrent.futures
tmpd, runner, token = sys.argv[1], sys.argv[2], sys.argv[3]
# 1.5s 墙钟睡眠：名额被占住，后来的请求应该立刻拿到"繁忙"
code = "#include <unistd.h>\nint main(){usleep(1500000);return 0;}"
path = tmpd + "/slow.json"
open(path, "w").write(json.dumps({"code": code, "input": "", "cpu_limit": 5, "mem_limit": 30000}))

def fire(_):
    out = subprocess.run(["curl", "-s", "-m", "30", "-X", "POST", runner + "/compile_and_run",
                          "-H", "Content-Type: application/json", "-H", "X-Judge-Token: " + token,
                          "--data-binary", "@" + path],
                         capture_output=True, text=True).stdout
    try:
        d = json.loads(out)
    except Exception:
        return "bad"
    return "busy" if d.get("status") == -2 and "繁忙" in (d.get("reason") or "") else "ok"

with concurrent.futures.ThreadPoolExecutor(max_workers=10) as ex:
    res = list(ex.map(fire, range(10)))
print("%d %d" % (res.count("ok"), res.count("busy")))
PYEOF
)
ok_cnt=${counts% *}
busy_cnt=${counts#* }
if [ "${ok_cnt:-0}" -ge 1 ] && [ "${busy_cnt:-0}" -ge 1 ]; then
    ok "并发超过上限时立刻返回繁忙（放行 $ok_cnt 个，繁忙 $busy_cnt 个）"
else
    bad "并发上限没生效：放行=$ok_cnt 繁忙=$busy_cnt"
fi

# ---------- 12. 输出上限（S10-3） ----------
echo "== 12. 输出上限 =="
out=$(python3 - "$RUNNER" "$TOKEN" <<'PYEOF'
import json, subprocess, sys
runner, token = sys.argv[1], sys.argv[2]

def run(code, cpu=2, mem=65536):
    body = json.dumps({"code": code, "input": "", "cpu_limit": cpu, "mem_limit": mem})
    out = subprocess.run(["curl", "-s", "-m", "60", "-X", "POST", runner + "/compile_and_run",
                          "-H", "Content-Type: application/json", "-H", "X-Judge-Token: " + token,
                          "-d", body],
                         capture_output=True, text=True).stdout
    return json.loads(out)          # 非法 UTF-8 会在这里直接抛异常

# 写了 1.5MB 但没超 4MB 磁盘限制：能正常结束，读取侧截到 1MB 并标记 truncated
d1 = run('#include <cstdio>\nint main(){for(int i=0;i<1500000;i++)fputc(97,stdout);return 0;}')
# 死循环狂写：撞 RLIMIT_FSIZE(4MB) 被 SIGXFSZ(153) 打断，不该变成 TLE
d2 = run('#include <cstdio>\nint main(){char b[4096];for(int i=0;i<4096;i++)b[i]=65;while(1)fwrite(b,1,4096,stdout);return 0;}', cpu=10)
# 中文被硬切在 1MB 处：必须回退到完整字符，否则这里 json.loads 就报错
d3 = run('#include <cstdio>\nint main(){for(int i=0;i<600000;i++)fputs("测",stdout);return 0;}', cpu=10)
print("%d %d %d %d %d %d %d" % (
    d1.get("status") == 0 and d1.get("truncated") is True and len(d1["stdout"]) == 1048576,
    d2.get("status") == 153 and "输出过多" in (d2.get("reason") or ""),
    d3.get("truncated") is True and d3["stdout"].endswith("测"),
    len(d1.get("stdout", "")),
    d2.get("status", -999),
    len(d3.get("stdout", "")),
    len(d3.get("stdout", "").encode("utf-8"))))
PYEOF
)
read -r c1 c2 c3 l1 st2 l3 b3 < <(echo "$out")
[ "$c1" = "1" ] && ok "1.5MB 输出被截到 1MB 并标记 truncated（len=$l1）" || bad "1.5MB 输出截断不符合预期（len=$l1）"
[ "$c2" = "1" ] && ok "死循环狂写被 SIGXFSZ 打断（status=$st2，输出过多）" || bad "狂写没有被限制住（status=$st2）"
[ "$c3" = "1" ] && ok "中文输出在 1MB 处按字符边界截断（${l3} 字符 / ${b3} 字节）" || bad "中文截断切坏了字符"

# ---------- 13. 判题机 token（S10d） ----------
echo "== 13. 判题机 token =="
body='{"code":"#include <iostream>\nint main(){std::cout<<1;return 0;}","input":"","cpu_limit":1,"mem_limit":30000}'
c_no=$(curl -s -o /dev/null -m 5 -w '%{http_code}' -X POST "$RUNNER/compile_and_run" \
        -H 'Content-Type: application/json' -d "$body")
c_bad=$(curl -s -o /dev/null -m 5 -w '%{http_code}' -X POST "$RUNNER/compile_and_run" \
        -H 'Content-Type: application/json' -H 'X-Judge-Token: wrong-token' -d "$body")
c_ok=$(curl -s -o /dev/null -m 10 -w '%{http_code}' -X POST "$RUNNER/compile_and_run" \
        -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" -d "$body")
c_hello=$(curl -s -o /dev/null -m 5 -w '%{http_code}' "$RUNNER/hello")
if [ -n "$TOKEN" ]; then
    [ "$c_no" = "401" ] && ok "不带 token 直接调用判题机被拒（401）" || bad "不带 token 也能判题（http=$c_no）"
    [ "$c_bad" = "401" ] && ok "token 不对被拒（401）" || bad "错误 token 也能判题（http=$c_bad）"
    [ "$c_ok" = "200" ] && ok "带正确 token 可以判题（200）" || bad "正确 token 反而被拒（http=$c_ok）"
    [ "$c_hello" = "200" ] && ok "健康检查 /hello 不要求 token（200）" || bad "/hello 需要 token（http=$c_hello）"
else
    ok "未配置 token（单机开发模式），跳过鉴权断言"
fi

# trace 头只用于日志：非法字符应被替换、不能伪造额外日志行；请求摘要不得包含代码正文。
if [ -n "${OJ_TEST_WORKDIR:-}" ] && [ -n "$TOKEN" ]; then
    c_trace=$(curl -s -m 10 -o /dev/null -w '%{http_code}' -X POST "$RUNNER/compile_and_run" \
            -H 'Content-Type: application/json' -H "X-Judge-Token: $TOKEN" \
            -H 'X-OJ-Trace-Id: trace test;1' -d "$body")
    sleep 0.2
    log_glob="$OJ_TEST_WORKDIR"/logs/compile_server_*.log
    [ "$c_trace" = "200" ] && ok "带 trace 头调用判题机成功（200）" || bad "带 trace 头调用判题机失败（http=$c_trace）"
    if grep -aF '[trace trace_test;1]' $log_glob >/dev/null 2>&1; then
        ok "trace 非法字符被清洗（空格→下划线）"
    else
        bad "trace 头未按预期清洗"
    fi
    if grep -aE '判题请求开始 path=/compile_and_run language=cpp code_bytes=[0-9]+ batch=0' $log_glob >/dev/null 2>&1; then
        ok "compile_server 请求摘要（入口）"
    else
        bad "compile_server 缺少入口请求摘要"
    fi
    if grep -aE '判题请求结束 path=/compile_and_run status=0 compile_time_ms=[0-9]+ wall_time_ms=[0-9]+ results=1' $log_glob >/dev/null 2>&1; then
        ok "compile_server 请求摘要（出口）"
    else
        bad "compile_server 缺少出口请求摘要"
    fi
else
    echo "  [SKIP] 未在 test_env 临时环境中，跳过 compile_server trace 日志断言"
fi

# ---------- 14. 运行沙箱（S10c） ----------
echo "== 14. 运行沙箱 =="
CS_DIR="$REPO_ABS/apps/compile_server"
TEMP_ABS="$CS_DIR/temp"
sandbox_post() {
    curl -s -m 20 -X POST "$RUNNER/compile_and_run" -H 'Content-Type: application/json' \
         -H "X-Judge-Token: $TOKEN" -d "$1"
}
# 用 python 生成请求体，免得手写 JSON 转义（代码里全是引号和换行）
mkjson() { python3 -c 'import json,sys; print(json.dumps({"code":sys.argv[1],"input":"","cpu_limit":1,"mem_limit":30000}))' "$1"; }

# 注意：temp/ 现在是 ojr run:ojrun 700，脚本自己（普通用户）读不了里面的文件。
# 所以这一节的断言全部靠"用户程序自己打印"，不再从外面 stat/读 temp。

# 1) 工作目录：必须被切到 temp，这样相对路径写出来的东西不会落在服务目录
CODE='#include <iostream>
#include <unistd.h>
int main(){char b[512];std::cout<<getcwd(b,sizeof(b))<<std::endl;return 0;}'
j=$(sandbox_post "$(mkjson "$CODE")")
case "$(printf '%s' "$j" | pick stdout | tr -d '\n')" in
    "$TEMP_ABS"|"$TEMP_ABS"/*|*/temp|*/temp/run_*) ok "用户程序的工作目录被切到 temp" ;;
    *) bad "工作目录不对：$(printf '%s' "$j" | pick stdout)" ;;
esac

# 2) 继承的 fd：3 以上必须全关（否则能拿到监听 fd 或别的请求的文件）
CODE='#include <iostream>
#include <fcntl.h>
int main(){for(int i=0;i<=6;i++){int r=fcntl(i,F_GETFD);std::cout<<i<<":"<<(r==-1?"closed":"OPEN")<<" ";}std::cout<<std::endl;return 0;}'
j=$(sandbox_post "$(mkjson "$CODE")")
case "$(printf '%s' "$j" | pick stdout)" in
    *"3:closed 4:closed 5:closed 6:closed"*) ok "3~6 号继承 fd 已全部关闭" ;;
    *) bad "继承 fd 没关干净：$(printf '%s' "$j" | pick stdout)" ;;
esac

# 3) 相对路径写文件：权限必须是 0600（umask 0077），且不能落到服务目录
MARK="sandbox_$$.txt"
CODE="#include <fstream>
#include <iostream>
#include <sys/stat.h>
int main(){std::ofstream f(\"$MARK\");f<<\"hi\";f.close();struct stat st;if(stat(\"$MARK\",&st)!=0){std::cout<<\"stat_failed\"<<std::endl;return 0;}std::cout<<\"mode=\"<<std::oct<<(st.st_mode&0777)<<std::endl;return 0;}"
j=$(sandbox_post "$(mkjson "$CODE")")
out=$(printf '%s' "$j" | pick stdout)
case "$out" in
    *"mode=600"*) ok "相对路径写出的文件落在 temp 里且权限 0600（umask 0077 生效）" ;;
    *) bad "文件权限断言失败：$out" ;;
esac
[ -e "$CS_DIR/$MARK" ] && bad "文件也落在了服务目录（chdir 没生效）" || ok "服务目录里没有落文件"

# 4) 身份：用户程序必须和服务进程同一个 uid，且不能是 root
#    以前这一项只在"服务以 root 启动"时才查 setuid；现在是靠 systemd 的 User= 从源头降权，
#    断言换成"用户程序 uid == compile_server 进程 uid"，单机直跑和 systemd 形态都成立。
RUNNER_PORT="${RUNNER##*:}"
SVC_UID=""
SVC_PID=$(ss -lntpH "sport = :$RUNNER_PORT" 2>/dev/null | grep -o 'pid=[0-9]*' | head -1 | cut -d= -f2)
# 临时实例（OJ_RUNNER 指向 8099 等）下，ss 可能因权限拿不到 pid；按端口匹配进程参数，
# 避免回退到生产 8081 的 compile_server（uid 不同会造成误报）。
[ -z "$SVC_PID" ] && SVC_PID=$(pgrep -af compile_server 2>/dev/null | awk -v p="$RUNNER_PORT" '$0 ~ ("compile_server " p "( |$)") {print $1; exit}')
[ -n "$SVC_PID" ] && SVC_UID=$(awk '/^Uid:/{print $2}' "/proc/$SVC_PID/status" 2>/dev/null)
[ -z "$SVC_UID" ] && SVC_UID=$(ps -o uid= -C compile_server 2>/dev/null | head -1 | tr -d ' ')
CODE='#include <iostream>
#include <unistd.h>
int main(){std::cout<<getuid()<<std::endl;return 0;}'
j=$(sandbox_post "$(mkjson "$CODE")")
PROG_UID=$(printf '%s' "$j" | pick stdout | tr -d ' \n')
if [ -n "$SVC_UID" ] && [ "$PROG_UID" = "$SVC_UID" ]; then
    ok "用户程序 uid=$PROG_UID 与 compile_server 进程一致（$(id -un "$PROG_UID" 2>/dev/null || echo "?"))"
else
    bad "用户程序 uid=$PROG_UID，compile_server 进程 uid=${SVC_UID:-?}，不一致"
fi
[ "$PROG_UID" != "0" ] && ok "用户程序不是 root（uid=$PROG_UID）" || bad "用户程序仍然是 root！"

# 5) 隔离：oj_server 目录已收紧到 750（不是判题用户），用户程序不该读得到
CODE='#include <cstdio>
#include <iostream>
int main(){FILE*f=fopen("'"$REPO_ABS"'/../apps/oj_server/app/main.cc","r");std::cout<<(f?"readable":"denied")<<std::endl;if(f)fclose(f);return 0;}'
j=$(sandbox_post "$(mkjson "$CODE")")
case "$(printf '%s' "$j" | pick stdout)" in
    *"denied"*) ok "判题用户读不到 oj_server 源码（目录 750 生效）" ;;
    *) bad "判题用户能读到 oj_server 源码：$(printf '%s' "$j" | pick stdout)" ;;
esac

# ---------- 15. 题库筛选与分页（N5） ----------
echo "== 15. 题库筛选与分页（N5） =="
# 标签筛选：期望条数直接从库里数，题库扩充后不用改脚本
TAG_EXPECT=$(sql "select count(*) from problem where status=0 and FIND_IN_SET('动态规划', REPLACE(tags, ' ', ''))")
t=$(curl -s -m 10 "$OJ/all_questions?tag=%E5%8A%A8%E6%80%81%E8%A7%84%E5%88%92")
case "$t" in *"共 $TAG_EXPECT 道"*) ok "按标签筛选：动态规划 $TAG_EXPECT 道";; *) bad "按标签筛选结果不对（期望 共 $TAG_EXPECT 道）";; esac
case "$t" in *"斐波那契数"*) ok "标签筛选结果包含第 5 题";; *) bad "标签筛选漏掉了第 5 题";; esac
case "$t" in *"A+B问题"*) bad "标签筛选把不相关的题也带出来了";; *) ok "标签筛选不会带出无关题目";; esac

# 题号搜索：纯数字时按整号匹配（同时题名里含这串数字的也会命中，所以期望值从库里数）
Q_EXPECT=$(sql "select count(*) from problem where status=0 and (title like '%13%' or number=13)")
n=$(curl -s -m 10 "$OJ/all_questions?q=13" | grep -o 'class="qlink"' | wc -l)
[ "$n" = "$Q_EXPECT" ] && ok "题号搜索命中 $n 道（与库一致）" || bad "题号搜索命中 $n 道（期望 $Q_EXPECT）"

# 关键词搜不到时给空态，而不是空白表格
e=$(curl -s -m 10 "$OJ/all_questions?q=zzz_not_exist_7c1")
case "$e" in *"没有找到匹配的题目"*) ok "搜不到时显示空态";; *) bad "搜不到时没有空态提示";; esac

# 难度筛选：期望条数同样从库里数
HARD_EXPECT=$(sql "select count(*) from problem where status=0 and star='困难'")
d=$(curl -s -m 10 "$OJ/all_questions?star=%E5%9B%B0%E9%9A%BE")
case "$d" in *"共 $HARD_EXPECT 道"*) ok "按难度筛选：困难 $HARD_EXPECT 道";; *) bad "按难度筛选结果不对（期望 共 $HARD_EXPECT 道）";; esac

# 题目页把标签渲染成可点的筛选链接
if curl -s -m 10 "$OJ/question/12" | grep -q 'href="/all_questions?tag='; then
    ok "题目页的标签可点回题库筛选"
else
    bad "题目页没有标签筛选链接"
fi
# 题库页的筛选表单是 GET，刷新/分享能复现同一屏
if curl -s -m 10 "$OJ/all_questions" | grep -q 'name="tag"'; then
    ok "题库页提供标签下拉（服务端筛选）"
else
    bad "题库页没有标签筛选控件"
fi

# ---------- 15. 汇总 ----------
echo "============================================================"
echo "  PASS=$PASS  FAIL=$FAIL"
[ "$FAIL" -eq 0 ] && echo "  结果：全部通过" || echo "  结果：有失败用例，请查看上面的 [FAIL] 行"
echo "============================================================"
exit "$([ "$FAIL" -eq 0 ] && echo 0 || echo 1)"
