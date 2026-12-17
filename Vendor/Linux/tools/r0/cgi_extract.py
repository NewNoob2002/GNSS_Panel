#!/usr/bin/env python3
"""从跟踪 lighttpd 的 strace 日志中提取每次 CGI 调用的请求与应答（P5 R0 逆向采集）。

采集时用 `strace -f -p $(pidof lighttpd)` 跟随 lighttpd 派生的 CGI 进程。每个 CGI 进程由
execve 确定程序名，从标准输入（fd 0）读取请求体，向标准输出（fd 1）写应答（含 HTTP 头）。
本脚本按进程号归并，输出 JSON Lines：程序名、开始时间、请求体、应答、访问的文件、
信号量操作次数。应答可能包含明文密码，输出文件应留在 out/r0-capture/。

用法：
    cgi_extract.py LOG [--jsonl OUT] [--summary]
"""
import argparse
import json
import re
import sys
from collections import defaultdict

from nm_extract import iter_calls

PID_RE = re.compile(r"^\[pid\s+(\d+)\]\s+(\d\d:\d\d:\d\d\.\d+)\s+(.*)$")
EXECVE_RE = re.compile(r'execve\("[^"]*/(?P<name>[^/"]+\.cgi)"')
OPEN_RE = re.compile(r'open(?:at)?\((?:AT_FDCWD, )?"(?P<path>[^"]+)", (?P<flags>[A-Z_|]+)')
SEMOP_RE = re.compile(r"semop\(")


def main(argv=None):
    parser = argparse.ArgumentParser(description="提取 CGI 请求与应答")
    parser.add_argument("log")
    parser.add_argument("--jsonl", help="逐次调用写出 JSON Lines")
    parser.add_argument("--summary", action="store_true", help="打印每个 CGI 的调用次数与示例")
    args = parser.parse_args(argv)

    calls = {}
    request = defaultdict(bytearray)
    response = defaultdict(bytearray)
    with open(args.log, encoding="utf-8", errors="replace") as log:
        lines = log.readlines()

    # 第一遍：execve、open、semop 只出现在单行或 unfinished 行，直接按进程号归并。
    for line in lines:
        match = PID_RE.match(line)
        if not match:
            continue
        pid, ts, rest = match.groups()
        execve = EXECVE_RE.search(rest)
        if execve:
            calls[pid] = {"cgi": execve["name"], "ts": ts, "files": [], "semop": 0}
            continue
        if pid not in calls:
            continue
        opened = OPEN_RE.search(rest)
        if opened and "= -1" not in rest:
            calls[pid]["files"].append(f'{opened["path"]} {opened["flags"]}')
        if SEMOP_RE.search(rest):
            calls[pid]["semop"] += 1

    # 第二遍：数据经 iter_calls 处理 unfinished/resumed 拆行。
    for _ts, tid, op, path, data, _trunc in iter_calls(lines):
        if tid not in calls:
            continue
        if op == "read" and path.startswith("pipe:") and path:
            request[tid] += data
        elif op == "write" and path.startswith("pipe:"):
            response[tid] += data

    records = []
    for pid, info in calls.items():
        records.append(dict(info, pid=pid,
                            request=request[pid].decode(errors="replace"),
                            response=response[pid].decode(errors="replace"),
                            files=sorted(set(info["files"]))))
    records.sort(key=lambda r: r["ts"])

    if args.jsonl:
        with open(args.jsonl, "w", encoding="utf-8") as out:
            for record in records:
                out.write(json.dumps(record, ensure_ascii=False) + "\n")

    if args.summary or not args.jsonl:
        by_cgi = defaultdict(list)
        for record in records:
            by_cgi[record["cgi"]].append(record)
        for name, items in sorted(by_cgi.items()):
            with_body = sum(bool(r["request"]) for r in items)
            print(f"{name:<22} 调用 {len(items):>3}  带请求体 {with_body:>3}  semop {sum(r['semop'] for r in items):>4}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
