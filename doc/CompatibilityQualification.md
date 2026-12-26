# Compatibility qualification

[`.github/workflows/ci.yml`](../.github/workflows/ci.yml) runs the current UX consumers, each job once for a pull
request's head and once for a pushed `main` commit, against the immutable SDK
commit recorded in [`.github/release-pair.json`](../.github/release-pair.json). The four SDK defaults must match that
canonical pair; the identity check rejects drift between them. These are current
consumer checks, not a claim that new UX APIs work with an older SDK. There is
one implementation of each consumer suite.

An explicit full SDK/UX pair supplied through `workflow_call` overrides the
normal SDK default for that run. The separately pinned `setup-apt` action is a
CI helper, not the SDK library installed by the consumers.

The jobs cover the Inspector, the Dynamic QML Configurator, browser providers/WebSocket, the
independently installed pure Qt view, the 15-minute page and, on Windows, the archive of a release. The Dynamic QML Configurator runs in two halves side by
side, g++ and the sanitizers, each with an SDK and a UX of its own; **Installed Dynamic QML Configurator (Linux)** needs
both. The aggregate
**Exact SDK + UX integration** fails if any job fails, is cancelled or is skipped, and the identity check refuses a job
that the aggregate does not wait for.

The `exact-release-pair` artifact records the selected inputs, not a success
claim. The aggregate check supplies the result; each consumer retains its own
actual command logs, installed package identities and qualification receipts.

Update `sdkRevision` and all four `ci.yml` SDK defaults together after reviewing
and testing a new joint delivery. A moving SDK `main` is never silently
substituted for a recorded commit. A successful old
compatibility profile alone does not qualify the selected release pair. The
aggregate check and the jobs' own names are the required checks of `main`: a job that is renamed there has to be renamed
in the branch protection too. A check that is skipped counts as passed on GitHub, so a job behind such a name never
waits for one that may fail, or runs `always()`.

The separate Windows portable producer and clean consumer in
[`.github/workflows/windows-portable.yml`](../.github/workflows/windows-portable.yml) are currently disabled while the Qt 6.12 Windows
kit is unavailable through the CI installer. The aggregate permits that one
explicit skip; its success does not qualify a Windows ZIP. When enabled, that
consumer installs no development dependencies and runs actual QML read/edit/TCP
journeys from the relocated ZIP. See
[the distribution contract](../packaging/windows/README.md).
