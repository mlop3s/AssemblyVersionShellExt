# CLAUDE.md

Guidance for Claude Code (and other AI assistants) working in this repository. Read `README.md`
first for what the project does and how it is built.

This file is organised around Anthropic's **4-D AI Fluency framework**: **Delegation**,
**Description**, **Discernment** and **Diligence**. Each section says how the framework applies to
this codebase: what Claude may do on its own, how tasks should be described, how results are
checked, and who stays accountable.

## Project in one paragraph

Native C++ (C++20, MSVC v143, x64) in-process COM property handler for Explorer. It wraps the
built-in shell32 `.dll` property handler and adds `AssemblyVersionShellExt.AssemblyVersion`, read
directly from ECMA-335 metadata. Code runs **inside explorer.exe**: a crash, hang or leak here
takes down the user's desktop shell. Everything below follows from that.

| Path | Content |
|---|---|
| `src/ClrMetadataReader.*` | pure metadata reader, no COM, unit-testable |
| `src/PropertyHandler.*` | COM wrapper (`IPropertyStore`, `IPropertyStoreCapabilities`, `IInitializeWithFile`) |
| `src/Registration.*`, `src/dllmain.cpp` | class factory, `DllRegisterServer` / `DllUnregisterServer` |
| `src/Guids.h`, `src/AssemblyVersion.propdesc` | CLSID, PROPERTYKEY, property schema (must match) |
| `tests/` | test exe: built-in tests, `--dump`, `--handler` probe |
| `scripts/` | `compare.ps1` (reflection cross-check), dev `install.ps1` / `uninstall.ps1` |
| `installer/` | WiX v5 MSI (`SelfRegCost` calls the DLL's own registration) |
| `.github/workflows/` | `build.yml` (CI, reusable), `release.yml` (tag `v*.*.*` -> GitHub release) |

## 1. Delegation - what Claude does, what the human does

Decide up front who does each part of a task. Default split for this repo:

**Claude may do on its own**
- Read, change and refactor code under `src/`, `tests/`, `scripts/`, `installer/`, docs.
- Build (`msbuild ... /p:Platform=x64`), run the test exe, `compare.ps1`, the `--handler` probe,
  and `dotnet build installer`. None of these touch the system registry.
- Create local commits on a feature branch when asked.

**Claude proposes, the human decides and runs**
- Anything that changes the machine: `regsvr32`, `scripts/install.ps1` / `uninstall.ps1`,
  running the MSI, restarting Explorer. These change `HKLM` and the shell for the whole machine.
- Pushing, tagging (`git tag v*` triggers a public release), opening or merging pull requests,
  editing GitHub settings or secrets.
- Changing a published identifier (see Diligence), the license, or the supported platforms.

**Not delegated to AI at all**
- The decision to publish a release and the accountability for what ships in it.

If a task needs a step from the second list, finish everything else, then stop and hand over
the exact command.

## 2. Description - how to describe work (and how Claude restates it)

Good descriptions cover three things; when a request leaves one out, Claude asks or states its
assumption before coding:

- **Product** - the outcome, in observable terms. "Explorer shows X for file type Y in view Z",
  not "add support for Y".
- **Process** - constraints on how: native only (no CLR in Explorer), no new runtime
  dependencies, static CRT, x64, read-only file access, small reads (network shares), existing
  code style (4-space indent, `noexcept` on everything Explorer can call, no exceptions across
  COM boundaries, `Microsoft::WRL::ComPtr`).
- **Performance** - how Claude should work: state the plan for anything larger than a small fix,
  name the verification up front, keep changes minimal and on-topic, report results with
  evidence, and say plainly what was not verified.

Write the success criterion as something checkable, e.g. "`compare.ps1` over
`C:\Program Files\dotnet` reports 0 mismatches" or "the `--handler` probe still lists
`System.FileVersion`".

## 3. Discernment - how results are checked

AI output is checked, not trusted. For this repo that means:

- **Product discernment** (is the result right?)
  - `ClrMetadataReaderTests.exe` exits 0.
  - `scripts/compare.ps1` reports `mismatches=0` against `System.Reflection` over a broad set
    (`C:\Windows\Microsoft.NET`, `C:\Program Files\dotnet`, and a UNC folder when the change
    touches file I/O).
  - `--handler` probe on a managed and a native DLL: shell32 properties still present
    (delegation intact), our property present only for managed DLLs.
  - Metadata parsing changes are checked against ECMA-335 Partition II (sections 24.2.x and
    22.x), not from memory: cite the section in the PR.
- **Process discernment** (was it done soundly?) - every read is bounds-checked, nothing
  can throw across a COM boundary, refcounts balance, `Initialize` handles being called once,
  the inner handler is never our own CLSID (infinite recursion inside Explorer).
- **Performance discernment** (did the collaboration work?) - if Claude claims "done", the claim
  comes with the command output that proves it. A claim without evidence is treated as
  unverified. Push back on suggestions that add complexity without a stated need.

## 4. Diligence - responsibility for what ships

- **Safety of the host process.** This DLL runs in every user's Explorer. Prefer returning
  "no value" over any risky path. Never add blocking network calls, UI, logging to files,
  or global state that is not thread-safe (`ThreadingModel=Both`).
- **Reversibility.** Every registry change in `Register()` has a matching undo in
  `Unregister()`; uninstall must leave the machine as it was (previous handler and
  `FullDetails` restored, foreign changes preserved). Test both directions when touching
  `Registration.cpp`.
- **Stable identifiers - never change without a deliberate decision:** the CLSID
  `{AC2AC8B6-BCA6-4744-88A3-C5CE01F6E9F9}`, the property formatID
  `{4207AE6F-9D83-4AB1-8832-54945EDA0343}`/2 and name `AssemblyVersionShellExt.AssemblyVersion`,
  and the MSI `UpgradeCode` `{874CE504-FAA5-4DB3-B6DD-4144D3FFF9E8}`.
- **Transparency.** AI-assisted commits carry a `Co-Authored-By:` trailer naming the model.
  Do not present unverified behaviour as tested; the PR description lists what was run.
- **Public repository.** No secrets, internal host names, company paths or personal data in
  code, tests, scripts, docs or commit messages. Test data comes from files every Windows
  machine or GitHub runner has.
- **Third-party code.** Only add dependencies with a permissive license compatible with MIT,
  and name them in the README.

## Conventions

- Plain ASCII in source and docs; hyphens, no em/en dashes; no emojis.
- Commit subject in imperative mood, under 72 characters.
- Keep `README.md` in sync when behaviour, install steps or the registry footprint change.
