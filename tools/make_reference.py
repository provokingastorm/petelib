"""Makes petelib's reference with Doxygen.

    python tools/make_reference.py

It writes web pages, build/reference/index.html, and one Windows help file with the same
contents, build/petelib.chm.  The help file needs Microsoft's HTML Help Workshop, which
exists only for Windows; without it, only the web pages are made.
"""

import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"

# Doxygen 1.17 writes the text of a link to a section twice: once in the link, once behind it.
DOUBLED_LINK = re.compile(rb'(<a class="el" [^>]*>([^<]+)</a>)\2')


def find_program(name, folders):
    """The program's path, from PATH or from where its installer puts it, or None."""
    for folder in folders:
        path = Path(folder) / f"{name}.exe"

        if path.is_file():
            return str(path)

    return shutil.which(name)


def make_pages(doxygen, settings, folder):
    """Runs Doxygen into an empty folder.  Returns False when it fails."""
    shutil.rmtree(folder, ignore_errors=True)

    if subprocess.run([doxygen, settings], cwd=ROOT).returncode != 0:
        return False

    for page in folder.glob("*.html"):
        text = page.read_bytes()
        corrected = DOUBLED_LINK.sub(rb"\1", text)

        if corrected != text:
            page.write_bytes(corrected)

    return True


def make_help(compiler, folder, target):
    """Compiles the pages.  The compiler's exit code says little, so look for the file."""
    target.unlink(missing_ok=True)

    result = subprocess.run([compiler, "index.hhp"], cwd=folder, capture_output=True, text=True, errors="replace")

    if not target.is_file():
        print(result.stdout)
        return False

    return True


def main():
    programs = os.environ.get("ProgramFiles", "")
    old_programs = os.environ.get("ProgramFiles(x86)", "")
    doxygen = find_program("doxygen", [Path(programs) / "doxygen/bin"])
    compiler = find_program("hhc", [Path(old_programs) / "HTML Help Workshop"])

    if doxygen is None:
        print("Doxygen is missing: https://www.doxygen.nl")
        return 1

    if not make_pages(doxygen, "docs/Doxyfile", BUILD / "reference"):
        return 1

    print(f"Web pages: {BUILD / 'reference' / 'index.html'}")

    if compiler is None:
        print("No help file: Microsoft's HTML Help Workshop is not installed")
        return 0

    help_folder = BUILD / "reference_help"
    help_file = BUILD / "petelib.chm"

    if not make_pages(doxygen, "docs/Doxyfile.chm", help_folder) or not make_help(compiler, help_folder, help_file):
        print("The help file could not be made")
        return 1

    shutil.rmtree(help_folder)
    print(f"Help file: {help_file}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
