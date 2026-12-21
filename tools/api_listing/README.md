# The frozen API listing

`check.py` regenerates `api/listing.txt` from an installed prefix of the library and holds it to the
committed copy and, on a pull request, to the base branch.

```sh
python3 -B tools/api_listing/check.py --ux-prefix /path/to/installed/ux            # check
python3 -B tools/api_listing/check.py --ux-prefix /path/to/installed/ux --write    # rewrite after a change
```

What is listed, what the check allows and what it does not guard: [MIGRATION.md](../../MIGRATION.md#100-the-api-frozen-december-2026).
CI runs it in the job "Installed Dynamic QML Configurator (Linux)" over the installed gcc prefix.
