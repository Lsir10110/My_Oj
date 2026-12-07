#!/usr/bin/env python3
"""把 scripts/tools/gen_bank/batch_*.py 里的题目落成题库文件与 problem 表记录。

用法：
  python3 scripts/tools/gen_bank/build_bank.py                 # 只校验与预览，不写文件
  python3 scripts/tools/gen_bank/build_bank.py --write         # 写 questions/N/ 下的 desc.txt 与 cases/
  python3 scripts/tools/gen_bank/build_bank.py --write --sql   # 另外生成 scripts/tools/gen_bank/problems.sql
  python3 scripts/tools/gen_bank/build_bank.py --write --sql --insert   # 直接灌库

编号从题库现有最大值 +1 开始，按批次文件、文件内顺序依次分配。
"""
import glob
import os
import subprocess
import sys
import tempfile

BASE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(BASE)))
QUESTIONS = os.path.join(ROOT, "apps", "oj_server", "questions")
# 数据库连接参数：优先读 OJ_DB_* 环境变量（生产见 /etc/my-oj/db.env），
# 未设置时回退本机开发默认值。
DB_ARGS = [
    "mysql",
    "-h", os.environ.get("OJ_DB_HOST", "127.0.0.1"),
    "-P", os.environ.get("OJ_DB_PORT", "3306"),
    "-u", os.environ.get("OJ_DB_USER", "oj"),
    "-p" + os.environ.get("OJ_DB_PASS", "oj123456"),
    os.environ.get("OJ_DB_NAME", "l_oj"),
    "-N", "-B",
]


def norm(text):
    lines = [ln.rstrip(" \t\r") for ln in text.replace("\r\n", "\n").split("\n")]
    while lines and lines[-1] == "":
        lines.pop()
    return "\n".join(lines)


def load_batches():
    problems = []
    srcs = []
    for path in sorted(glob.glob(os.path.join(BASE, "batch_*.py"))):
        ns = {}
        with open(path, encoding="utf-8") as f:
            exec(compile(f.read(), path, "exec"), ns)
        batch = ns.get("PROBLEMS")
        if not isinstance(batch, list):
            raise SystemExit("%s 里没有 PROBLEMS 列表" % path)
        for p in batch:
            p["_src"] = os.path.basename(path)
        problems.extend(batch)
        srcs.append((os.path.basename(path), len(batch)))
    return problems, srcs


def max_number():
    out = subprocess.run(DB_ARGS + ["-e", "SELECT IFNULL(MAX(number),0) FROM problem;"],
                         capture_output=True, text=True)
    if out.returncode != 0:
        raise SystemExit("查询现有题号失败：" + out.stderr)
    return int(out.stdout.strip() or 0)


def build_refs(problem, workdir):
    cpp = os.path.join(workdir, "ref.cpp")
    exe = os.path.join(workdir, "ref")
    with open(cpp, "w", encoding="utf-8") as f:
        f.write(problem["ref"])
    p = subprocess.run(["g++", "-std=c++11", "-O2", "-o", exe, cpp], capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit("题目「%s」参考答案编译失败：\n%s" % (problem["title"], p.stderr[:1200]))
    outs = []
    for i, data in enumerate(problem["cases"]):
        r = subprocess.run([exe], input=data, capture_output=True, text=True, timeout=10)
        if r.returncode != 0:
            raise SystemExit("题目「%s」第 %d 组用例运行失败" % (problem["title"], i + 1))
        outs.append(r.stdout)
    if norm(outs[0]) != norm(problem["sample_out"]):
        raise SystemExit("题目「%s」样例输出与参考答案不一致" % problem["title"])
    return outs


def sql_escape(s):
    return s.replace("\\", "\\\\").replace("'", "\\'")


def main():
    do_write = "--write" in sys.argv
    do_sql = "--sql" in sys.argv
    do_insert = "--insert" in sys.argv

    problems, srcs = load_batches()
    print("批次文件：")
    for name, n in srcs:
        print("  %-14s %d 题" % (name, n))

    titles = [p["title"] for p in problems]
    dupes = sorted({t for t in titles if titles.count(t) > 1})
    if dupes:
        raise SystemExit("有重名题目，先改掉：" + "、".join(dupes))

    start = max_number() + 1
    print("\n题库现有最大题号 %d，本批从 %d 开始，共 %d 题" % (start - 1, start, len(problems)))

    dist = {}
    for p in problems:
        dist[p["star"]] = dist.get(p["star"], 0) + 1
    print("难度分布：" + "  ".join("%s %d" % (k, dist.get(k, 0)) for k in ("简单", "中等", "困难")))

    rows = []
    for idx, p in enumerate(problems):
        number = start + idx
        with tempfile.TemporaryDirectory() as tmp:
            outs = build_refs(p, tmp)
        rows.append((number, p, outs))
        if not do_write:
            print("  #%-3d %-22s %-4s %s" % (number, p["title"], p["star"], ",".join(p["tags"])))

    if not do_write:
        print("\n未写文件（加 --write 才会落盘）")
        return 0

    for number, p, outs in rows:
        d = os.path.join(QUESTIONS, str(number))
        os.makedirs(os.path.join(d, "cases"), exist_ok=True)
        with open(os.path.join(d, "desc.txt"), "w", encoding="utf-8") as f:
            f.write(p["desc"].rstrip("\n") + "\n")
        for i, (data, out) in enumerate(zip(p["cases"], outs), start=1):
            with open(os.path.join(d, "cases", "%d.in" % i), "w", encoding="utf-8") as f:
                f.write(data if data.endswith("\n") else data + "\n")
            with open(os.path.join(d, "cases", "%d.out" % i), "w", encoding="utf-8") as f:
                f.write(out if out.endswith("\n") else out + "\n")
        # ACM 题不拼 tail；header 只是编辑器里的初始模板，给个最简单的读入框架
        header = ('#include <bits/stdc++.h>\nusing namespace std;\n\n'
                  'int main()\n{\n    // ACM 模式：从标准输入读、向标准输出写，直接在这里写完整程序\n'
                  '    return 0;\n}\n')
        with open(os.path.join(d, "header.cpp"), "w", encoding="utf-8") as f:
            f.write(header)
        print("  写出 #%d %s（%d 组用例）" % (number, p["title"], len(p["cases"])))

    import json
    manifest = {str(number): {"title": p["title"], "ref": p["ref"]} for number, p, _ in rows}
    with open(os.path.join(BASE, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=1)
    print("\n清单已写到 scripts/tools/gen_bank/manifest.json（供端到端判题校验用）")

    if not do_sql:
        print("已写题库文件（加 --sql 生成 SQL）")
        return 0

    lines = ["-- 由 scripts/tools/gen_bank/build_bank.py 生成，可重复执行",
             "INSERT INTO problem(number,title,star,cpu_limit,mem_limit,mode,status,tags) VALUES"]
    values = []
    for number, p, _ in rows:
        values.append("(%d,'%s','%s',%d,%d,'acm',0,'%s')" % (
            number, sql_escape(p["title"]), sql_escape(p["star"]),
            p["time_limit"], p["mem_limit"], sql_escape(",".join(p["tags"]))))
    lines.append(",\n".join(values))
    lines.append("ON DUPLICATE KEY UPDATE title=VALUES(title), star=VALUES(star), "
                 "cpu_limit=VALUES(cpu_limit), mem_limit=VALUES(mem_limit), mode=VALUES(mode), "
                 "tags=VALUES(tags), status=0;")
    sql_path = os.path.join(BASE, "problems.sql")
    with open(sql_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print("\nSQL 已写到 %s" % os.path.relpath(sql_path, ROOT))

    if not do_insert:
        print("未灌库（加 --insert 才会执行）")
        return 0
    r = subprocess.run(DB_ARGS, stdin=open(sql_path, encoding="utf-8"), capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit("灌库失败：" + r.stderr[:1200])
    cnt = subprocess.run(DB_ARGS + ["-e", "SELECT COUNT(*) FROM problem WHERE status=0;"],
                         capture_output=True, text=True)
    print("灌库完成，当前在线题目数：%s" % cnt.stdout.strip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
