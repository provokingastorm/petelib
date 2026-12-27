# Compatibility and support

This is what you can rely on when you use petelib 1.x.

## Version numbers

`1.4.2` means major version 1, minor version 4, patch 2.

| Changes | May contain |
|---|---|
| Patch (1.4.2 to 1.4.3) | Corrections only |
| Minor (1.4 to 1.5) | Additions and corrections |
| Major (1.x to 2.0) | Changes that break programs, with a guide for moving |

A version with a dash, such as `1.0.0-rc.1`, is a trial. The promise below begins with
1.0.0.

## The promise

**A program that compiles and works with one 1.x version also does with every later 1.x
version,** if it uses what this manual and the headers describe.

It covers:

- every header in `src` except `petelib_os.h` and those ending in `internal.h`: functions,
  structs, constants and function tables
- the CMake package, the target `petelib`, `petelib_add_game`, `petelib_add_game_host` and
  the `PETELIB_` options in the [README](../README.md)
- **files:** a later 1.x version reads the saves and settings files of an earlier one

**Two sets of interfaces.** The function tables (`petelib_*_api.h`, `petelib_navigation.h`,
`petelib_core.h`, `petelib_plugin.h` and `petelib_game.h`) grow. The
[older functions](manual.md#the-older-functions) are frozen: they keep working in all of
1.x and get corrections, but nothing new. They may be removed in 2.0.

**Plugins as libraries.** A plugin built with one 1.x version loads in a host with the
same or a later 1.x version, if both use the same compiler, the same raylib version and
the same kind of build (debug or release). Building everything together is still the safer
way.

It does not cover:

- behavior that contradicts the documentation: that is an error, and gets corrected
- wording of messages and log lines, exact timing, and exact pictures or sound samples
- the size of structs that begin with `struct_size`, and code that depends on it
- headers ending in `internal.h`, `petelib_os.h`, `tests`, `tools`, and anything not
  documented

If a security problem can't be solved within these rules, safety comes first. The
changelog will say so clearly.

## How it is kept

`docs/interface-1.x.json` in petelib's repository records every promised declaration, and
the tests fail when one changes:

- Functions, constants and types can't change or disappear.
- A struct may only get new fields at the end, and only if it begins with `struct_size`.
- A function table that grows needs a higher minor version of its own.
- An enumeration may only get new entries at the end.

## Supported systems

| System | Supported |
|---|---|
| Windows 10 and 11, 64-bit and 32-bit, Visual Studio 2022 or later | Yes |
| Linux, 64-bit, GCC or Clang | Yes |
| macOS on Apple processors, Apple Clang | Yes |
| MinGW, macOS on Intel | May work; not tested regularly |
| Web, Android, consoles | Not supported in 1.0 |

petelib 1.0 is built and tested with raylib 6.2, which it downloads by default, and with
raylib 5.5. A minor version may move to a newer raylib or drop an old one; the changelog
will say so.

"Supported" means that every change is built and tested there, and that errors which only
happen there count as errors in petelib.

## Support

- **Only the newest 1.x version gets corrections.** Moving to it is safe because of the
  promise above.
- **Support is best effort.** There are no promised response times.
- **After 2.0,** 1.x gets no further corrections.
- **Security problems** go through [SECURITY.md](../SECURITY.md), not through public issues.

A separate written agreement may promise more. This document doesn't.
