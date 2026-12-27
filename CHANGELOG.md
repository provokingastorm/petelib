# Changelog

What changed in each version, for people who use petelib. The version numbers follow
[the compatibility promise](docs/compatibility.md).

## 1.0.0-rc.1 (not released)

The first version with a promise: what works with 1.0 keeps working in every later 1.x.

### New

- **Plugins and hot reload:** change a game's code while it runs and keep its state.
  Failed builds are refused and the old one goes on. `petelib_add_game` in CMake builds a
  game this way, or as one program to ship.
- **Function tables** for every module, without raylib types, with result codes and memory
  from one place (`petelib_core.h`).
- **Modules:** jobs, sound mixer, background assets, saves, settings and crash reports.
- **Input:** one pad per player, changeable keys with names in any language, mouse and
  touch.
- **Navigation 2:** clear results, partial paths and no limit of 8,192 cells.
- **Tools:** a live view of behavior trees and a profiler, on screen or as a trace file.
- **Messages** between plugins, and panels of any size from Aseprite slices.
- **Characters:** paths with costs, crowds that walk around each other, and behavior trees
  in text files that load again while the game runs.
- **Record and replay** of input, and texts in several languages with plural forms.
- **Archives:** one function for each struct saves and loads it as binary, JSON or XML, with
  lists, pointers, versions and raylib's types. Files work with the C++ library cereal.
- **`find_package(petelib)`,** a [manual](docs/manual.md), and a complete example game.

### Corrected

- Damaged Aseprite files could read outside memory in 32-bit builds, or ask for terabytes.
- Packet readers and writers accepted counts that were too large or negative.
- Cooldowns of behavior trees drifted, and stopped, after some days.
- `plib_random_chance(1.0f)` could fail.
- An actor without a tree crashed.
- Sprite atlases could become taller than graphics cards allow.

### Moving from 0.1

petelib's own functions work as they did in 0.1. The older functions are now frozen: see
[the older functions](docs/manual.md#the-older-functions).

petelib now downloads raylib 6.2 instead of 5.5. A project that brings its own raylib keeps
it, and `-DPETELIB_RAYLIB_VERSION=5.5` downloads the old one. If your game moves to 6.2,
check these calls to raylib:

- `SetSoundPan` and `SetMusicPan` take -1 (left) to 1 (right). In 5.5 it was 1 (left) to 0
  (right). **The compiler can't warn you about this one.**
- `DrawCircleGradient` takes its centre as a `Vector2`.
- `DrawRectangleLines` and `DrawRectangleRoundedLinesEx` draw inside the rectangle, so
  outlines can move by a pixel.
- JPG, TGA, PSD, HDR and FLAC files are off unless you turn them on when building raylib.

raylib's own changelog lists the rest.

## 0.1.0 (December 2026)

The first versions, shared by the raylib remakes. Never published as a package.
