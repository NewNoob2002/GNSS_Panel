"""package_panel_link.py 的输出目录保护回归：python3 -B panel_package_test.py <脚本路径>。

拒绝路径都在校验阶段返回，不需要真实的 CMake 构建目录；成功路径由 panel_package_link 覆盖。
"""

import subprocess
import sys
import tempfile
from pathlib import Path

SCRIPT = sys.argv[1]


def package(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run([sys.executable, "-B", SCRIPT, *args], capture_output=True, text=True)


def refused(result: subprocess.CompletedProcess[str], what: str) -> None:
    assert result.returncode != 0, f"{what}: 应当失败\n{result.stdout}{result.stderr}"
    assert result.stderr.strip(), f"{what}: 失败时应有说明"


def listing(path: Path) -> list[str]:
    return sorted(p.name for p in path.iterdir())


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="panel_pkg_guard_") as tmp:
        root = Path(tmp)
        build = root / "build"
        build.mkdir()
        (build / "CMakeCache.txt").write_text("fake", encoding="utf-8")
        common = ("--from-build", str(build), "--no-reconfigure", "--ar", "ar")

        # 1. 已存在且非空的输出目录：拒绝，用户文件原样保留。
        used = root / "used"
        used.mkdir()
        (used / "keep.txt").write_text("user data", encoding="utf-8")
        before = listing(root)
        refused(package(*common, "--no-tar", "--out", str(used)), "非空输出目录")
        assert (used / "keep.txt").read_text(encoding="utf-8") == "user data"
        assert listing(used) == ["keep.txt"] and listing(root) == before

        # 2. 输出路径是已存在的文件：拒绝，文件不被改动。
        target = root / "file.out"
        target.write_text("not a directory", encoding="utf-8")
        refused(package(*common, "--no-tar", "--out", str(target)), "输出路径是文件")
        assert target.read_text(encoding="utf-8") == "not a directory"

        # 3. 输出路径是符号链接：拒绝，链接目标原样保留。
        real = root / "real"
        real.mkdir()
        (real / "keep.txt").write_text("user data", encoding="utf-8")
        link = root / "link"
        link.symlink_to(real, target_is_directory=True)
        refused(package(*common, "--no-tar", "--out", str(link)), "输出路径是符号链接")
        assert link.is_symlink() and (real / "keep.txt").read_text(encoding="utf-8") == "user data"

        # 4. 同名压缩包已存在：拒绝，不覆盖。
        fresh = root / "fresh"
        archive = root / "fresh.tar.gz"
        archive.write_bytes(b"previous package")
        refused(package(*common, "--out", str(fresh)), "压缩包已存在")
        assert archive.read_bytes() == b"previous package" and not fresh.exists()

        # 5. 输出目录就是构建目录，或是构建目录的上级：拒绝，构建目录不被改动。
        refused(package(*common, "--no-tar", "--out", str(build)), "输出目录等于构建目录")
        refused(package(*common, "--no-tar", "--out", str(root)), "输出目录包含构建目录")
        assert (build / "CMakeCache.txt").read_text(encoding="utf-8") == "fake"

        # 6. 构建目录不存在：拒绝。
        refused(package("--from-build", str(root / "missing"), "--no-reconfigure", "--no-tar", "--out",
                        str(root / "any")), "构建目录不存在")
        assert not (root / "any").exists()

    print("panel_package_test: OK")


if __name__ == "__main__":
    main()
