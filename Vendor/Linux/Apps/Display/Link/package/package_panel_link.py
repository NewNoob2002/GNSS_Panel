#!/usr/bin/env python3
"""将 RK3506 panel_link 及其全部静态依赖合并为单个 libpanel_link.a，并组装业务交付包。

依赖列表直接来自 CMake File API (codemodel-v2)，避免手抄过期清单；
合并归档时为每个成员加上来源序号与归档名前缀，防止不同归档内的同名 .o 互相覆盖。
"""

import argparse
import glob
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
from collections import Counter, deque
from pathlib import Path

PACKAGE_DIR = Path(__file__).resolve().parent
LINK_DIR = PACKAGE_DIR.parent
LINUX_DIR = LINK_DIR.parents[2]
PANEL_HEADER = LINK_DIR / "panel_link.h"
DEFAULT_ARM_FLAGS = "-march=armv7-a+neon-vfpv4 -mfloat-abi=hard"
PACKAGE_FILES = (
    ("panel_bridge.h", "panel_bridge.h"),
    ("panel_bridge.c", "panel_bridge.c"),
    ("INTEGRATION.md", "INTEGRATION.md"),
    ("example/Makefile", "example/Makefile"),
    ("example/main.c", "example/main.c"),
)


def run(cmd: list[str], cwd: Path | None = None, capture: bool = False) -> subprocess.CompletedProcess[str]:
    print("+ " + shlex.join(str(x) for x in cmd), flush=True)
    return subprocess.run(
        [str(x) for x in cmd],
        cwd=cwd,
        check=True,
        text=True,
        capture_output=capture,
    )


def ensure_codemodel(build_dir: Path, reconfigure: bool = True) -> dict:
    """确保构建目录存在 codemodel-v2 回复并读取其 JSON。"""
    query_dir = build_dir / ".cmake" / "api" / "v1" / "query"
    reply_dir = build_dir / ".cmake" / "api" / "v1" / "reply"
    query_dir.mkdir(parents=True, exist_ok=True)
    (query_dir / "codemodel-v2").touch()
    indices = sorted(glob.glob(str(reply_dir / "index-*.json")))
    if reconfigure or not indices:
        run(["cmake", build_dir])
        indices = sorted(glob.glob(str(reply_dir / "index-*.json")))
    if not indices:
        raise RuntimeError(f"未在 {reply_dir} 找到 CMake File API index 文件")
    index = json.loads(Path(indices[-1]).read_text(encoding="utf-8"))
    cm_file = index["reply"]["codemodel-v2"]["jsonFile"]
    return json.loads((reply_dir / cm_file).read_text(encoding="utf-8"))


def find_target(targets: dict[str, dict], name: str) -> dict:
    for tgt in targets.values():
        if tgt.get("name") == name:
            return tgt
    raise RuntimeError(f"在 codemodel 中未找到目标: {name}")


def collect_inputs(
    build_dir: Path, root_target: str = "panel_link", reconfigure: bool = True
) -> tuple[list[Path], list[str], list[str]]:
    """沿 codemodel dependencies 收集 panel_link 及全部传递静态库/OBJECT 库产物。"""
    cm = ensure_codemodel(build_dir, reconfigure=reconfigure)
    reply_dir = build_dir / ".cmake" / "api" / "v1" / "reply"
    config = cm["configurations"][0]
    targets: dict[str, dict] = {}
    for ref in config["targets"]:
        data = json.loads((reply_dir / ref["jsonFile"]).read_text(encoding="utf-8"))
        targets[data["id"]] = data

    root = find_target(targets, root_target)
    visited: set[str] = set()
    ordered: list[dict] = []
    queue: deque[str] = deque([root["id"]])
    while queue:
        tid = queue.popleft()
        if tid in visited or tid not in targets:
            continue
        visited.add(tid)
        tgt = targets[tid]
        ordered.append(tgt)
        for dep in tgt.get("dependencies", []):
            if dep["id"] not in visited:
                queue.append(dep["id"])

    artifacts: list[Path] = []
    seen_paths: set[Path] = set()
    dep_names: list[str] = []
    sys_libs: list[str] = []

    for tgt in ordered:
        ttype = tgt.get("type", "")
        if ttype not in ("STATIC_LIBRARY", "OBJECT_LIBRARY"):
            continue
        dep_names.append(f"{tgt['name']} ({ttype})")
        for art in tgt.get("artifacts", []):
            p = Path(art["path"])
            if not p.is_absolute():
                p = build_dir / p
            p = p.resolve()
            if not p.exists():
                raise RuntimeError(f"缺少构建产物: {p} (目标 {tgt['name']})")
            if p not in seen_paths:
                seen_paths.add(p)
                artifacts.append(p)
        # 收集非项目自身静态库的系统链接参数（如 -lpthread / -lm）供 BUILD_INFO 记录
        for frag in tgt.get("link", {}).get("commandFragments", []):
            if frag.get("role") == "libraries":
                token = frag.get("fragment", "").strip()
                if token.startswith("-l") and token not in sys_libs:
                    sys_libs.append(token)

    if not artifacts:
        raise RuntimeError(f"未收集到目标 {root_target} 的任何静态库或对象文件")
    return artifacts, dep_names, sys_libs


def detect_ar(build_dir: Path, explicit_ar: str | None, toolchain_prefix: str | None) -> str:
    if explicit_ar:
        return explicit_ar
    if toolchain_prefix:
        candidate = f"{toolchain_prefix}ar"
        if shutil.which(candidate) or Path(candidate).exists():
            return candidate
    cache = build_dir / "CMakeCache.txt"
    if cache.exists():
        text = cache.read_text(encoding="utf-8", errors="replace")
        m = re.search(r"^CMAKE_AR:FILEPATH=(.+)$", text, flags=re.M)
        if m and m.group(1).strip() and m.group(1).strip() != "CMAKE_AR-NOTFOUND":
            return m.group(1).strip()
    return "ar"


def detect_compiler_info(build_dir: Path) -> str:
    cache = build_dir / "CMakeCache.txt"
    if not cache.exists():
        return "unknown"
    text = cache.read_text(encoding="utf-8", errors="replace")
    m = re.search(r"^CMAKE_CXX_COMPILER:(?:FILEPATH|STRING|UNINITIALIZED)=(.+)$", text, flags=re.M)
    if not m:
        return "unknown"
    cxx = m.group(1).strip()
    try:
        out = subprocess.run([cxx, "--version"], capture_output=True, text=True, check=True).stdout.splitlines()
        return f"{cxx} ({out[0]})" if out else cxx
    except (OSError, subprocess.CalledProcessError):
        return cxx


def merge_archives(ar: str, artifacts: list[Path], out_lib: Path) -> int:
    """将多个 .a 和 .o 合并为单个 libpanel_link.a；成员重命名避免同名 .o 覆盖。"""
    out_lib.parent.mkdir(parents=True, exist_ok=True)
    if out_lib.exists():
        out_lib.unlink()

    object_files: list[Path] = []
    with tempfile.TemporaryDirectory(prefix="panel_link_merge_") as tmp:
        tmp_path = Path(tmp)
        for idx, art in enumerate(artifacts):
            if art.suffix == ".a":
                # 逐个归档解压到独立目录，避免不同 .a 中同名 .o 互相覆盖
                sub = tmp_path / f"{idx:03d}_{art.stem}"
                sub.mkdir()
                # 用 `ar t` 顺序保留归档成员顺序；若同一 .a 内仍有同名成员，按出现次数编号提取
                members = run([ar, "t", art], capture=True).stdout.splitlines()
                if any(not m or Path(m).name != m or m in (".", "..") for m in members):
                    raise RuntimeError(f"归档成员名无效: {art}")
                if len(set(members)) != len(members):
                    counts: Counter[str] = Counter()
                    for m in members:
                        counts[m] += 1
                        n = counts[m]
                        run([ar, "xN", str(n), art, m], cwd=sub)
                        src = sub / m
                        dst = tmp_path / f"{idx:03d}_{art.stem}__{n:02d}__{m}"
                        src.rename(dst)
                        object_files.append(dst)
                else:
                    run([ar, "x", art], cwd=sub)
                    for m in members:
                        src = sub / m
                        dst = tmp_path / f"{idx:03d}_{art.stem}__{m}"
                        src.rename(dst)
                        object_files.append(dst)
            else:
                dst = tmp_path / f"{idx:03d}_obj__{art.name}"
                shutil.copy2(art, dst)
                object_files.append(dst)

        if not object_files:
            raise RuntimeError("解压后未得到任何目标文件 (.o)")

        # 使用 response file 避免命令行过长
        resp = tmp_path / "objects.rsp"
        resp.write_text("\n".join(shlex.quote(str(p)) for p in object_files) + "\n", encoding="utf-8")
        run([ar, "rcs", out_lib, f"@{resp}"])

    return len(object_files)


def git_revision() -> str:
    try:
        return subprocess.run(
            ["git", "-C", str(LINUX_DIR), "rev-parse", "--short", "HEAD"],
            capture_output=True, text=True, check=True,
        ).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


def write_build_info(out_dir: Path, build_dir: Path, dep_names: list[str], sys_libs: list[str],
                     obj_count: int, ar: str, flags: str) -> None:
    lines = [
        f"git_commit: {git_revision()}",
        f"build_dir: {build_dir}",
        f"compiler: {detect_compiler_info(build_dir)}",
        f"ar: {ar}",
        f"extra_flags: {flags or '(default)'}",
        f"merged_objects: {obj_count}",
        f"link_libs: {' '.join(sys_libs) if sys_libs else '-lpthread -lm'}",
        "dependencies:",
    ]
    lines.extend(f"  - {name}" for name in dep_names)
    (out_dir / "BUILD_INFO.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")


def is_gcc_12(cxx: str) -> bool:
    """检查 C++ 编译器是否为 GCC 12.x（以自动规避 SystemInfosView.cpp 的 stringop-overread 误报）。"""
    try:
        out = subprocess.run([cxx, "-dumpversion"], capture_output=True, text=True, check=True).stdout.strip()
        return out.startswith("12.") or out == "12"
    except (OSError, subprocess.CalledProcessError):
        return False


def configure_and_build(build_dir: Path, toolchain_file: str | None, toolchain_prefix: str | None,
                        build_type: str, flags: str | None, jobs: int | None) -> None:
    cmd = ["cmake", "-S", str(LINUX_DIR), "-B", str(build_dir), f"-DCMAKE_BUILD_TYPE={build_type}"]
    if shutil.which("ninja"):
        cmd.extend(["-G", "Ninja"])
    cxx_probe = None
    if toolchain_file:
        cmd.append(f"-DCMAKE_TOOLCHAIN_FILE={Path(toolchain_file).resolve()}")
    elif toolchain_prefix:
        cc = f"{toolchain_prefix}gcc"
        cxx = f"{toolchain_prefix}g++"
        cxx_probe = cxx
        cmd.extend([
            "-DCMAKE_SYSTEM_NAME=Linux",
            "-DCMAKE_SYSTEM_PROCESSOR=arm",
            f"-DCMAKE_C_COMPILER={cc}",
            f"-DCMAKE_CXX_COMPILER={cxx}",
            f"-DCMAKE_AR={toolchain_prefix}ar",
        ])
    else:
        cxx_probe = shutil.which("c++") or shutil.which("g++")
    c_flags = flags or ""
    cxx_flags = flags or ""
    # 针对 GCC 12.x（含 12.3/12.4）在 -O3 -Werror 下的 stringop-overread 误报，仅对打包构建生效，不改动 App/。
    if "stringop-overread" not in cxx_flags and (
        (cxx_probe and is_gcc_12(cxx_probe)) or toolchain_file is not None
    ):
        cxx_flags = f"{cxx_flags} -Wno-stringop-overread".strip()
    if c_flags:
        cmd.append(f"-DCMAKE_C_FLAGS={c_flags}")
    if cxx_flags:
        cmd.append(f"-DCMAKE_CXX_FLAGS={cxx_flags}")
    run(cmd)
    build_cmd = ["cmake", "--build", str(build_dir), "--target", "panel_link"]
    if jobs:
        build_cmd.extend(["-j", str(jobs)])
    else:
        build_cmd.append("-j")
    run(build_cmd)


def validate_output(out_dir: Path, build_dir: Path, tar_path: Path | None) -> None:
    if out_dir == build_dir or out_dir in build_dir.parents:
        raise RuntimeError(f"输出目录不能包含构建目录: {out_dir}")
    if out_dir.is_symlink() or (out_dir.exists() and (not out_dir.is_dir() or any(out_dir.iterdir()))):
        raise RuntimeError(f"请选择新的或空的输出目录: {out_dir}")
    if tar_path and (tar_path.exists() or tar_path.is_symlink()):
        raise RuntimeError(f"压缩包已存在: {tar_path}")


def assemble_package(
    out_dir: Path, build_dir: Path, ar: str, flags: str, tar_path: Path | None, reconfigure: bool = True
) -> None:
    artifacts, dep_names, sys_libs = collect_inputs(build_dir, reconfigure=reconfigure)
    out_dir.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".panel-link-", dir=out_dir.parent) as tmp:
        staged = Path(tmp) / out_dir.name
        obj_count = merge_archives(ar, artifacts, staged / "lib" / "libpanel_link.a")
        (staged / "include").mkdir()
        shutil.copy2(PANEL_HEADER, staged / "include" / "panel_link.h")
        for src_rel, dst_rel in PACKAGE_FILES:
            dst = staged / dst_rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(PACKAGE_DIR / src_rel, dst)
        write_build_info(staged, build_dir, dep_names, sys_libs, obj_count, ar, flags)

        if tar_path:
            archive = Path(tmp) / "package.tar.gz"
            with tarfile.open(archive, "w:gz") as tf:
                tf.add(staged, arcname=out_dir.name)
            os.link(archive, tar_path)  # 同一目录层级内发布，已存在的压缩包不会被覆盖。
        staged.rename(out_dir)  # 只会替换空目录；已有文件时失败并保留原目录。


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="构建并打包 RK3506 面板单一静态库交付包")
    src = parser.add_mutually_exclusive_group(required=False)
    src.add_argument("--toolchain-file", help="CMake toolchain file 路径")
    src.add_argument("--toolchain-prefix", help="交叉工具链前缀，例如 /path/to/arm-none-linux-gnueabihf-")
    src.add_argument("--from-build", help="直接从已有 CMake 构建目录打包（跳过配置与编译）")
    src.add_argument("--host", action="store_true", help="使用本机工具链构建并打包")
    parser.add_argument("--build-dir", help="CMake 构建目录（默认 <out>.build）")
    parser.add_argument("--build-type", default="Release", help="CMake 构建类型（默认 Release）")
    parser.add_argument("--flags", help=f"追加到 C/CXX 的编译参数（交叉编译未指定时默认 {DEFAULT_ARM_FLAGS}）")
    parser.add_argument("--ar", help="指定 ar 可执行文件")
    parser.add_argument("--out", required=True, help="输出交付目录")
    parser.add_argument("--jobs", type=int, help="并行编译任务数")
    parser.add_argument("--no-reconfigure", action="store_true", help="--from-build 下若已有 codemodel-v2 回复则不再调用 cmake")
    parser.add_argument("--no-tar", action="store_true", help="不生成 .tar.gz 压缩包")
    return parser.parse_args()


def package(args: argparse.Namespace) -> None:
    requested_out = Path(args.out)
    if requested_out.is_symlink():
        raise RuntimeError(f"输出目录不能是符号链接: {requested_out}")
    out_dir = requested_out.resolve()
    tar_path = None if args.no_tar else out_dir.with_name(out_dir.name + ".tar.gz")
    flags = args.flags
    if not args.from_build and not args.host and flags is None and (args.toolchain_prefix or args.toolchain_file):
        flags = DEFAULT_ARM_FLAGS

    if args.from_build:
        build_dir = Path(args.from_build).resolve()
        if not build_dir.is_dir():
            raise RuntimeError(f"构建目录不存在: {build_dir}")
    else:
        build_dir = Path(args.build_dir).resolve() if args.build_dir else out_dir.with_name(out_dir.name + ".build")
    validate_output(out_dir, build_dir, tar_path)
    if not args.from_build:
        configure_and_build(build_dir, args.toolchain_file, args.toolchain_prefix, args.build_type, flags, args.jobs)

    ar = detect_ar(build_dir, args.ar, args.toolchain_prefix)
    if os.sep in ar:
        ar = str(Path(ar).resolve())  # 解包时 cwd 会切换到临时目录。
    assemble_package(out_dir, build_dir, ar, flags or "", tar_path, reconfigure=not args.no_reconfigure)

    print(f"交付目录: {out_dir}")
    print(f"合并静态库: {out_dir / 'lib' / 'libpanel_link.a'}")
    if tar_path:
        print(f"压缩包: {tar_path}")


def main() -> int:
    try:
        package(parse_args())
    except (OSError, RuntimeError, subprocess.CalledProcessError, tarfile.TarError) as error:
        print(f"打包失败: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
