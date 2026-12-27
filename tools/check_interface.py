"""Compares petelib's public headers with the interface that was promised.

    python tools/check_interface.py            fails when something promised changed
    python tools/check_interface.py --record   writes what was added into the promise

The promise is docs/interface-1.x.json.  docs/compatibility.md explains the rules in words.
Recording refuses to drop or change anything: that needs a new major version, and with it
a new file.
"""

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PRIVATE_HEADERS = {"petelib_internal.h", "petelib_os.h", "petelib_behavior_internal.h", "petelib_archive_internal.h"}

# These change with every version, so they are not part of the promise.
FREE_MACROS = re.compile(r"PLIB_VERSION_(MINOR|PATCH|TEXT|NUMBER)|PLIB_\w+_API_MINOR|PETELIB_\w*H")


def squeeze(text):
    """The same declaration always gives the same text, however it is laid out."""
    text = re.sub(r"\s+", " ", text).strip()
    return re.sub(r" ?([(){}\[\],;*=]) ?", r"\1", text)


def split_outside_brackets(text, separator):
    parts, depth, start = [], 0, 0

    for index, letter in enumerate(text):
        depth += letter in "({["
        depth -= letter in ")}]"

        if letter == separator and depth == 0:
            parts.append(text[start:index])
            start = index + 1

    parts.append(text[start:])
    return [part for part in parts if part.strip()]


def read_macros(text, found):
    for match in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+(\w+)(\([^)]*\))?(.*)$", text, re.M):
        name, arguments, value = match.groups()

        if not FREE_MACROS.fullmatch(name):
            values = found["macros"].setdefault(name, [])
            entry = squeeze((arguments or "") + " " + value)

            if entry not in values:  # one per platform
                values.append(entry)


def read_declaration(declaration, found):
    enum = re.fullmatch(r"(?:typedef )?enum(?: (\w+))?\s*\{(.*)\}\s*(\w*)", declaration, re.S)
    record = re.fullmatch(r"(?:typedef )?struct(?: (\w+))?\s*\{(.*)\}\s*(\w*)", declaration, re.S)

    if enum:
        names = [squeeze(name) for name in split_outside_brackets(enum[2], ",")]
        found["enums"][enum[3] or enum[1] or "of " + names[0]] = names
    elif record:
        fields = [squeeze(field) for field in split_outside_brackets(record[2], ";")]
        found["structs"][record[3] or record[1]] = fields
    elif "(" in declaration and not declaration.startswith("typedef") and "=" not in declaration:
        name = re.search(r"(\w+)\s*\(", declaration)[1]
        found["functions"][name] = squeeze(re.sub(r"\{.*", "", declaration, flags=re.S))
    else:
        text = squeeze(declaration)
        name = re.search(r"\(\*(\w+)\)", text) or re.search(r"(\w+)(\[[^\]]*\])*$", text)
        found["types"][name[1]] = text


def read_header(path, found):
    text = path.read_text(encoding="utf-8")
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"\\\r?\n", " ", text)
    read_macros(text, found)
    text = re.sub(r"^[ \t]*#.*$", "", text, flags=re.M)
    text = re.sub(r'extern "C"\s*\{', "", text)
    depth, start, at = 0, 0, 0

    while at < len(text):
        letter = text[at]
        depth += letter == "{"
        depth -= letter == "}"

        if depth < 0:  # the end of extern "C"
            depth, start = 0, at + 1
        elif depth == 0 and letter == "}" and re.match(r"(static|inline)", text[start:].strip()):
            read_declaration(text[start:at + 1].strip(), found)
            start = at + 1
        elif depth == 0 and letter == ";":
            if text[start:at].strip():
                read_declaration(text[start:at].strip(), found)

            start = at + 1

        at += 1

    if text[start:].strip():
        raise ValueError(f"{path.name}: can't read {text[start:].strip()[:80]!r}")


def read_interface(folder):
    found = {"headers": [], "macros": {}, "enums": {}, "structs": {}, "functions": {}, "types": {}, "minors": {}}

    for path in sorted(folder.glob("petelib*.h")):
        if path.name not in PRIVATE_HEADERS:
            found["headers"].append(path.name)
            read_header(path, found)

            for name, minor in re.findall(r"#define (PLIB_\w+_API)_MINOR (\d+)", path.read_text(encoding="utf-8")):
                found["minors"][name] = int(minor)

    return found


def get_api_name(struct):
    """plib_audio_api_t and plib_navigation_api_v2_t have a version of their own."""
    match = re.fullmatch(r"(plib_\w+_api)(_v\d+)?_t", struct)
    return match[1].upper() if match else None


def compare(promised, found):
    """What breaks the promise, and what is new."""
    broken, added = [], []

    for header in promised["headers"]:
        if header not in found["headers"]:
            broken.append(f"{header} is gone")

    for kind in ("macros", "functions", "types"):
        for name, text in promised[kind].items():
            if name not in found[kind]:
                broken.append(f"{name} is gone")
            elif found[kind][name] != text:
                broken.append(f"{name} changed\n    from {text}\n    to   {found[kind][name]}")

    for name, old in promised["enums"].items():
        new = found["enums"].get(name)

        if new is None:
            broken.append(f"{name} is gone")
            continue

        # A last entry that counts the others moves when one is added.
        kept = old[:-1] if re.search(r"_COUNT$", old[-1]) and len(new) > len(old) else old

        if new[:len(kept)] != kept or old[-1] not in new:
            broken.append(f"{name}: an entry was changed, removed or put before the end")
        elif len(new) > len(old):
            added.append(f"{name}: {', '.join(entry for entry in new if entry not in old)}")

    for name, old in promised["structs"].items():
        new = found["structs"].get(name)

        if new is None:
            broken.append(f"{name} is gone")
        elif new[:len(old)] != old:
            broken.append(f"{name}: a field was changed, removed or put before the end")
        elif len(new) > len(old):
            api = get_api_name(name)

            if "struct_size" not in old[0]:
                broken.append(f"{name} grew, but has no struct_size: programs can't tell which version they got")
            elif api in promised["minors"] and found["minors"].get(api, 0) <= promised["minors"][api]:
                broken.append(f"{name} grew: raise {api}_MINOR")
            else:
                added.append(f"{name}: {len(new) - len(old)} more")

    for kind in ("macros", "enums", "structs", "functions", "types"):
        added += [name for name in found[kind] if name not in promised[kind]]

    added += [header for header in found["headers"] if header not in promised["headers"]]
    return broken, added


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--record", action="store_true", help="add what is new to the promise")
    parser.add_argument("--headers", type=Path, default=ROOT / "src")
    parser.add_argument("--promise", type=Path, help="default: docs/interface-<major>.x.json")
    arguments = parser.parse_args()
    found = read_interface(arguments.headers)
    major = found["macros"]["PLIB_VERSION_MAJOR"][0]
    promise = arguments.promise or ROOT / "docs" / f"interface-{major}.x.json"
    broken, added = [], []

    if promise.exists():
        broken, added = compare(json.loads(promise.read_text(encoding="utf-8")), found)
    elif not arguments.record:
        sys.exit(f"{promise} is missing: run with --record for a new major version")

    if broken:
        sys.exit("These changes break programs that use petelib:\n- " + "\n- ".join(broken))

    if arguments.record:
        with open(promise, "w", encoding="utf-8", newline="\n") as file:
            json.dump(found, file, indent=1)
            file.write("\n")
    elif added:
        sys.exit("New, but not recorded yet (run tools/check_interface.py --record):\n- " + "\n- ".join(added))

    print(f"The interface is as promised: {len(found['functions'])} functions, {len(found['structs'])} structs, {len(found['headers'])} headers")


if __name__ == "__main__":
    main()
