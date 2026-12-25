# The frozen API listing

`check.py` regenerates `api/listing.txt` from an installed prefix of the library and holds it to the
committed copy and, on a pull request, to the base branch.

```sh
python3 -B tools/api_listing/check.py --ux-prefix /path/to/installed/ux            # check
python3 -B tools/api_listing/check.py --ux-prefix /path/to/installed/ux --write    # rewrite after a change
```

What is listed, what the check allows and what it does not guard: [MIGRATION.md](../../MIGRATION.md#100-the-api-frozen-december-2026).
CI runs it in the job "Installed Dynamic QML Configurator (Linux)" over the installed gcc prefix.

## What may still change

Something new is best frozen after somebody has worked with it. Until then its lines are covered by
[`api/unfrozen.txt`](../../api/unfrozen.txt), and its comment in the source says "May still change.". What that means for a
program that uses it: [MIGRATION.md](../../MIGRATION.md#what-may-still-change).

`api/unfrozen.txt` has one pattern a line, held against whole lines of `api/listing.txt`: `*` is any text, `?` any
character (write `?` for a `[`). Lines that begin with `#` are comments; each group says why it is not frozen yet.

| In a pull request | The check |
|---|---|
| a line is removed or changed, and the base's `api/unfrozen.txt` covers it | allowed, and listed |
| a line is removed or changed, and the base's does not cover it, whatever this change's own file says | refused |
| a pattern covers a line that the base has and does not cover | refused: what is frozen cannot be thawed |
| a pattern is taken out: its lines are frozen from then on | allowed, always |
| a pattern covers no line at all | refused: a slip there would freeze a new name unseen |

What is refused needs a higher major version and an entry in `MIGRATION.md`, as any incompatible change does. The check
says how many lines may still change. [`tests/api_listing/run.py`](../../tests/api_listing/run.py) holds the rules; it needs
git and nothing built.
