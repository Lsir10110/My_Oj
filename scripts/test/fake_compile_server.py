#!/usr/bin/env python3
"""假判题机：不需要 g++、不需要 root，按提交代码里的指令返回预设结果。

用途：让 oj_server 的判题链路（结论映射、落库、异步队列、分页）可以在没有真实
判题机的机器上做回归。指令写在提交代码的注释里：

    // @status: 0            编译/运行状态码（单次接口用）
    // @statuses: 0,1,152     批量接口每组的状态码（可省略，缺省全 0）
    // @reason: 自定义原因
    // @stdout: 你想看到的标准输出
    // @stderr: 你想看到的错误输出
    // @delay: 300             每次运行额外睡眠毫秒数（模拟慢题）
    // @http: 503              直接返回这个 HTTP 状态码（测调度器摘除）

启动：python3 test/fake_compile_server.py [port]（默认 8099）
"""
import json
import os
import re
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

TOKEN_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..",
                          "apps", "compile_server", "conf", "judge_token")


def read_token():
    try:
        with open(TOKEN_FILE, encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return ""


TOKEN = os.environ.get("OJ_JUDGE_TOKEN", "").strip() or read_token()


def directive(code, name, default=None):
    m = re.search(r"//\s*@%s:\s*(.*)" % name, code)
    return m.group(1).strip() if m else default


def make_result(status, reason, stdout="", stderr="", delay=0):
    if delay:
        time.sleep(delay / 1000.0)
    return {
        "status": int(status),
        "reason": reason,
        "stdout": stdout.replace("\\n", "\n"),
        "stderr": stderr.replace("\\n", "\n"),
        "time": 7,
        "memory": 2048,
    }


def status_reason(code):
    st = int(directive(code, "status", "0"))
    reason = directive(code, "reason")
    if reason is None:
        table = {0: "编译运行成功", -1: "代码为空", -2: "文件操作失败", -3: "编译错误",
                 -4: "提交的代码过长", 1: "答案错误", 152: "超出时间限制",
                 134: "超出内存限制", 136: "浮点数溢出", 139: "段错误"}
        reason = table.get(st, "程序异常退出（退出码 %d）" % st)
    return st, reason


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        sys.stderr.write("[fake] " + fmt % args + "\n")

    def _json(self, obj, code=200):
        body = json.dumps(obj, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json;charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/hello":
            return self._json({"status": 0, "reason": "fake compile_server"})
        if self.path == "/ping":
            # 和真判题机一样：/ping 受 token 保护，/hello 不校验
            if TOKEN and self.headers.get("X-Judge-Token") != TOKEN:
                return self._json({"status": -2, "reason": "判题机鉴权失败"}, 401)
            return self._json({"status": 0, "reason": "pong"})
        return self._json({"status": -2, "reason": "not found"}, 404)

    def do_POST(self):
        if TOKEN and self.headers.get("X-Judge-Token") != TOKEN:
            return self._json({"status": -2, "reason": "判题机鉴权失败"}, 401)

        length = int(self.headers.get("Content-Length") or 0)
        try:
            payload = json.loads(self.rfile.read(length) or b"{}")
        except json.JSONDecodeError:
            return self._json({"status": -1, "reason": "请求体不是合法 JSON"}, 400)

        code = payload.get("code", "")
        http_code = int(directive(code, "http", "200"))
        if http_code != 200:
            return self._json({"status": -2, "reason": "假判题机按指令返回 %d" % http_code}, http_code)

        delay = int(directive(code, "delay", "0"))
        stdout = directive(code, "stdout", "")
        stderr = directive(code, "stderr", "")
        st, reason = status_reason(code)
        reason = directive(code, "reason", reason)

        if self.path == "/compile_and_run":
            return self._json(make_result(st, reason, stdout, stderr, delay))

        if self.path == "/compile_and_run_batch":
            inputs = payload.get("inputs") or []
            statuses = directive(code, "statuses")
            if statuses:
                per = [int(x) for x in statuses.split(",")]
            else:
                per = [st] * len(inputs)
            while len(per) < len(inputs):
                per.append(per[-1] if per else 0)
            results = [make_result(per[i], reason if per[i] != 0 else "编译运行成功",
                                   stdout if per[i] == 0 else "", stderr, delay)
                       for i in range(len(inputs))]
            return self._json({"status": 0 if all(s >= 0 for s in per) else -3,
                               "reason": "编译运行成功" if all(s >= 0 for s in per) else reason,
                               "results": results})

        return self._json({"status": -2, "reason": "unknown path"}, 404)


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8099
    bind = os.environ.get("OJ_FAKE_BIND", "").strip() or "0.0.0.0"
    srv = ThreadingHTTPServer((bind, port), Handler)
    print("[fake] 假判题机监听 %s:%d（token %s）" % (bind, port, "已启用" if TOKEN else "未配置"))
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
