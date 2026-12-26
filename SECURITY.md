# Security

## Report a problem

Please don't open a public issue. Report it privately on GitHub: open
[the Security page](https://github.com/provokingastorm/petelib/security) of the
repository and choose "Report a vulnerability".

Helpful to include: the petelib version (`PLIB_VERSION_TEXT`), your system, what happens,
and a file, packet or program that shows it.

Reports are handled as time allows, without promised response times. You will be named in
the changelog if you like.

## Which versions

Only the newest version gets corrections. See [the support policy](docs/compatibility.md#support).

## What petelib protects, and what it doesn't

**Files and packets may be hostile.** Damaged or crafted Aseprite files, saves, settings,
key bindings and packets must not crash a program or make it read or write outside its
memory. They are tested with random damage. A case that gets through is a security problem.

**These are not protected:**

- **Network traffic** has no encryption, no proof of who sent it, and no protection against
  floods. Use an established library for a public server.
- **Saves and settings** have a checksum against damage, not against cheating.
- **Plugins** are programs. Loading one gives it everything the game can do. Leave
  `PETELIB_HOT_RELOAD` off in games you ship.
- **Sound, picture and font files** other than Aseprite are read by raylib and its parts.
