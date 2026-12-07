#!/usr/bin/env python3
"""校验一个题库批次文件：字段完整性、参考答案可编译、样例与用例都能跑通。

用法：python3 scripts/tools/gen_bank/check_batch.py scripts/tools/gen_bank/batch_01.py
"""
import os
import re
import subprocess
import sys
import tempfile
import time

EXISTING_TITLES = {
    "判断回文数", "求最大值", "数组求和", "两数之和", "斐波那契数", "反转字符串",
    "合并两个有序链表", "搜索旋转排序数组", "二叉树的最大深度", "最长递增子序列",
    "全排列", "LRU缓存", "A+B问题",
}
ALLOWED_TAGS = {
    "数组", "字符串", "链表", "栈", "队列", "哈希表", "二叉树", "堆", "图", "并查集",
    "前缀和", "差分", "双指针", "滑动窗口", "二分查找", "排序", "贪心", "动态规划",
    "背包", "区间问题", "位运算", "数学", "数论", "模拟", "递归", "回溯", "分治",
    "单调栈", "拓扑排序", "最短路", "最小生成树", "线段树", "树状数组", "设计", "矩阵", "博弈",
}


def norm(text):
    """和判题机一致：去掉每行行尾空白，丢掉末尾空行。"""
    lines = [ln.rstrip(" \t\r") for ln in text.replace("\r\n", "\n").split("\n")]
    while lines and lines[-1] == "":
        lines.pop()
    return "\n".join(lines)


def compile_ref(src, workdir):
    exe = os.path.join(workdir, "ref")
    cpp = os.path.join(workdir, "ref.cpp")
    with open(cpp, "w", encoding="utf-8") as f:
        f.write(src)
    p = subprocess.run(["g++", "-std=c++11", "-O2", "-o", exe, cpp],
                       capture_output=True, text=True)
    if p.returncode != 0:
        return None, "编译失败:\n" + (p.stderr or "")[:1500]
    return exe, None


def run_case(exe, data, timeout):
    start = time.time()
    try:
        p = subprocess.run([exe], input=data, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return None, time.time() - start, "运行超时（> %.1fs）" % timeout
    cost = time.time() - start
    if p.returncode != 0:
        return None, cost, "运行异常退出，退出码 %d" % p.returncode
    if len(p.stdout) > 1024 * 1024:
        return None, cost, "输出超过 1MB"
    return p.stdout, cost, None


def check_one(i, prob):
    errs = []
    for key in ("title", "star", "tags", "time_limit", "mem_limit", "desc",
                "sample_in", "sample_out", "ref", "cases"):
        if key not in prob:
            errs.append("缺少字段 %s" % key)
    if errs:
        return errs
    title = prob["title"]
    if not isinstance(title, str) or not title.strip() or len(title) > 20:
        errs.append("title 必须是 1~20 字的字符串")
    if title in EXISTING_TITLES:
        errs.append("与已有题目重名：%s" % title)
    if prob["star"] not in ("简单", "中等", "困难"):
        errs.append("star 只能是 简单/中等/困难")
    if not isinstance(prob["tags"], list) or not (1 <= len(prob["tags"]) <= 3):
        errs.append("tags 需要 1~3 个")
    else:
        for t in prob["tags"]:
            if t not in ALLOWED_TAGS:
                errs.append("未知标签：%s" % t)
    if prob["time_limit"] not in (1, 2):
        errs.append("time_limit 只能是 1 或 2")
    if prob["mem_limit"] != 30000:
        errs.append("mem_limit 固定 30000")
    desc = prob["desc"]
    for section in ("## 输入格式", "## 输出格式"):
        if section not in desc:
            errs.append("desc 缺少「%s」段" % section)
    if not re.search(r"^## (示例|样例)", desc, re.M):
        errs.append("desc 缺少「## 示例」段")
    if "```input" not in desc or "```output" not in desc:
        errs.append("示例要用 ```input / ```output 围栏")
    for bad in ("<div", "<p>", "<script", "**"):
        if bad in desc:
            errs.append("desc 里不要出现 HTML/加粗标记：%s" % bad)
    # 围栏里的第一组样例必须与 sample_in / sample_out 一致，防止两处各写一份后漂移
    if not errs:
        m_in = re.search(r"^```input[ \t]*\n(.*?)^```", desc, re.S | re.M)
        m_out = re.search(r"^```output[ \t]*\n(.*?)^```", desc, re.S | re.M)
        if not m_in or not m_out:
            errs.append("找不到完整的 ```input / ```output 围栏")
        else:
            if norm(m_in.group(1)) != norm(prob["sample_in"]):
                errs.append("```input 的内容与 sample_in 不一致")
            if norm(m_out.group(1)) != norm(prob["sample_out"]):
                errs.append("```output 的内容与 sample_out 不一致")
    cases = prob["cases"]
    if not isinstance(cases, list) or not (3 <= len(cases) <= 6):
        errs.append("cases 需要 3~6 组")
        return errs
    if cases[0] != prob["sample_in"]:
        errs.append("cases 的第一组必须等于 sample_in")
    for j, c in enumerate(cases):
        if len(c.encode()) > 32 * 1024:
            errs.append("第 %d 组输入超过 32KB" % (j + 1))
    if errs:
        return errs

    with tempfile.TemporaryDirectory() as tmp:
        exe, err = compile_ref(prob["ref"], tmp)
        if err:
            return [err]
        out, cost, err = run_case(exe, prob["sample_in"], prob["time_limit"] * 3)
        if err:
            return ["样例运行失败：" + err]
        if norm(out) != norm(prob["sample_out"]):
            return ["样例输出与参考答案不一致（题面示例写错了或 ref 不对）\n"
                    "  期望: %r\n  实际: %r" % (norm(prob["sample_out"])[:200], norm(out)[:200])]
        slowest = 0.0
        for j, c in enumerate(cases):
            out, cost, err = run_case(exe, c, prob["time_limit"] * 3)
            if err:
                return ["第 %d 组用例失败：%s" % (j + 1, err)]
            slowest = max(slowest, cost)
        if slowest > prob["time_limit"] * 0.6:
            errs.append("最慢用例 %.2fs，接近时间限制 %.1fs，请缩小数据量或优化 ref"
                        % (slowest, prob["time_limit"]))
    return errs


def main():
    if len(sys.argv) != 2:
        print("用法: python3 scripts/tools/gen_bank/check_batch.py <batch_xx.py>")
        return 2
    path = sys.argv[1]
    ns = {}
    with open(path, encoding="utf-8") as f:
        exec(compile(f.read(), path, "exec"), ns)
    problems = ns.get("PROBLEMS")
    if not isinstance(problems, list) or not problems:
        print("[FAIL] 文件里没有 PROBLEMS 列表")
        return 1

    bad = 0
    seen = set()
    for i, prob in enumerate(problems):
        label = "第 %d 题（%s）" % (i + 1, prob.get("title", "?"))
        if prob.get("title") in seen:
            print("[FAIL] %s：标题在本批次内重复" % label)
            bad += 1
            continue
        seen.add(prob.get("title"))
        errs = check_one(i, prob)
        if errs:
            bad += 1
            print("[FAIL] %s" % label)
            for e in errs:
                print("       - " + e)
        else:
            print("[OK] %s" % label)

    print()
    print("共 %d 题，失败 %d 题" % (len(problems), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
