#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把旧版纯文本题面（desc.txt）迁移成 Markdown（K3）。

旧格式靠文本约定分区：
    输入格式:
    ...
    示例:
    输入:
    ...
    输出:
    ...
    提示:
    - ...
另有 9 道早期函数题用全角 "示例 1："/"输入：内容"（内容和标签同一行）。

新格式只做"加结构、不改文字"：
    ## 输入格式
    ...
    ## 示例 1
    ```input
    ...
    ```
    ```output
    ...
    ```
    ## 提示

用法：
    ./scripts/tools/gen_bank/desc_to_md.py                # 干跑：逐题转换并校验文本等价
    ./scripts/tools/gen_bank/desc_to_md.py --write        # 真正写回 desc.txt
    ./scripts/tools/gen_bank/desc_to_md.py --show 13      # 只看第 13 题的转换结果
"""
import argparse
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
QDIR = os.path.join(ROOT, "apps", "oj_server", "questions")

# 行首标签（可带编号），全角/半角冒号都认
LABEL_RE = re.compile(
    r"^(输入格式|输出格式|示例|样例|输入|输出|提示|进阶|说明|注意|数据范围|解释)"
    r"\s*(\d+)?\s*[:：]\s*(.*)$"
)
# Markdown 标题（只有示例/样例带编号）
HEAD_RE = re.compile(r"^(输入格式|输出格式|示例|样例|提示|进阶|说明|注意|数据范围)\s*(\d*)$")

SECTION_LABELS = {"输入格式", "输出格式", "提示", "进阶", "说明", "注意", "数据范围"}
SAMPLE_LABELS = {"示例", "样例"}


def label_of(line):
    """返回 (label, num, rest)；不是标签行返回 None。"""
    m = LABEL_RE.match(line)
    if not m:
        return None
    return m.group(1), m.group(2), m.group(3).strip()


def looks_migrated(text):
    """已经是 Markdown 题面就不再重复转换（否则会把 "## 输入格式" 当成正文再包一层）。"""
    return "```" in text or re.search(r"(?m)^## ", text) is not None


def norm_space(s):
    return re.sub(r"\s+", " ", s).strip()


def convert(text):
    """旧纯文本 -> Markdown；只插入标题与围栏，正文文字一律原样保留。"""
    lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    blocks = []          # 每个元素是一段已拼好的 Markdown
    para = []            # 正在收集的正文行
    fence = None         # None / "input" / "output"
    fence_lines = []
    sample_mode = False

    def flush_para():
        nonlocal para
        if para:
            blocks.append("\n".join(para))
            para = []

    def flush_fence():
        nonlocal fence, fence_lines
        if fence is not None:
            body = "\n".join(fence_lines).strip("\n")
            blocks.append("```%s\n%s\n```" % (fence, body))
            fence = None
            fence_lines = []

    def emit_heading(name, num):
        flush_fence()
        flush_para()
        blocks.append("## " + name + ((" " + num) if num else ""))

    for raw in lines:
        line = raw.rstrip()
        stripped = line.strip()

        if not stripped:
            if fence is not None:
                fence_lines.append("")
            elif para:
                # 空行结束当前段落（保留段落之间的分隔）
                flush_para()
            continue

        # 早期函数题有裸写的"输入"/"输出"（不带冒号）当样例标签
        if stripped in ("输入", "输出") and sample_mode:
            flush_fence()
            flush_para()
            fence = "input" if stripped == "输入" else "output"
            fence_lines = []
            continue

        info = label_of(stripped)

        if info is not None:
            label, num, rest = info
            if label in SAMPLE_LABELS:
                sample_mode = True
                emit_heading(label, num)
                continue
            if label in SECTION_LABELS:
                sample_mode = False
                flush_fence()
                emit_heading(label, "")
                # 标题行后面若有内联内容，当成正文
                if rest:
                    para.append(rest)
                continue
            if label in ("输入", "输出") and sample_mode:
                flush_fence()
                flush_para()
                fence = "input" if label == "输入" else "output"
                fence_lines = [rest] if rest else []
                continue
            if label == "解释":
                flush_fence()
                if rest:
                    para.append("解释：" + rest)
                else:
                    para.append("解释：")
                flush_para()
                continue
            # 其它位置的标签行（罕见）：按正文保留
            para.append(stripped)
            continue

        # 普通行
        if fence is not None:
            fence_lines.append(stripped)
        else:
            para.append(stripped)

    flush_fence()
    flush_para()
    return "\n\n".join(blocks) + "\n"


def tokens(text, is_md):
    """把正文压成可比较的词序列：去掉 Markdown 结构，标签与内容拆开。"""
    out = []
    for raw in text.replace("\r\n", "\n").split("\n"):
        t = raw.strip()
        if not t:
            continue
        if is_md:
            if t.startswith("```"):
                lang = t[3:].strip().lower()
                if lang == "input":
                    out.append("输入")
                elif lang == "output":
                    out.append("输出")
                continue
            if t.startswith("#"):
                t = t.lstrip("#").strip()
                m = HEAD_RE.match(t)
                if m:
                    name, num = m.group(1), m.group(2)
                    out.append(name + ((" " + num) if num else ""))
                    continue
        info = label_of(t)
        if info is not None:
            label, num, rest = info
            out.append(label + ((" " + num) if num else ""))
            if rest:
                out.append(norm_space(rest))
            continue
        out.append(norm_space(t))
    return out


DESC_BLOCK_RE = re.compile(r'desc=r"""(.*?)"""', re.S)


def migrate_batches(write):
    """把 batch_*.py 里的 desc 一并迁移，避免 build_bank.py 重新生成时倒退回旧格式。"""
    total = bad = skipped = 0
    for path in sorted(glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)), "batch_*.py"))):
        src = open(path, encoding="utf-8").read()
        pieces = []
        pos = 0
        for m in DESC_BLOCK_RE.finditer(src):
            old = m.group(1)
            if looks_migrated(old):
                skipped += 1
                continue
            new = convert(old)
            if tokens(old, False) != tokens(new, True):
                bad += 1
                print("[DIFF] %s 第 %d 个 desc 文本不等价" % (os.path.basename(path), total + 1))
                continue
            total += 1
            pieces.append(src[pos:m.start(1)])
            pieces.append(new.rstrip("\n"))
            pos = m.end(1)
        pieces.append(src[pos:])
        out = "".join(pieces)
        if write and out != src:
            with open(path, "w", encoding="utf-8") as f:
                f.write(out)
    print("== 批次文件：迁移 %d 个 desc，已迁移跳过 %d，文本不等价 %d，%s ==" %
          (total, skipped, bad, "已写回" if write else "干跑"))
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true", help="写回 desc.txt（默认只干跑）")
    ap.add_argument("--show", type=int, default=0, help="打印指定题号的转换结果")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--batches", action="store_true", help="只迁移 batch_*.py 里的 desc")
    args = ap.parse_args()

    if args.batches:
        return migrate_batches(args.write)

    if args.show:
        p = os.path.join(QDIR, str(args.show), "desc.txt")
        sys.stdout.write(convert(open(p, encoding="utf-8").read()))
        return 0

    files = sorted(glob.glob(os.path.join(QDIR, "*", "desc.txt")),
                   key=lambda p: int(os.path.basename(os.path.dirname(p))))
    bad = 0
    changed = 0
    skipped = 0
    for p in files:
        num = os.path.basename(os.path.dirname(p))
        old = open(p, encoding="utf-8").read()
        if looks_migrated(old):
            skipped += 1
            continue
        new = convert(old)
        if tokens(old, False) != tokens(new, True):
            bad += 1
            print("[DIFF] #%s 文本不等价" % num)
            a, b = tokens(old, False), tokens(new, True)
            for i, (x, y) in enumerate(zip(a, b)):
                if x != y:
                    print("        首个差异 @%d: 旧=%r 新=%r" % (i, x, y))
                    break
            if len(a) != len(b):
                print("        词数 旧=%d 新=%d" % (len(a), len(b)))
            continue
        if new != old:
            changed += 1
            if args.write:
                with open(p, "w", encoding="utf-8") as f:
                    f.write(new)
            elif not args.quiet:
                print("[ OK ] #%s 可转换（%d 字节 -> %d 字节）" % (num, len(old), len(new)))
    print("== 小结：共 %d 题，可转换 %d，已迁移跳过 %d，文本不等价 %d，%s ==" %
          (len(files), changed, skipped, bad, "已写回" if args.write else "干跑"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
