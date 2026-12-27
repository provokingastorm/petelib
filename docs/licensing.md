# Before you sell petelib

Notes for the owner, not part of the package. This isn't legal advice: a lawyer has to
write the licence and check the points below.

**Decided on 26 December 2026:** petelib 1.0 gets a commercial licence.

## Where it stands

| Question | Finding |
|---|---|
| Who wrote petelib | Every commit in the repository has the same author. Nobody else has to agree to a new licence. |
| Code from others | The decompression code, adapted from Mark Adler's puff, and `plib.archive`, based on the C++ library cereal. Both licences allow selling. Cereal's (BSD 3-Clause) also asks that its notice comes with every finished game: `petelib_add_game` copies `THIRD_PARTY_NOTICES.md`, which has it. |
| raylib and its parts | Not in petelib's package; CMake downloads them. All allow commercial use. Games must include their notices: `THIRD_PARTY_NOTICES.md`. |
| Test pictures | The Mercia sprites from Wargroove were never in the repository. The demo that uses them, `tests/aseprite_mercia_demo.c`, is not in the package. The sprites of Star Catcher were made for it. |
| petelib's licence today | MIT, in a public repository |

## What can't be undone

Everything published so far is under the MIT licence for good. Anyone who has a copy may
use, change and sell it, and pass it on. A new licence only covers versions published
after the change.

**So everything you push to the public repository before the change is also free for
everyone.** That includes the work for 1.0.

## Do this, in this order

1. **Stop publishing.** Make the repository private, or continue in a new private one,
   before you push the work for 1.0. Existing copies and forks stay public.
2. **Ask a lawyer for the licence.** Questions to bring:
   - Who may use one copy: a person, a team, a company?
   - May customers change the source, and share it inside their team? petelib is delivered
     as source, because hot reload and shipping need two different builds.
   - Finished games must be free to contain petelib without further payment. How is that
     worded?
   - Which warranty and liability rules can't be excluded where your customers live?
   - How do updates and 2.0 count: included or paid?
   - Parts of petelib were written with an AI assistant, and the commits say so. What does
     that mean for copyright in the countries where you sell?
   - Is the name "petelib" free to use as a trade name?
3. **Replace `LICENSE`** with the new text, and add a line about the older MIT versions.
4. **Say where security reports and support go.** Reports through GitHub only work while
   the repository is public. If it is private, put an address in `SECURITY.md`.
5. **Make the package** as described in [releasing.md](releasing.md). The script refuses a
   final version while `LICENSE` is still MIT.
