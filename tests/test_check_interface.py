"""Checks that tools/check_interface.py notices every kind of broken promise."""

import subprocess
import sys
import tempfile
from pathlib import Path

TOOL = Path(__file__).resolve().parent.parent / "tools" / "check_interface.py"

HEADER = """
#ifndef PETELIB_SAMPLE_H
#define PETELIB_SAMPLE_H
#ifdef __cplusplus
extern "C"
{
#endif
#define PLIB_VERSION_MAJOR 1
#define PLIB_VERSION_MINOR 0
#define PLIB_SAMPLE_API_MINOR 0
#define PLIB_SAMPLE_MAX 8 /* a limit */
    typedef enum plib_mood_e { PLIB_MOOD_CALM = 0, PLIB_MOOD_LOUD, PLIB_MOOD_COUNT } plib_mood_t;
    typedef struct plib_point_s { float x; float y; } plib_point_t;
    typedef struct plib_sample_api_s
    {
        uint32_t struct_size;
        void (*run)(int first, int second); /**< runs */
    } plib_sample_api_t;
    typedef void (*plib_sample_fn)(void *user);
    /** @brief Adds. */
    int plib_sample_add(int left, int right);
    static inline int plib_sample_twice(int value)
    {
        return value * 2;
    }
#ifdef __cplusplus
}
#endif
#endif
"""

SAME, NEW, BROKEN = "as promised", "not recorded yet", "break programs"

CASES = [
    ("nothing", "", "", SAME),
    ("layout and comments", "(int left, int right);", "(int left,\n        int right); /* sum */", SAME),
    ("version numbers", "VERSION_MINOR 0", "VERSION_MINOR 4", SAME),
    ("a new function", "int plib_sample_add", "void plib_sample_new(void);\n int plib_sample_add", NEW),
    ("a new entry before the count", "PLIB_MOOD_LOUD,", "PLIB_MOOD_LOUD, PLIB_MOOD_SAD,", NEW),
    ("a new entry in the middle", "PLIB_MOOD_LOUD,", "PLIB_MOOD_SAD, PLIB_MOOD_LOUD,", BROKEN),
    ("another entry value", "CALM = 0", "CALM = 1", BROKEN),
    ("another argument", "(int left, int right);", "(int left, long right);", BROKEN),
    ("a missing function", "int plib_sample_add(int left, int right);", "", BROKEN),
    ("another inline function", "int plib_sample_twice(int value)", "long plib_sample_twice(int value)", BROKEN),
    ("another macro value", "SAMPLE_MAX 8", "SAMPLE_MAX 9", BROKEN),
    ("another callback", "(*plib_sample_fn)(void *user)", "(*plib_sample_fn)(int user)", BROKEN),
    ("fields swapped", "float x; float y;", "float y; float x;", BROKEN),
    ("a plain struct that grew", "float y;", "float y; float z;", BROKEN),
    ("a table that grew without a new version", "/**< runs */", "void (*stop)(void);", BROKEN),
]


def run(folder, *options):
    command = [sys.executable, str(TOOL), "--headers", str(folder), "--promise", str(folder / "promise.json"), *options]
    result = subprocess.run(command, capture_output=True, text=True)
    return result.returncode, result.stdout + result.stderr


def main():
    failures = 0

    with tempfile.TemporaryDirectory() as name:
        folder = Path(name)
        header = folder / "petelib_sample.h"

        def check(what, text, expected, *options):
            nonlocal failures
            header.write_text(text, encoding="utf-8")
            code, output = run(folder, *options)

            if expected not in output or (code == 0) != (expected == SAME):
                print(f"FAILED {what}: expected {expected!r}, got {code}: {output}")
                failures += 1

        check("the first record", HEADER, SAME, "--record")

        for what, old, new, expected in CASES:
            assert old in HEADER, what
            check(what, HEADER.replace(old, new, 1), expected)

        grown = HEADER.replace("/**< runs */", "void (*stop)(void);").replace("API_MINOR 0", "API_MINOR 1")
        check("a table that grew with a new version", grown, NEW)
        check("recording a broken promise", HEADER.replace("SAMPLE_MAX 8", "SAMPLE_MAX 9"), BROKEN, "--record")
        check("recording what is new", grown, SAME, "--record")
        check("going back after it was recorded", HEADER, BROKEN)

    print(f"{len(CASES) + 5 - failures}/{len(CASES) + 5} checks passed")
    return failures != 0


if __name__ == "__main__":
    sys.exit(main())
