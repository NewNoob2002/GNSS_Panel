#!/usr/bin/env python3
"""从 strace 日志中提取 NM 帧（P5 R0 逆向采集）。

strace 需以 `-f -tt -y -x -s <足够大>` 记录 read/write。本脚本按“fd 路径 + 方向”把各次
read/write 的数据拼成连续字节流，再按 NM 帧格式切分：

    AA 44 18 | headerLength(=20) | messageId u16 LE | RES1 u16 | time u32 | messageLength u16 LE |
    RES2 u16 | sender u8 | messageType u8 | Protocol u8 | MsgInterval i8 | payload | CRC32 u32 LE

CRC32 为标准反射 CRC（zlib.crc32），覆盖帧头与载荷。流中夹杂的 NMEA/Unicore/AT 文本被跳过。
strace 截断的数据（以 `...` 结尾）会使该段之后的帧不完整，相应帧标为 CRC 失败而不是静默丢弃。

用法：
    nm_extract.py LOG [--path ttyHS0] [--path i2c-2] [--jsonl OUT] [--summary]
"""
import argparse
import json
import re
import sys
import zlib
from collections import Counter, defaultdict

SYNC = b"\xaa\x44\x18"
HEADER_LEN = 20
CRC_LEN = 4
MAX_PAYLOAD = 4096

# 例：[pid  1383] 01:23:01.172887 read(7</dev/ttyHS0>, "\xaa...", 1024) = 26
LINE_RE = re.compile(
    r'^(?:\[pid\s+(?P<tid>\d+)\]\s+)?(?P<ts>\d\d:\d\d:\d\d\.\d+)\s+'
    r'(?P<op>read|write)\((?P<fd>\d+)<(?P<path>[^>]*)>,\s+"(?P<data>(?:[^"\\]|\\.)*)"(?P<trunc>\.\.\.)?'
)
# strace -f 在多线程阻塞调用时拆成两行，数据在 resumed 行，fd 路径只在 unfinished 行：
#   [pid  1383] 01:31:37.643991 read(7</dev/ttyHS0> <unfinished ...>
#   [pid  1383] 01:31:37.644804 <... read resumed>, "+BTSPPDISCONN:0,...", 1024) = 37
UNFINISHED_RE = re.compile(
    r'^(?:\[pid\s+(?P<tid>\d+)\]\s+)?(?P<ts>\d\d:\d\d:\d\d\.\d+)\s+'
    r'(?P<op>read|write)\((?P<fd>\d+)<(?P<path>[^>]*)>(?:,\s+"(?P<data>(?:[^"\\]|\\.)*)"(?P<trunc>\.\.\.)?.*)?'
    r'\s+<unfinished \.\.\.>'
)
RESUMED_RE = re.compile(
    r'^(?:\[pid\s+(?P<tid>\d+)\]\s+)?(?P<ts>\d\d:\d\d:\d\d\.\d+)\s+<\.\.\. (?P<op>read|write) resumed>'
    r'(?:,\s+"(?P<data>(?:[^"\\]|\\.)*)"(?P<trunc>\.\.\.)?)?'
)
ESCAPES = {"n": 0x0A, "r": 0x0D, "t": 0x09, "v": 0x0B, "f": 0x0C, "\\": 0x5C, '"': 0x22}

TYPE_NAMES = {0: "query", 1: "query_resp", 2: "set", 3: "set_resp", 5: "error"}


def unescape(text):
    """还原 strace 的 C 风格转义（-x 模式下非打印字节为 \\xHH）。"""
    out = bytearray()
    i = 0
    while i < len(text):
        ch = text[i]
        if ch != "\\":
            out.append(ord(ch))
            i += 1
            continue
        nxt = text[i + 1]
        if nxt == "x":
            out.append(int(text[i + 2:i + 4], 16))
            i += 4
        elif nxt in ESCAPES:
            out.append(ESCAPES[nxt])
            i += 2
        elif nxt.isdigit():  # 八进制，-x 模式下少见
            j = i + 1
            while j < len(text) and j < i + 4 and text[j].isdigit():
                j += 1
            out.append(int(text[i + 1:j], 8) & 0xFF)
            i = j
        else:
            out.append(ord(nxt))
            i += 2
    return bytes(out)


def iter_calls(lines):
    """逐个产出带数据的 read/write：(时间, 线程, 'read'|'write', 路径, 字节, 是否截断)。

    write 的数据在调用入口就已打印，unfinished 行即可产出；read 的数据在 resumed 行，
    需按线程配对回 unfinished 行上的 fd 路径。
    """
    pending = {}
    for line in lines:
        unfinished = UNFINISHED_RE.match(line)
        if unfinished:
            if unfinished["data"] is not None:
                yield (unfinished["ts"], unfinished["tid"], unfinished["op"], unfinished["path"],
                       unescape(unfinished["data"]), bool(unfinished["trunc"]))
            else:
                pending[unfinished["tid"]] = (unfinished["op"], unfinished["path"])
            continue
        resumed = RESUMED_RE.match(line)
        if resumed:
            started = pending.pop(resumed["tid"], None)
            if started and started[0] == resumed["op"] and resumed["data"] is not None:
                yield (resumed["ts"], resumed["tid"], resumed["op"], started[1], unescape(resumed["data"]),
                       bool(resumed["trunc"]))
            continue
        match = LINE_RE.match(line)
        if match:
            yield (match["ts"], match["tid"], match["op"], match["path"], unescape(match["data"]),
                   bool(match["trunc"]))


def parse_frames(stream):
    """从字节流中切出 NM 帧；返回 (偏移, 帧字节, CRC 是否正确) 列表。"""
    frames = []
    pos = 0
    while True:
        start = stream.find(SYNC, pos)
        if start < 0 or start + HEADER_LEN > len(stream):
            break
        header = stream[start:start + HEADER_LEN]
        length = header[12] | header[13] << 8
        if header[3] != HEADER_LEN or length > MAX_PAYLOAD:
            pos = start + 1
            continue
        end = start + HEADER_LEN + length + CRC_LEN
        if end > len(stream):
            break
        frame = stream[start:end]
        crc = int.from_bytes(frame[-CRC_LEN:], "little")
        ok = zlib.crc32(frame[:-CRC_LEN]) == crc
        frames.append((start, frame, ok))
        pos = end if ok else start + 1
    return frames


def describe(frame):
    h = frame
    return {
        "id": h[4] | h[5] << 8,
        "length": h[12] | h[13] << 8,
        "sender": h[16],
        "type": h[17],
        "protocol": h[18],
        "interval": h[19] - 256 if h[19] > 127 else h[19],
        "payload": frame[HEADER_LEN:-CRC_LEN].hex(),
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description="从 strace 日志中提取 NM 帧")
    parser.add_argument("log")
    parser.add_argument("--path", action="append", default=[], help="只处理路径包含该子串的 fd（可重复）")
    parser.add_argument("--jsonl", help="逐帧写出 JSON Lines")
    parser.add_argument("--summary", action="store_true", help="打印按方向/ID/类型的统计")
    args = parser.parse_args(argv)

    streams = defaultdict(bytearray)
    # 每段数据在流中的起始偏移与时间戳，用于给帧标注首字节所在的系统调用时间。
    marks = defaultdict(list)
    truncated = Counter()
    with open(args.log, encoding="utf-8", errors="replace") as log:
        for ts, tid, op, path, data, trunc in iter_calls(log):
            if args.path and not any(p in path for p in args.path):
                continue
            key = (path, "rx" if op == "read" else "tx")
            marks[key].append((len(streams[key]), ts, tid))
            streams[key] += data
            if trunc:
                truncated[key] += 1

    records = []
    for key, stream in streams.items():
        offsets = marks[key]
        index = 0
        for start, frame, ok in parse_frames(bytes(stream)):
            while index + 1 < len(offsets) and offsets[index + 1][0] <= start:
                index += 1
            info = describe(frame)
            info.update(path=key[0], dir=key[1], ts=offsets[index][1], tid=offsets[index][2], crc_ok=ok)
            records.append(info)
    records.sort(key=lambda r: r["ts"])

    if args.jsonl:
        with open(args.jsonl, "w", encoding="utf-8") as out:
            for record in records:
                out.write(json.dumps(record, ensure_ascii=False) + "\n")

    if args.summary or not args.jsonl:
        bad = sum(not r["crc_ok"] for r in records)
        print(f"帧 {len(records)}，CRC 失败 {bad}；截断的系统调用：{dict(truncated) or 0}")
        counts = Counter((r["path"], r["dir"], r["id"], TYPE_NAMES.get(r["type"], r["type"]), r["sender"],
                          r["length"]) for r in records if r["crc_ok"])
        print(f"{'path':<14}{'dir':<4}{'id':>6}  {'type':<11}{'sender':>6}{'len':>6}{'count':>7}")
        for (path, direction, msg_id, kind, sender, length), count in sorted(counts.items()):
            print(f"{path[-13:]:<14}{direction:<4}{msg_id:#06x}  {kind:<11}{sender:>6}{length:>6}{count:>7}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
