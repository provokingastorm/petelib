# Releasing a version

For the owner; not part of the package.

## While you work

`petelib_interface`, one of the tests, fails when a public declaration changes.

- **You broke something by accident:** put it back.
- **You added something:** raise the minor version of the table you added to, note it in
  the changelog, and run `python tools/check_interface.py --record`.
- **You have to break something:** that needs version 2.0. Usually a new function or
  struct beside the old one avoids it.

**When a struct with `struct_size` grows,** programs built earlier pass the old, smaller
size. The checks in petelib compare it with the current size, so change the check of that
struct to the size it had in 1.0, and treat the missing fields as 0. Add a test that
passes the old size.

`petelib_docs` fails when the manual shows old code. Run
`python tools/check_docs.py --update`.

## Make a release

1. Set the version in `src/petelib_version.h`: `PLIB_VERSION_TEXT` without a dash for a
   final version. Raise `minor` for additions, `patch` for corrections.
2. Write the date and the changes in `CHANGELOG.md`.
3. Commit, push, and wait until "All checks passed" is green. That is what makes the list
   of supported systems true.
4. For 1.0.0: finish [licensing.md](licensing.md) first.
5. Run the script. It checks the points above, tests a package the way a customer would use
   it, and writes a `.zip` with its checksum to `build/release`:

   ```sh
   python tools/make_release.py
   ```

6. Unpack the zip on another computer and follow the manual's first chapter.
7. Tag the commit with `v` and the version, for example `v1.0.0`, and publish the zip.

Keep the zip and the tag of every version: they are the only way to look into a crash
report from an old one.
