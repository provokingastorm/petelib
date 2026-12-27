"""Keeps the documentation true.

    python tools/check_docs.py             fails when something is out of date
    python tools/check_docs.py --update    copies the code into the manual again

- Code in docs/manual.md after a line such as <!-- code: tests/test_manual.c#save write -->
  is the same as in that file, between /* [save write] */ and /* [/save write] */.
  Without a #name, it is the whole file.
- Links between the documents lead somewhere, also the ones to a heading.
- The manual mentions every public header.
"""

import argparse
import re
import sys
import textwrap
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MANUAL = ROOT / "docs" / "manual.md"
DOCUMENTS = ["README.md", "CHANGELOG.md", "SECURITY.md", "THIRD_PARTY_NOTICES.md", "docs/manual.md", "docs/interface-rules.md",
             "docs/compatibility.md", "docs/releasing.md", "docs/licensing.md"]
NOT_IN_PACKAGE = {"docs/releasing.md", "docs/licensing.md"}
PRIVATE_HEADERS = {"petelib_internal.h", "petelib_os.h", "petelib_behavior_internal.h", "petelib_archive_internal.h"}
BLOCK = re.compile(r"(<!-- code: ([^#\s]+)(?:#([^>]+?))? -->\n)```(\w*)\n(.*?)```\n", re.S)


def read(path):
    return path.read_text(encoding="utf-8")


def get_code(file, part):
    text = read(ROOT / file)

    if part is None:
        return text

    match = re.search(rf"^[ ]*/\* \[{re.escape(part)}\] \*/\n(.*?)^[ ]*/\* \[/{re.escape(part)}\] \*/$", text, re.S | re.M)

    if not match:
        raise SystemExit(f"{file} has no part [{part}]")

    return textwrap.dedent(match[1])


def get_anchors(text):
    """The names GitHub gives to headings."""
    text = re.sub(r"^```.*?^```", "", text, flags=re.S | re.M)
    headings = re.findall(r"^#+ (.+)$", text, re.M)
    return {re.sub(r"[^\w\- ]", "", heading.lower()).replace(" ", "-") for heading in headings}


def check_links(problems):
    for name in DOCUMENTS:
        path = ROOT / name
        text = read(path) if path.exists() else ""

        if not text.strip():
            problems.append(f"{name} is missing or empty")

        for target in re.findall(r"\]\(([^)\s]+)\)", re.sub(r"^```.*?^```", "", text, flags=re.S | re.M)):
            if re.match(r"\w+:", target):
                continue

            file, _, anchor = target.partition("#")
            other = (path.parent / file).resolve() if file else path

            if not other.exists():
                problems.append(f"{name}: {target} does not exist")
            elif anchor and anchor not in get_anchors(read(other)):
                problems.append(f"{name}: {target}: no such heading")
            elif name not in NOT_IN_PACKAGE and other.is_relative_to(ROOT) and other.relative_to(ROOT).as_posix() in NOT_IN_PACKAGE:
                problems.append(f"{name}: {target} is not in the package")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--update", action="store_true", help="copy the code into the manual")
    arguments = parser.parse_args()
    manual = read(MANUAL)
    current = BLOCK.sub(lambda match: f"{match[1]}```{match[4]}\n{get_code(match[2], match[3])}```\n", manual)
    problems = []

    if current != manual:
        if arguments.update:
            MANUAL.write_text(current, encoding="utf-8", newline="\n")
        else:
            problems.append("docs/manual.md shows old code: run tools/check_docs.py --update")

    shown = {match[3] for match in BLOCK.finditer(current)}
    problems += [f"docs/manual.md does not show [{part}]" for part in re.findall(r"/\* \[([^/\]][^\]]*)\] \*/", read(ROOT / "tests/test_manual.c")) if part not in shown]
    problems += [f"docs/manual.md does not mention {path.name}" for path in sorted((ROOT / "src").glob("petelib_*.h")) if path.name not in PRIVATE_HEADERS and path.name not in current]
    check_links(problems)

    if problems:
        sys.exit("- " + "\n- ".join(problems))

    print("The documents are up to date")


if __name__ == "__main__":
    main()
