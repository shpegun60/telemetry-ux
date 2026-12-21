# Notes for coding agents

## Skills to load for each kind of work

Agents do not pick skills on their own. Every task brief names the skills its
work needs, as a line "Load these skills first: …", and the agent loads them
before its first edit. The `qt-development-skills` ones come from the Qt
plugin for Claude Code; `dataviz` is a separate skill.

| Skill | What it is for here | When |
|---|---|---|
| `qt-development-skills:qt-ui-design` | Designing and auditing windows: hierarchy, spacing, alignment, density, empty states, focus and selection | Every design and every design review. The spec says which of its checks drove which decision |
| `dataviz` | Charts: curve colours, axes, legends, readouts, readability | Every design of the Plot's look or interaction |
| `qt-development-skills:qt-qml` | QML practice: bindings, layouts, delegates, loaders | Every task that writes or changes QML, before the first QML edit |
| `qt-development-skills:qt-qml-profiler` | Finding where QML is slow | When something lags, such as the Plot while recording |
| `qt-development-skills:qt-cmake-project` | CMake for Qt targets and QML modules | When a task touches CMake |
| `qt-development-skills:qt-qml-test` | Writing Qt Quick tests | When a task needs new QML tests |
| `qt-development-skills:qt-qml-review`, `qt-development-skills:qt-cpp-review` | Review passes; each starts six subagents, so they are costly | Only as an occasional quality pass the owner asks for, never in a routine task |

Why: on 17 November 2026 the owner found windows that looked unstyled. The
designers had been told only that they *may* use `qt-ui-design`, and most of
the other skills had not been used at all.

## The API is frozen (1.0.0)

`api/listing.txt` lists the frozen surface (installed `.qmltypes` members, `qmldir`
type lines, root-level members of the public QML files, `web/*.d.ts`, installed
header paths). Rules:

- Removing or changing a listed line needs a higher major version in `VERSION`
  and an entry in `MIGRATION.md`, in the same pull request. Additions are
  compatible features (a minor version). Fixes (a patch version) do not touch
  the listing except to repair it.
- After touching a public type, regenerate with
  `python3 tools/api_listing/check.py --ux-prefix <installed prefix> --write`
  and commit the result. CI (the job "Installed Dynamic QML Configurator
  (Linux)") fails on a stale listing.
- The listing guards only part of the incompatible changes and nothing of
  behaviour; the regression suites hold behaviour and stay as important as
  before.
- Mark a QML type internal only if it is an implementation detail of the
  panels; a standalone universal component stays public. Remove nothing.
