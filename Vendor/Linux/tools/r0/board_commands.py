#!/usr/bin/env python3
"""从 strace 日志中提取 GNSS 板卡确认过的命令（P5 R0 逆向采集）。

Unicore 板卡对每条收到的命令回显 `$command,<命令>,response: <结果>*<校验>`。Surveyor 会把蓝牙和
电台收到的全部数据原样转发给板卡，板卡对这些非命令文本回 `NO MATCHING FUNC` 或
`GRAMMAR ERROR`；默认只列出真正被识别的命令，`--all` 时一并列出语法错误。

用法：
    board_commands.py LOG [--path ttyHSL2] [--all]
"""
import argparse
import re
import sys

from nm_extract import iter_calls

ECHO_RE = re.compile(rb"\$command,(.*?),response: ([^*\r\n]*)\*")


def main(argv=None):
    parser = argparse.ArgumentParser(description="提取 GNSS 板卡确认过的命令")
    parser.add_argument("log")
    parser.add_argument("--path", default="ttyHSL2", help="板卡串口路径子串（默认 ttyHSL2）")
    parser.add_argument("--all", action="store_true", help="同时列出 GRAMMAR ERROR（转发进来的 NMEA 等）")
    args = parser.parse_args(argv)

    pending = b""
    last = None
    with open(args.log, encoding="utf-8", errors="replace") as log:
        for ts, _tid, op, path, data, _trunc in iter_calls(log):
            if op != "read" or args.path not in path:
                continue
            pending += data
            end = 0
            for match in ECHO_RE.finditer(pending):
                end = match.end()
                command = match[1].decode(errors="replace")
                result = match[2].decode(errors="replace").strip()
                if "NO MATCHING" in result or (not args.all and "GRAMMAR ERROR" in result
                                               and command.startswith(("GN", "GP"))):
                    continue
                if (command, result) != last:
                    print(f"{ts}  {command:<36} -> {result[:48]}")
                last = (command, result)
            # 保留尚未出现完整回显的尾部，回显可能跨两次 read。
            pending = pending[end:][-1024:]
    return 0


if __name__ == "__main__":
    sys.exit(main())
