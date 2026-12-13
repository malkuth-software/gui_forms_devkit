# The devkit harness

The harness everything a consumer downloads builds with: our apps (Plan
Paint, PlaySuite, SwiftEdit, Pocket Library, Explore), the devkit's own
Pocket Reference and programs, and outside developers' apps. It pins
released, green GUI.Forms builds within a major whose SDK and caches are
published (`../devkit.toml`, `harness/resolve_gui_forms.py`), and it never
rebuilds GUI.Forms behind a consumer's back (the build guard,
`harness/build_guard.py`).

template_harness stays the library tier's harness (stx, STXlib, gui_forms,
gui_forms_tests), with exact pins and strict, selective tests. It is not
merged here and does not depend on the devkit.

## Where it came from

A plain copy, no history, of template_harness's consumer-facing parts. The
internal layout is template_harness's (`harness/`, `templates/`,
`example_app/`, `projects/`, `bootstrap.sh`), so a later resync is a
path-for-path copy.

- Source: template_harness `fold/cache-bootstrap` 56821b3 (the bootstrap's
  runtime restore and `build_environment.py`, on #24 11652ba) merged with
  `claude/retained-mode-rules` c4a7594 (the retained-mode check, the
  reference control, the pointer-motion test and the template's "Building
  on GUI.Forms" section, on main b713da0). fold/cache-bootstrap 56821b3 has since landed on
  template_harness main; claude/retained-mode-rules c4a7594 has not, so the
  retained-mode check, the reference control and the pointer-motion test
  live only here for now. Resync when it lands.
- The one conflict copied, `example_app/gui_forms.lock`, took
  retained-mode-rules' side; the example and the app template have since
  moved to the prebuilt SDK (`devkit.toml`, `build.py`), so the source-SDK
  fetch (`fetch_sdk.py`, `ci_build.py`, `gui_forms.lock`) is gone.

- Resynced from template_harness `claude/pinned-lld` 676ceac0
  (2026-12-02): the lld rules and the pinned, patched macOS linker:
  `harness/cmake/llvm22.cmake`, `llvm22-lld-name.cmake`,
  `llvm22-check-linker.cmake`, `harness/pinned_lld.py`,
  `harness/toolchain.lock`, `harness/check_unwind_unique.py`,
  `harness/compiler_identity.py`, their tests and fixtures
  (`test_pinned_lld.py`, `test_check_unwind_unique.py`, `test_lld_name.py`,
  `test_compiler_identity.py`, `testdata/`) and `docs/patched-linker.md`,
  path for path. Brought to template_harness 649870b9 the same day, which
  pins the published `lld-22.1.8-gf1` (`ld64.lld --version`:
  `gf1 LLD 22.1.8`) in `toolchain.lock`.

- Resynced from template_harness 78172a2 (2026-12-02):
  `harness/windows_toolchain.py` and `test_windows_toolchain.py`, path for
  path: extraction makes each hard-linked file (MSYS2's clang.exe and
  clang++.exe) a file of its own, so clang.exe no longer runs as clang++
  once clang++ has loaded (the Windows floor's configure: C compiler
  unknown, then "LINKER_TYPE 'LLD' is unknown"). template_harness 1f6b445's
  other change (libclang-cpp22-dev in gui_forms.toml) is GUI.Forms' Linux
  exception-graph job only, so it is not copied.

- Resynced from template_harness 5bfc229 (2026-12-02):
  `harness/windows_toolchain.py`, `harness/restore_local.py` and their tests,
  path for path: every extraction, fresh or reused, is made ready
  (`ready_extraction`): programs in clang64/bin with more than one link
  separated, compiler-driver pairs checked to be separate files or refused,
  and the extraction version recorded in `.toolchain/<digest>/extraction.json`,
  so a toolchain an older harness extracted with hard links is repaired before
  use. The workflow step 5bfc229 adds to template_harness's bootstrap proof is
  not copied (the devkit has no bootstrap proof).
- Resynced from template_harness `claude/windows-arm64` 0f88393
  (2026-12-05, the windows-arm64 target): `harness/windows_toolchain.py`,
  `harness/restore_local.py` and `test_windows_toolchain.py` path for path,
  and the new `harness/windows_target.py`, `test_windows_target.py` and
  `windows_llvm_native.json` (the pinned native arm64 LLVM an arm64 host
  restores). The same change made by hand in the files that differ here:
  windows-arm64 among `bootstrap.py`, `devkit_build.py`, `project.py`,
  `resolve_gui_forms.py` and `build_environment.py`'s platforms, the host's
  platform from `windows_target.py`, and the Windows branches of
  `devkit_build.py`, `build_guard.py`, `build_environment.py` and
  `cmake/DevkitBuildGuard.cmake` taken by either Windows platform.

- Resynced from template_harness claude/macos-sdk-15 0a6ec94 and its
  follow-up (2026-12-05): the macOS 15 SDK pin (owner ruling, 2026-12-04),
  path for path: `harness/cmake/llvm22.cmake`, `llvm22-macos-sdk.cmake`,
  `harness/macos_sdk.py`, `build_macos_runtimes.py`, `compiler_identity.py`,
  `macos_runtime_manifest.py`, `test_macos_sdk.py`,
  `test_macos_runtime_manifest.py`, and the SDK check in
  `build_environment.py` (the devkit's copy keeps its own other changes).
  `cache_manifest.py` and `lockstep.py` are not in the devkit. The macOS CI
  jobs name Xcode 16.4 (`DEVELOPER_DIR`), whose SDK is 15.5.
- Resynced from template_harness 4c5dfd15c (2026-12-07, no MSYS2; owner,
  2026-12-06), so the devkit's compiler identity and Windows compiler are
  those of GUI.Forms' build cache. Path for path:
  `harness/windows_toolchain.py` and `windows_toolchain.json` (schema 2:
  LLVM 22.1.8's, CMake's, Ninja's and ccache's official release archives per
  host, sha256-pinned, extracted under `.toolchain/windows-<arch>-<digest>/`),
  `compiler_identity.py`, `restore_local.py`, `windows_target.py`,
  `toolchain.lock`, `harness/cmake/llvm22.cmake`, `llvm22-lld-name.cmake`,
  `llvm22-macos-sdk.cmake`, `docs/patched-linker.md`, their tests and the
  template's `test_project_names_{{app}}.py`; the new
  `.github/actions/windows-tools` at the repository root. Removed:
  `windows_llvm_native.json` and `windows_toolchain_release.json`. By hand
  in the files that differ here: `publish_cache.py` publishes no toolchain
  (`--no-toolchain` gone, with its callers), `build_environment.py` writes
  Git Bash's PATH without cygpath (`posix_path`), and `projects/gui_forms.toml`
  takes GUI.Forms' Linux packages (`clang-tidy-22`, `lld-22`,
  `libclang-cpp22-dev`) and `[bootstrap.windows-arm64]`. The devkit's
  Windows legs run on Git Bash (`shell: bash`) through `windows-tools`, on
  GUI.Forms' own-runtime toolchain options (`toolkit_configure.py
  toolchain`), and check every build with `own_runtime.py evidence`.

- The LLVM 23.1.7 pin (owner, 2026-12-06), made by hand here as in
  template_harness `claude/llvm-23`: the toolchain files lose their version
  (`harness/cmake/llvm.cmake`, `llvm-lld-name.cmake`,
  `llvm-check-linker.cmake`, `llvm-macos-sdk.cmake`), `toolchain.lock`
  copied path for path (`lld-23.1.7-gf1`, checksums pending publication; no
  runtime pinned), `windows_toolchain.json` and `windows_llvm_native.json`
  at 23.1.7, and every 22 package, path and release in the kept tools,
  tests and documents at 23. Linux takes template_harness's pinned release
  archive: `linux_llvm.py`, `test_linux_llvm.py`, the `[linux_llvm.*]`
  tables of `toolchain.lock` and `install_linux_ci_packages.sh` copied path
  for path, and no LLVM package in the project files' package tables.

## What is kept

| Kept | Why |
|---|---|
| `bootstrap.sh`, `bootstrap.ps1`, `harness/bootstrap.py` | sets up a consumer's workspace: toolchain, runtime, SDK and caches; the in-house notes and projects only with `--in-house`. `bootstrap.sh new-app` and `bootstrap.sh own-runtime` run the two local commands below |
| `harness/new_local_app.py`, `templates/consumer/` | new: `new-app NAME [DIR]`, an outsider's app from `templates/app/` without its in-house parts: `devkit.toml` (major and floor), the consumer check profile, the reference control, the interaction tests and the build guard; git init and a first commit, never a push |
| `harness/devkit_build.py` | new: resolve, fetch, runtime (the own runtime on Windows), build environment, configure with the build guard, build and test against the prebuilt SDK; an app's `build.py` runs it, and so does the devkit's bootstrap smoke build |
| `harness/own_runtime_local.py` | new: the Windows own runtime on a developer machine, as CI's `windows-own-runtime` action makes it (restored from the runtime asset, else built), printing its settings and `CMAKE_TOOLCHAIN_FILE` |
| `harness/restore_local.py` | restores the pinned Windows tools, the runtime and the caches on a developer machine |
| `harness/build_environment.py` | reproduces CI's build environment from the cache manifest, so restored caches hit |
| `harness/lock.py`, `.github/actions/harness-checkout/` | reads and bumps an app's `harness.lock`; the CI checkout of the pinned harness |
| `harness/project.py`, `projects/example_app.toml`, `projects/gui_forms.toml` | the project files bootstrap and restore read |
| `harness/linux_runtime_manifest.py`, `macos_runtime_manifest.py`, `windows_toolchain.py` and its JSON, `ci_reuse.py`, `harness/cmake/` | what restore and bootstrap import: runtime and toolchain records |
| `templates/`, `new_app.sh`, `new_app.ps1`, `harness/new_app.py` | the app template (with "Building on GUI.Forms" and the reference control) and the in-house tool that renders it and pushes the repositories |
| `example_app/` (with `build.py`, `devkit.toml`, `harness.toml`) | the reference app, built against the prebuilt SDK |
| `harness/check_retained_mode.py` | the retained-mode review every GUI.Forms app benefits from (consumer profile) |
| `templates/app/tests/interaction_tests.cpp`, `example_app/tests/` | the pointer-motion test: hover and drag cost no layout |
| `layout_audit/layout_audit.hpp` | new: the layout audit, a class test over an app's pages or views (header only): scrolling, hovering and resizing every page must run no layout whose inputs are unchanged (the window's `set_layout_audit` and `take_layout_runs`); Pocket Reference runs it (`pocket_reference/tests/layout_audit_tests.cpp`) |
| `harness/check_house_style.py`, `check_lifetime_rules.py` | opt-in, the strict profile (`harness/run_checks.py --profile strict`); our apps switch it on, outsiders may leave it off. The retained check also reuses the house-style lexer |
| `harness/resolve_gui_forms.py` | new: resolves `devkit.toml`'s pin to a published build, restores its `gui-forms-runtime-<platform>` asset when it has one, and unpacks its SDK at `.sdk/gui-forms-sdk` |
| `harness/build_guard.py`, `harness/cmake/DevkitBuildGuard.cmake` | new: stops a build that would not use the prebuilt SDK and restored cache ("likely misconfiguration preventing efficient incremental building"); a runtime to build is a warning only |
| `harness/build_macos_runtimes.py`, `build_linux_runtimes.py` | the fallback when no published runtime asset verifies: `restore_local.py runtime` builds one from source |
| `harness/devkit_cache.py` | new: the devkit's own compiler cache (pack, restore from the newest `gf-` pre-release) and the cache proof's computed expectation and verdicts (`.github/workflows/cache-proof.yml`) |
| `harness/publish_cache.py`, `prune_cache_releases.py`, `projects/gui_forms_devkit.toml` | the devkit publishes its own cache and packages per lockstep run (`--tag gf-<GUI.Forms sha>`, `--asset`) and keeps the five newest (`--tag-prefix gf-`); a consumer's CI can publish its cache the same way |
| `harness/prepare_build.py` | new: runs a project's `[bootstrap.<platform>]` prepare commands in CI and puts their settings in the build environment, as `bootstrap.py` does on a machine (GUI.Forms on Windows: the own runtime, reused from the restored runtime asset or built) |
| `harness/compiler_identity.py` | a consumer's own CI keys its caches on the compiler's identity, as ours does |
| `harness/ci_cache.py` | a consumer's own CI saves and restores its ccache the same way |
| `harness/install_linux_ci_packages.sh` | the Linux packages a consumer's CI runner needs to build against the SDK |
| `harness/audit_macos_minimum.py` | checks a consumer's macOS binaries against the deployment minimum before they ship |
| `harness/run_checks.py` | new: runs the checks of the consumer or strict profile |
| `harness/sync_house_style.py` | new: keeps `../HOUSE_STYLE.md` a verbatim copy of the notes repository's (`--check` reports drift; pull-request CI warns) |
| `docs/adopting.md`, `docs/new_app.md` | how an app adopts the harness and how new_app works (template_harness's guides; the devkit's own user guide is `../docs/`) |
| the tests of each kept tool (`harness/test_*.py`) | run with `python3 -B -m unittest discover -s harness/harness -p "test_*.py"` |

## What is dropped

| Dropped | Why |
|---|---|
| `check_std_rules`, `check_platform_headers`, code-integrity "no outside code" checks | they police our library's own boundaries, not an app's |
| own-runtime import evidence | a library-tier release proof; consumers link the SDK as published |
| `check_state_machines.py`, `clang_ast*`, `check_loop_branches.py`, `codemod_records.py`, `check_const_restrict.py`, `check_copies.py` | the state-machine gate and its AST tooling are the library tier's strict review |
| `checkpoint/`, `lockstep.py`, `change_selection.py`, `native_tests.py` | checkpoint and lockstep tooling for our repositories |
| `ci_build_steps.py`, `ci_promote.py`, `ci_tree_receipt.py`, `ci_sanitizer_seed.py`, `bootstrap_proof.py`, `cache_manifest.py` | the library tier's CI pipeline: validating, promoting and recording the published caches and runtime assets (`devkit_cache.py pack` writes the devkit's own manifest) |
| `claude/` plugins, `fransushi`, `.github/workflows/harness-*.yml` | our agent tooling and the library tier's reusable workflows |
| `projects/{books,games,swiftedit,plan-paint,file_manager}.toml` | each app's project file moves into its own repository |
| `docs/contract.md`, `docs/workflow.md`, `docs/ic_declarations.md`, `CHANGELOG.md` | template_harness's own contract and history |

## Open

- No shared macOS runtime-bundling helper. `llvm22.cmake` links the C++
  runtime statically when the runtime prefix holds the archives; a build
  against a prefix with dylibs only needs its bundle to carry them
  (`../docs/using-with-a-product.md`, "Run it on another Mac"). Plan Paint,
  SwiftEdit, PlaySuite, Pocket Library and Pocket Reference each carry a
  step of their own for that.
- `build.py` and `devkit_build.py` take no SDK directory; a build against a
  locally built SDK goes through CMake with `GUI_FORMS_DEVKIT_SDK`
  (`../docs/using-with-a-product.md`, "Build against an SDK you built").
- `templates/app/.github/workflows/ci.yml` and `new_app.py` still name
  template_harness as `{{harness_repository}}` and call its reusable
  workflows; they move to this harness once the devkit is published.
- Resynced from template_harness 4d387ed (2026-12-08, the merge of every
  outstanding local item: llvm-23 over the no-MSYS2 Windows tools). Path
  for path, where the devkit's llvm-23 resync met main's: the LLVM cmake
  files, `compiler_identity.py`, `windows_toolchain.{py,json}` (LLVM
  23.1.7's official archives), `windows_target.py`, `toolchain.lock`,
  `linux_llvm.py`, `pinned_toolchain.py`, `docs/patched-linker.md` and their
  tests. `windows_llvm_native.json` stays removed.
- Resynced from template_harness 97ef284 (main, 2026-12-10), path for path
  over the files this copy has: `linux_llvm.py` (the archive's shared
  runtimes reach the loader) with `test_linux_llvm.py`, and
  `test_restore_local.py` (b15affb: no pinned runtime where the test means
  none). `cmake/llvm.cmake` already matched 2ac0000; d1cfc29's plan-paint
  profile test is not in this copy.
