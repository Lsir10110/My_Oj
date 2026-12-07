#!/usr/bin/env python3
"""端到端校验新题库：把每道新题的参考答案提交给真实判题链路，要求全部 AC。

前置：oj_server 在跑（默认异步），scripts/tools/gen_bank/manifest.json 已由 build_bank.py 生成。

用法：
  python3 scripts/tools/gen_bank/bank_verify.py                # 校验 manifest 里的全部题
  python3 scripts/tools/gen_bank/bank_verify.py 14 15 16      # 只校验指定题号
"""
import http.cookiejar
import json
import os
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

BASE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(BASE)))
OJ = os.environ.get("OJ_BASE", "http://127.0.0.1:8080")
USER = os.environ.get("OJ_USER", "regress01")
PASS = os.environ.get("OJ_PASS", "Test12345")
POLL_TIMEOUT = float(os.environ.get("OJ_POLL_TIMEOUT", "60"))


def opener_with_cookie():
    jar = http.cookiejar.CookieJar()
    return urllib.request.build_opener(urllib.request.HTTPCookieProcessor(jar)), jar


def post_json(opener, path, payload, timeout=30):
    req = urllib.request.Request(
        OJ + path, data=json.dumps(payload).encode(),
        headers={"Content-Type": "application/json"}, method="POST")
    try:
        with opener.open(req, timeout=timeout) as r:
            return r.status, r.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()


def get(opener, path, timeout=30):
    try:
        with opener.open(urllib.request.Request(OJ + path), timeout=timeout) as r:
            return r.status, r.read().decode()
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()


def login(opener):
    code, body = post_json(opener, "/login", {"username": USER, "password": PASS})
    if code != 200 or '"code":0' not in body:
        raise SystemExit("登录失败（%s）：%s\n提示：先用 /register 注册 %s" % (code, body[:200], USER))


def judge(opener, number, code_text):
    code, body = post_json(opener, "/judge/%d" % number, {"code": code_text})
    if code != 200:
        return None, "HTTP %d：%s" % (code, body[:200])
    try:
        data = json.loads(body)
    except json.JSONDecodeError:
        return None, "返回体不是 JSON：%s" % body[:200]
    if data.get("verdict") == "PENDING" or data.get("state") == "pending":
        sid = data.get("submission_id")
        if not sid:
            return None, "入队但没有 submission_id：%s" % body[:200]
        return wait_done(opener, sid), None
    return data, None


def wait_done(opener, sid):
    deadline = time.time() + POLL_TIMEOUT
    while time.time() < deadline:
        code, body = get(opener, "/submission/%d/status" % sid)
        if code == 200:
            try:
                st = json.loads(body)
            except json.JSONDecodeError:
                st = {}
            if st.get("state") == "done":
                st.setdefault("submission_id", sid)
                return st
        time.sleep(0.2)
    return {"verdict": "TIMEOUT", "submission_id": sid, "reason": "轮询超时"}


def main():
    manifest_path = os.path.join(BASE, "manifest.json")
    if not os.path.exists(manifest_path):
        raise SystemExit("缺少 scripts/tools/gen_bank/manifest.json，先跑 build_bank.py --write --sql --insert")
    with open(manifest_path, encoding="utf-8") as f:
        manifest = json.load(f)

    numbers = sorted(int(k) for k in manifest)
    if len(sys.argv) > 1:
        want = {int(x) for x in sys.argv[1:]}
        numbers = [n for n in numbers if n in want]

    opener, _ = opener_with_cookie()
    login(opener)

    bad = []
    t0 = time.time()
    for i, n in enumerate(numbers, 1):
        item = manifest[str(n)]
        res, err = judge(opener, n, item["ref"])
        if err:
            bad.append((n, item["title"], err))
            print("[ERR ] #%-3d %-24s %s" % (n, item["title"], err))
            continue
        verdict = res.get("verdict")
        if verdict == "AC":
            print("[ AC ] #%-3d %-24s %sms %sKB" % (n, item["title"],
                  res.get("time", 0), res.get("memory", 0)))
        else:
            reason = (res.get("reason") or "").replace("\n", " ")[:80]
            bad.append((n, item["title"], "%s %s" % (verdict, reason)))
            print("[FAIL] #%-3d %-24s %s %s" % (n, item["title"], verdict, reason))
        if i % 20 == 0:
            print("       ... 已跑 %d/%d，用时 %.1fs" % (i, len(numbers), time.time() - t0))

    print("\n合计 %d 题，AC %d 题，失败 %d 题，用时 %.1fs"
          % (len(numbers), len(numbers) - len(bad), len(bad), time.time() - t0))
    if bad:
        print("失败清单：")
        for n, title, why in bad:
            print("  #%d %s -> %s" % (n, title, why))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
