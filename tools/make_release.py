"""Checks that petelib is ready, then packs it.

    python tools/make_release.py            a final version
    python tools/make_release.py --trial    for yourself: also with open points, which it lists

Writes petelib-<version>.zip and its SHA-256 checksum to build/release.  Publishes nothing.
docs/releasing.md has the steps around it.
"""

import argparse
import hashlib
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FOLDER = ROOT / "build" / "release"


def read(name):
    return (ROOT / name).read_text(encoding="utf-8")


def run(*command, folder=ROOT):
    result = subprocess.run([str(part) for part in command], cwd=folder, capture_output=True, text=True)
    return result.returncode == 0, (result.stdout + result.stderr).strip()


def find_open_points(version):
    points = []
    change = re.search(rf"^## {re.escape(version)} \((.*)\)$", read("CHANGELOG.md"), re.M)

    if "-" in version:
        points.append(f"{version} is not a final version (src/petelib_version.h)")

    if not change:
        points.append(f"CHANGELOG.md has no entry for {version}")
    elif not re.search(r"\d{4}", change[1]):
        points.append(f"CHANGELOG.md has no date for {version}")

    if "MIT License" in read("LICENSE"):
        points.append("LICENSE is still MIT: everyone who gets the package may pass it on (docs/licensing.md)")

    is_clean, changes = run("git", "status", "--porcelain")

    if not is_clean or changes:
        points.append("There are changes that are not committed")

    for tool in ("check_interface.py", "check_docs.py"):
        is_good, output = run(sys.executable, ROOT / "tools" / tool)

        if not is_good:
            points.append(output)

    return points


def do(what, *command):
    print(what)
    is_good, output = run(*command)

    if not is_good:
        sys.exit(f"{output}\n\nFAILED: {what}")


def pack(folder, archive):
    """The same files always give the same archive: sorted, and with one fixed date."""
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as file:
        for path in sorted(folder.rglob("*")):
            if path.is_file():
                entry = zipfile.ZipInfo(path.relative_to(folder.parent).as_posix(), (2026, 1, 1, 0, 0, 0))
                entry.compress_type = zipfile.ZIP_DEFLATED
                entry.external_attr = 0o644 << 16
                file.writestr(entry, path.read_bytes())


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--trial", action="store_true", help="pack in spite of open points")
    arguments = parser.parse_args()
    version = re.search(r'PLIB_VERSION_TEXT "([^"]+)"', read("src/petelib_version.h"))[1]
    points = find_open_points(version)

    if points:
        print("Open points:\n- " + "\n- ".join(points))

        if not arguments.trial:
            sys.exit(1)

    name = f"petelib-{version}" + ("-trial" if points else "")
    build = FOLDER / "build"
    package = FOLDER / name
    shutil.rmtree(package, ignore_errors=True)
    FOLDER.mkdir(parents=True, exist_ok=True)
    do("Configuring", "cmake", "-S", ROOT, "-B", build, "-DCMAKE_BUILD_TYPE=Release", "-DPETELIB_INSTALL_FOLDER=.",
       "-DPETELIB_WARNINGS_AS_ERRORS=ON", "-DPETELIB_BUILD_TESTS=ON", "-DPETELIB_TEST_PACKAGE=ON")
    do("Building", "cmake", "--build", build, "--config", "Release", "--parallel")
    do("Testing; takes some minutes", "ctest", "--test-dir", build, "-C", "Release", "--output-on-failure", "--no-tests=error")
    do("Collecting the files", "cmake", "--install", build, "--config", "Release", "--component", "petelib", "--prefix", package)

    archive = FOLDER / f"{name}.zip"
    pack(package, archive)
    checksum = hashlib.sha256(archive.read_bytes()).hexdigest()
    (FOLDER / f"{name}.zip.sha256").write_text(f"{checksum}  {archive.name}\n", encoding="utf-8", newline="\n")
    print(f"{archive}\n{checksum}")


if __name__ == "__main__":
    main()
