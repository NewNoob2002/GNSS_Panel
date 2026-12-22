"""检查自有 Markdown 的相对链接：目标文件存在，且锚点对应目标中的标题。"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent
# 第三方文档保持上游原样
THIRD_PARTY = re.compile(r"^(External/|Vendor/HC32/(Libraries|Platform/(DDL|CMSIS))/)")


def text_of(path: Path) -> str:
    """去掉代码块，避免把示例当作标题或链接。"""
    return re.sub(r"```.*?```", "", path.read_text(encoding="utf-8"), flags=re.S)


def anchors(path: Path) -> set[str]:
    """按 GitHub 规则由标题生成锚点；重名标题依次加 -1、-2。"""
    result: set[str] = set()
    for title in re.findall(r"^#+ (.*)$", text_of(path), flags=re.M):
        title = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", title).replace("`", "").strip().lower()
        base = re.sub(r"\s", "-", re.sub(r"[^\w\s-]", "", title))
        name, count = base, 0
        while name in result:
            count += 1
            name = f"{base}-{count}"
        result.add(name)
    return result


listing = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z", "--cached", "--others", "--exclude-standard", "*.md"],
                         capture_output=True, text=True, check=True).stdout
documents = [ROOT / name for name in listing.split("\0") if name and not THIRD_PARTY.match(name) and (ROOT / name).is_file()]
if not documents:
    sys.exit("没有找到任何文档")

errors = []
for document in documents:
    for link in re.findall(r"\]\(([^)\s]+)\)", re.sub(r"`[^`\n]*`", "", text_of(document))):
        if re.match(r"[a-z]+:", link):
            continue
        name, _, anchor = link.partition("#")
        target = (document.parent / name).resolve() if name else document
        where = f"{document.relative_to(ROOT)}: {link}"
        if not target.exists():
            errors.append(f"{where}（文件不存在）")
        elif anchor and target.suffix == ".md" and anchor not in anchors(target):
            errors.append(f"{where}（没有这个标题）")
if errors:
    print("\n".join(errors))
    sys.exit(1)
print(f"{len(documents)} 份文档的相对链接有效")
