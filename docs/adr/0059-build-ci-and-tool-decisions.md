# Decisions behind the Build, CI, Release Scripts and Tools

Moved out of the code under [ADR-0041](0041-code-carries-no-comments.md). Related: [ADR-0024](0024-unsigned-inno-setup-installer-and-static-runtime-injector.md).

## Context and Decision
This record holds the non-obvious decisions behind the build, CI and release scripts, and the VDXR simulation layer. They used to be comments next to the code. Each entry names the symbol or the line its comment stood at, so that a search for the symbol finds it. The wording is the comment's own: "below", "above" and "this file" mean the file in the heading, and a bare ticket number (`#164`) is a number of the old issue tracker.

### `.github/workflows/build-and-test.yml`

- **`on:`**: The steps CI runs on every change and a release runs on a tag, defined once so the two cannot drift apart. Called by ci.yml and release.yml; it only reads the repository, whoever calls it.
- **`release_version`**: The release's name without the leading v (1.2.0, or 1.2.0-pre.2 for a pre-release), handed to scripts/package_release.ps1 so the assets are built under their published names and README.txt names the published Setup exe. Empty for CI, which then builds under the Companion Mod's four-part version (FS25_VR_v1.2.0.0.zip).
- **`checks`**: Runs the seven build-independent repository and script checks (`Reject proprietary files`, `Check pins`, `Check comments`, `Check the Virtual Hand rigs`, `Test the release tag check`, `Test the release checksums`, `Test the release notes`) in a dedicated parallel job (`name: Checks`, `timeout-minutes: 10`, no `needs:`) instead of gating on or waiting behind the C++ build and Inno Setup steps in `build-and-test`. Because `ci.yml` and `release.yml` both invoke `build-and-test.yml` as a reusable workflow, fast check failures surface promptly while `release.yml` still waits for both `checks` and `build-and-test` to succeed before creating a release.
- **`Check pins`**: Fails when a fetched dependency, an Action or the Inno Setup install is not pinned to fixed content; its own test proves, on scratch copies, that it can fail.
- **`Set up MSVC developer environment`**: The same script a local build runs (see "Building from source" in the README); under GitHub Actions it also exports the environment to the later steps. Done by a script of our own because ilammy/msvc-dev-cmd has no release off deprecated Node 20.
- **`Set up sccache` / `Cache compiled dependencies` / `Flush sccache`**: `sccache` caches compiled `.obj` files for the third-party dependencies (`openxr_loader`, `googletest`, `luau`, `minhook`) in `.sccache` (`SCCACHE_DIR`), capped at `SCCACHE_CACHE_SIZE: 1G`. The cache key includes `VCToolsVersion` and `WindowsSDKVersion` (exported to `GITHUB_ENV` by `scripts/enter_msvc_env.ps1`) alongside `CMakeLists.txt` and `CMakePresets.json`, because MSVC compiler and Windows SDK updates invalidate cached objects even when the dependency pins have not changed. After `Build (Injector DLL and tests)`, `sccache --show-stats` and `sccache --stop-server` flush the local cache directory cleanly before `actions/cache` saves it at job completion.
- **`Cache fetched dependencies`**: Fetched dependencies (OpenXR-SDK, GoogleTest, Luau, MinHook) live outside the build tree, in .deps (FETCHCONTENT_BASE_DIR in CMakePresets.json; change the two together), so they can be cached across runs. Only the sources and the FetchContent stamps are cached; the \*-build trees are rebuilt anyway. Keyed on CMakeLists.txt, where the pinned dependency commits are declared.
- **`Verify full inlining`**: The shipped configuration compiles with full inlining (/Ob2); fail if the cache says otherwise (e.g. CMake's default /Ob1 crept back in), or if the ci preset lost the warnings-as-errors option.
- **`Verify Injector imports`**: The Injector is built against the static C runtime; fail if the built version.dll imports VCRUNTIME140/MSVCP140/api-ms-win-crt-\* (players would need the VC++ redistributable), or version.dll (the game loads the Injector as its version.dll).
- **`Stage packaging inputs` / `injector-dll` / `packaging-inputs`**: `build-and-test` stages `build/CMakeCache.txt` and the four third-party license notices (`minhook-src/LICENSE.txt`, `luau-src/LICENSE.txt`, `luau-src/lua_LICENSE.txt`, `openxr-src/LICENSE`) into `build/packaging-inputs/deps/` and uploads them as `packaging-inputs` (`retention-days: 1`) alongside `injector-dll` (`build/version.dll`, `build/version.pdb`). Copying the notices out of `.deps/` avoids dot-prefixed paths that `actions/upload-artifact` v7 (`include-hidden-files: false` by default) would skip.
- **`Test`**: Runs CTest across parallel worker processes (`--parallel`) with per-test process isolation and `--timeout 120`. Every file-writing test and Injector DLL test uses its own RAII scratch directory so parallel workers never collide on shared files in `build/` or `%TEMP%`.
- **`Test (single process)`**: ctest runs each test in its own process; a single-process run catches state leaking between tests through process-wide state (the hook registries and InjectorRuntime::Instance()).
- **`package` / `Prepare packaging build metadata`**: Runs release packaging, symbols verification, `scripts/test_package_release.ps1`, and `scripts/test_installer.ps1` in a dedicated job (`name: Package and verify Installer`, `needs: build-and-test`, `timeout-minutes: 20`) instead of at the end of `build-and-test`. After downloading `injector-dll` to `build/` and `packaging-inputs` to `build/packaging-inputs/`, `Prepare packaging build metadata` copies `build/packaging-inputs/CMakeCache.txt` to `build/CMakeCache.txt` and rewrites `FETCHCONTENT_BASE_DIR:<TYPE>=...` to `<workspace-forward-slashes>/build/packaging-inputs/deps` (throwing if the entry is missing) so `scripts/package_release.ps1` and `scripts/test_package_release.ps1` find the staged license notices regardless of the `package` runner's workspace path. `release.yml`'s `download-artifact` (`merge-multiple: true`) still works unchanged because `Collect the assets for the release` only checks `FS25_VR_v*` files and none are present in `injector-dll` or `packaging-inputs`.
- **`Install Inno Setup`**: Build the Installer exactly as a release does (the zip bundle and the Setup exe from the same staged files), then drive it silently against a fake game folder. At a stated version, so a new Inno Setup release cannot change the Installer unnoticed; upgrade with --allow-downgrade also replaces a different version the runner image ships.
- **`Check the symbols zip`**: The release also carries the Injector's PDB as a symbols zip (so a crash dump from any release opens with symbols): it must exist, hold the PDB the linker wrote, and that PDB must belong to the Injector the bundle ships (same GUID and age). The packaging test then proves, in a scratch copy, that packaging fails without the PDB and that this check can fail.
- **`Test the release checksums`**: Like the tag check, a release is the only run that writes SHA256SUMS.txt, so scripts/test_write_release_checksums.ps1 runs on every change.
- **`Test the release notes`**: The draft body is written only on a tag, so scripts/test_write_release_notes.ps1 runs on every change, against scratch git repositories with their own tags.
- **`Test the release tag check`**: The release workflow runs scripts/check_release_tag.ps1 on a tag, which a CI run never has; its own test keeps that rule exercised on every change.

### `.github/workflows/ci.yml`

- **`concurrency:`**: Superseded PR pushes are cancelled; every push to main or beta keeps its own result.

### `.github/workflows/release.yml`

- **`on:`**: Pushing a version tag (v1.2.0, or v1.2.0-pre.1 for a pre-release) builds and tests exactly as CI does and then creates a DRAFT GitHub release holding the zip bundle, the Setup exe and the symbols zip. The workflow never publishes: read the draft, write the notes and publish it by hand.
- **`permissions:`**: The only write access to the repository in any workflow.
- **`Write SHA256SUMS.txt beside the assets`**: The Installer is unsigned (ADR-0024), so a player who meets SmartScreen's warning needs another way to check the download. Every release, pre-release or final, carries SHA256SUMS.txt, written after the assets are collected and over the files under their published names, so a hash can never describe a file that was renamed afterwards. The draft step uploads everything in assets, so the file lands beside the three assets. The format is under scripts\write_release_checksums.ps1.
- **`Write the draft release notes`**: The draft used to be created with empty notes, so every release started from a blank page and the checksums were only in the assets. The body is built by scripts\write_release_notes.ps1 from the SHA256SUMS.txt the previous step wrote (never recomputed here) and handed to gh with --notes-file, so it can be checked without a real tag. It still only creates a draft: the notes are a starting point the maintainer rewrites, and publishing stays a manual step.
- **`actions/checkout` with `fetch-depth: 0`**: The release job had no checkout because it only moved built files. The notes need the repository's history and tags to list the commits since the previous release, and the script itself lives in the repository. persist-credentials is off: gh authenticates with GH_TOKEN and nothing here pushes.
- **`Collect the assets for the release`**: Packaging was given the release name by build-and-test.yml, so the assets already carry the tag's full name without its v: FS25_VR_v1.2.0.zip for v1.2.0, FS25_VR_v1.2.0-pre.2.zip for v1.2.0-pre.2, so that beta downloads never overwrite each other and a bug report names the exact beta. This step only checks that all three exist and that nothing else named FS25_VR_v* was built.

### `.gitignore`

- **`/dataS/`**: Proprietary / third-party reference scripts (keep local copies only, never commit)
- **`.sccache/`**: Local `sccache` compilation cache directory used in CI (`SCCACHE_DIR`)

### `CMakeLists.txt`

- **`if(MSVC)`**: Shipped configuration: RelWithDebInfo with full inlining (/Ob2) and a PDB. CMake's MSVC default is /Ob1, which only inlines functions marked inline. Set before FetchContent so the statically linked dependencies (Luau, MinHook, OpenXR) match. CI and scripts/package_release.ps1 verify this value in CMakeCache.txt.
- **`if(MSVC)`**: Static MSVC runtime (/MT): the Injector must not import VCRUNTIME140.dll, MSVCP140.dll or the api-ms-win-crt-\* DLLs, so players need no VC++ redistributable. Set before FetchContent so the statically linked dependencies and the test executable use the same runtime as the Injector. CI verifies the built version.dll with scripts/check_injector_imports.ps1.
- **`FS25VR_DEP_COMPILER_LAUNCHER` / local `/Z7` shadowing around `FetchContent_MakeAvailable`**: `sccache` cannot cache MSVC compilations that emit a shared `.pdb` via `/Zi` (`mspdbsrv`), so immediately before fetching the third-party subdirectories (`OpenXR`, `googletest`, `luau`, `minhook`), local non-cache `CMAKE_CXX_FLAGS_RELWITHDEBINFO` and `CMAKE_C_FLAGS_RELWITHDEBINFO` are set to `"/Z7 /O2 /Ob2 /DNDEBUG"` (embedding debug info in `.obj` files, which the linker still folds into `version.pdb` and `fs25_vr_tests.pdb`) and `CMAKE_C_COMPILER_LAUNCHER` / `CMAKE_CXX_COMPILER_LAUNCHER` are set to `FS25VR_DEP_COMPILER_LAUNCHER` when non-empty. Immediately after `FetchContent_MakeAvailable(minhook)`, all four local variables are `unset()` so `CMakeCache.txt` retains `"/Zi /O2 /Ob2 /DNDEBUG"` for `scripts/check_build_config.ps1` and project targets (`fs25_vr_core`, `injector`, `fs25_vr_tests`, `fake_nvngx`, `stack_overflow_probe`) stay on `/Zi` with no launcher (avoiding any interference with project PCH or `/Zi` PDBs).
- **`set(DYNAMIC_LOADER OFF CACHE BOOL "Build static OpenXR loader" FORCE)`**: Every fetched dependency is pinned to a full commit hash with its readable version in a comment, so its sources cannot change under a moved tag; scripts/check_pins.ps1 enforces it. CMake can only shallow clone a branch or a tag, so these are full clones (CI caches them). To bump one, resolve the new tag with `gh api repos/<owner>/<repo>/commits/<tag> --jq .sha` and update both.
- **`if(MSVC)`**: As a static library the OpenXR loader sets its own MSVC_RUNTIME_LIBRARY to the dynamic CRT, which overrides CMAKE_MSVC_RUNTIME_LIBRARY above; set it back to the Injector's static runtime.
- **`set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)`**: GoogleTest must follow the static runtime chosen above (the test executable and the Injector agree).
- **`set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)` / `set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)`**: GoogleMock and GoogleTest install rules are unused; disabling them skips generating `gmock`/`gmock_main` and install targets.
- **`set_property(DIRECTORY "${<dep>_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL TRUE)`**: Excludes the fetched dependency subdirectories (`openxr_SOURCE_DIR`, `googletest_SOURCE_DIR`, `luau_SOURCE_DIR`, `minhook_SOURCE_DIR`) from the default `all` target so a plain `cmake --build build` builds only the third-party libraries actually linked by `fs25_vr_core`, `injector`, and `fs25_vr_tests` (`openxr_loader`, `minhook`, `Luau.VM`, `Luau.Compiler`, `Luau.Ast`, `Luau.Common`, `gtest`, `gtest_main`) and skips unused targets such as `Luau.Analysis`, `Luau.CodeGen`, `Luau.Config`, `Luau.EqSat`, `Luau.CLI.lib`, and `isocline`. Using the `EXCLUDE_FROM_ALL` directory property instead of the `FetchContent_Declare(... EXCLUDE_FROM_ALL)` keyword keeps `cmake_minimum_required(VERSION 3.20)` intact (`FetchContent_Declare` only gained `EXCLUDE_FROM_ALL` in CMake 3.28).
- **`set(FS25VR_LUAU_TAG 0.662)`**: Must match the Luau FS25 embeds; bumping it also means updating the host fingerprint (ADR-0002 amendment) and GIT_TAG below to the commit this tag names. FS25VR_LUAU_TAG reaches the test that compares it with kExpectedLuauVersion.
- **`set(FS25VR_MODDESC "${CMAKE_CURRENT_SOURCE_DIR}/mods/FS25_VRCompanion/modDesc...`**: Version resource of the Injector: "FS25 VR" product identity (the Installer uses it to tell our version.dll from a foreign one, and an earlier dxgi.dll of ours) and the Companion Mod's version from modDesc.xml.
- **`target_compile_definitions(fs25_vr_core PUBLIC FS25VR_VERSION="${FS25VR_VERSI...`**: The same number reaches the core library (src/core/injector_version.h), which the Injector and the tests share: VRBridge reports it and the Injector's first log line names it.
- **`option(FS25VR_WARNINGS_AS_ERRORS "Treat compiler warnings in the project's ow...`**: Warnings as errors for the project's own targets only (never the fetched dependencies, which share the /W4 above but are not ours to fix). Off by default so a newer compiler cannot block a local build; CI turns it on and scripts/check_build_config.ps1 -RequireWarningsAsErrors verifies it.
- **`set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/Zi /DNDEBUG")`**: Directory-scoped (non-cache) override placed after `FetchContent_MakeAvailable(minhook)` so `CMakeCache.txt` keeps `/Zi /O2 /Ob2 /DNDEBUG` (checked by `scripts/check_build_config.ps1` and `scripts/package_release.ps1`) and the fetched dependencies keep `/O2 /Ob2`, while `fs25_vr_core`, `injector`, `fake_nvngx`, and `stack_overflow_probe` receive `PRIVATE` `/O2 /Ob2` and `fs25_vr_tests` receives `PRIVATE` `/O1` under `RelWithDebInfo`. Stripping `/O2 /Ob2` from the directory variable prevents MSVC `D9025` (`overriding '/O2' with '/O1'`) under `/W4 /WX`, and `/O1` avoids the `C4702` unreachable-code warnings that `/Ob0` triggers after `luaL_error` in `tests/luau_test_runner.cpp`.
- **`target_compile_definitions(fs25_vr_tests PRIVATE XR_USE_PLATFORM_WIN32 ...`**: Defined on `fs25_vr_tests` so `<openxr/openxr_platform.h>` in the precompiled header exposes Win32 OpenXR declarations (`src/openxr/openxr_dispatch.h` defines it before including `<openxr/openxr_platform.h>`, which the PCH otherwise includes first).
- **`target_precompile_headers(fs25_vr_tests PRIVATE ...)`**: Precompiles the shared Windows/D3D12/DXGI/OpenXR/WRL, GoogleTest, STL, Luau (`<lua.h>`, `<lualib.h>`, `<luacode.h>` use angle brackets because quoted names are resolved by CMake relative to `${CMAKE_CURRENT_SOURCE_DIR}`), and shared Companion Mod harness headers (`"tests/luau_test_runner.h"`, `"tests/companion_mod_stubs.h"`) across the 152 test translation units. Neither harness header pulls in `src/` headers. Test support headers (`tests/*_test_support.h`) are excluded because seven `.cpp` files define `*_PRE_FRAME_EXTRA_LUA` before including them, and repo headers under `src/` are excluded so editing core headers does not invalidate the PCH.

### `tools/vdxr_sim_layer/harness.cpp`

- **the file**:

  ```text
  Imitates the game's startup with an FS25 VR Injector, then calls CreateDXGIFactory1 on a worker thread, as the game's
  first factory call. With the VDXR simulation layer enabled, the OpenXR runtime calls CreateDXGIFactory1 again from inside
  xrGetSystem while the Injector is still starting VR.

    harness <Injector version.dll> [dxgi-first | dxgi-later]
      The Injector from 1.2 (ADR-0038). It hooks CreateDXGIFactory/1/2 in the system's dxgi.dll, and the harness calls the
      system's export, as the game does.
      dxgi-first (default): the system's dxgi.dll is loaded before version.dll, as when the game imports it directly. The
                            Injector hooks it at startup.
      dxgi-later:           version.dll first, then the system's dxgi.dll, as when ReShade's dxgi.dll loads it on the
                            game's first call. The Injector hooks it from its DLL load notification.
    harness <proxy dxgi.dll>
      An Injector up to 1.1.9, the game's dxgi.dll: the harness calls the proxy's own CreateDXGIFactory1 export.

  Exit code 0 = startup completed, 2 = still blocked after 20 s (deadlock), 3 = the Injector did not hook the system's
  CreateDXGIFactory1, 1 = bad arguments or a load failure.
  ```

- **`ReadFileBytesAtRva`**: The first bytes at `rva` in the system dxgi.dll file on disk, through its section table. (LoadLibraryEx as a data file or image resource hands back the loaded module, hooked, when it is already loaded.)

### `tools/vdxr_sim_layer/vdxr_sim_layer.cpp`

- **the file**: Test-only OpenXR API layer that imitates VDXR's xrGetSystem: it creates a DXGI factory through its static dxgi.dll import before passing the call on to the real runtime. Loaded into the game, that call re-enters the FS25 VR Injector's CreateDXGIFactory1 hook (up to 1.1.9: the dxgi.dll proxy) while it is still starting VR, the same path that deadlocked under VDXR.
- **`Log`**: Each line is flushed, so a hang inside CreateDXGIFactory1 still shows the "calling" line. The log is appended to and shared, so every process that loads the layer keeps its lines.

### `scripts/check_build_config.ps1`

- **the file**: Verifies that a CMake build tree uses the shipped configuration: RelWithDebInfo with full inlining (/Ob2) and debug info (/Zi). With -RequireWarningsAsErrors it also requires the FS25VR_WARNINGS_AS_ERRORS option to be on (the ci preset sets it, so a CI configure that loses the option cannot go unnoticed).

### `scripts/check_injector_imports.ps1`

- **the file**: Verifies that the built Injector does not import the Microsoft C/C++ runtime DLLs (VCRUNTIME140\*.dll, MSVCP140\*.dll, CONCRT140.dll, api-ms-win-crt-\*.dll), i.e. that it is built against the static runtime and needs no VC++ redistributable on the player's machine, and that it does not import version.dll: the game loads the Injector as its version.dll (ADR-0038), so that import would bind to the Injector itself. It does not import dbghelp.dll either: the crash reporter loads the system's dbghelp.dll by its full path at the first DXGI factory call, and an import would load it (or a dbghelp.dll next to the game's exe) from the loader, at process start, before the Injector ran a line. Reads the PE import tables (regular and delay-load) directly, so it needs no Visual Studio tools and checks the built artifact rather than a CMake flag.

### `scripts/check_pins.ps1`

- **the file**: Fails when anything the build fetches or CI runs is not pinned to fixed content (spec #280):

  - every FetchContent_Declare in a CMakeLists.txt or \*.cmake file fetches either GIT_TAG \<full 40-hex commit hash> or a URL with a URL_HASH, with the readable version in a comment beside it (GIT_TAG c2e7...e998c # 0.662). A hash does not work with GIT_SHALLOW (CMake can only shallow clone a branch or tag), so pinned git dependencies are cloned in full;
    - every Action a workflow uses (other than a local ./ one) is owner/repo@\<full commit SHA> with its version in a comment (uses: actions/checkout@3d3c...0b1 # v7);
    - the workflows install Inno Setup with choco at a stated --version.

  Each problem is reported with its file and line. scripts\test_check_pins.ps1 is this script's own check.

- **`Write-Host "Not pinned:"`**: One line per problem on stdout, so no console width wraps a file name or a reference.

### `scripts/check_proprietary.ps1`

- **the file**: Fails if proprietary GIANTS scripts or third-party mod files are tracked. Checks tracked files only, so local ignored copies under dataS/ or reference/ are fine.
- **`$problems`, the `git grep` for file headers**: Headers of the removed files. This script is excluded so its own patterns don't match.

### `scripts/check_release_symbols.ps1`

- **the file**: Verifies that release packaging produced the symbols zip (FS25_VR_v\<version>_Symbols.zip) and that it holds version.pdb, byte for byte the PDB the linker wrote for the Injector, and that this PDB belongs to the Injector the bundle ships (the GUID and age in the DLL's debug directory are the PDB's own). Run it after scripts\package_release.ps1; CI does, and so does scripts\test_package_release.ps1.

### `scripts/check_release_tag.ps1`

- **the file**:

  ```text
  Verifies that a release tag names the Companion Mod's version, and says what the release workflow
  needs to know about it. A release is named by its tag: v1.2.0, or v1.2.0-pre.1 for a pre-release
  (any suffix after the version). Its assets are named after the tag without the v, suffix included
  (FS25_VR_v1.2.0-pre.2.zip for v1.2.0-pre.2, FS25_VR_v1.2.0.zip for v1.2.0). The tag's version must equal
  the Companion Mod's four-part version (modDesc.xml, for example 1.2.0.0) with the last ".0" dropped:
  v1.2.0 for 1.2.0.0. A mod version that does not end in ".0" has no release name on that rule and
  cannot be released.

  When GITHUB_OUTPUT is set (GitHub Actions), writes these outputs for later steps, and only once every
  check has passed:
    release_version  the tag without the leading v, suffix included (1.2.0-pre.2): the asset names
    prerelease   true when the tag has a suffix, else false
  scripts\test_check_release_tag.ps1 is this script's own check.
  ```

### `scripts/deploy.ps1`

- **`$oldInjector`**: An Injector from before ADR-0038 was the game's dxgi.dll. With it still there, the new one stays inactive, so remove it, and put back a dxgi.dll the Installer moved aside for it (ReShade, for one).
- **`$companionDir`**: 2. Package Companion Mod with tar.exe (preserving POSIX forward slashes)
- **`-DocumentsDir`**: The Documents folder that holds My Games\FarmingSimulator2025, by default the current user's Documents known folder (so OneDrive redirection is followed). scripts\test_package_release.ps1 passes a scratch folder, so a test run never touches the real mods folder.
- **`Get-ModsDirectory`**: The folder the Companion Mod goes to: the active modsDirectoryOverride of gameSettings.xml, else the default mods folder. It mirrors the Installer's GetModsDirOverride (ADR-0058), so a deployed mod lands where the game reads it. An override that is inactive or has no directory is ignored, and so is a gameSettings.xml that cannot be read (with a warning). The file is loaded with XmlDocument.Load, as the Installer loads it through MSXML: Get-Content -Raw decodes a UTF-8 file without a byte order mark as ANSI in Windows PowerShell 5.1, which garbles a non-ASCII override path and deploys to a folder that does not exist.
- **`if ($directory.Length -gt 3) { $directory = $directory.TrimEnd("\") }`**: A trailing backslash is dropped from the override, except on a drive root (D:\), where it is part of the path.
- **`if (-not (Test-Path -LiteralPath $myGamesDir -PathType Container)) {`**: Deploy refuses, before it copies anything, when the game folder or its x64 folder is missing, and when the FS25 user folder (My Games\FarmingSimulator2025) does not exist: it is created by starting the game once, and creating it here would hide a wrong -DocumentsDir. A missing mods folder, on the other hand, is created: a fresh game has none yet and an override can name a new folder.
- **`Invoke-NativeCommand` / `Assert-TarSucceeded` (`scripts/tar_archive.ps1`)**: A tar that fails leaves a partial archive. `deploy.ps1` dot-sources `scripts/tar_archive.ps1`, wraps `tar.exe -a -cf` in `Invoke-NativeCommand` (which temporarily sets `$ErrorActionPreference = "Continue"` so native stderr does not abort before checking `$LASTEXITCODE` and file existence, including inside an in-process runspace or redirected host), and checks `Assert-TarSucceeded`. Keeping `tar.exe -a -cf` inline inside `Invoke-NativeCommand { ... }` preserves `CompanionModTest.EveryScriptThatZipsTheModShipsTheVirtualHandModelItsShapesAndItsAttribution` in `tests/test_companion_mod.cpp`. The zip is deleted so the game never loads half a Companion Mod. This also removes a Companion Mod zip deployed earlier, since tar writes to the same path. The failure then stops the script with tar's exit code.

### `scripts/enter_msvc_env.ps1`

- **the file**: Enters the MSVC x64 developer environment: finds the newest Visual Studio (or Build Tools) with the x64 C++ tools, runs its vcvars64.bat and copies every environment variable it sets or changes into this process, so cl, link and the Windows SDK are found by the commands that follow in the same PowerShell. Under GitHub Actions it also writes them to $env:GITHUB_ENV, so the job's later steps get them too. Usage: scripts\enter_msvc_env.ps1 (then cmake --preset local, ...)
- **`if ($env:VSCMD_ARG_TGT_ARCH -eq "x64" -and (Get-Command cl.exe -ErrorAction S...`**: Already in it (a second run, or a Developer PowerShell): nothing to do, and PATH does not grow again.
- **`$env:PATH += ";$installer"`**: vcvars64.bat runs vswhere itself, so its folder goes on PATH first.

### `scripts/package_release.ps1`

- **`& (Join-Path $PSScriptRoot "check_build_config.ps1") (Join-Path $repoRoot "bu...`**: Only ship the optimised configuration (RelWithDebInfo, /Ob2).
- **`if (-not (Test-Path $builtPdb)) {`**: Every release carries the Injector's symbols (the symbols zip), so a crash dump from it can be read. The next build overwrites the PDB, so a release cannot be symbolised afterwards: refuse to package without it, before anything in build\release is touched.
- **`. (Join-Path $PSScriptRoot "symbols_identity.ps1")`**: A PDB left over from another build would be zipped as this release's symbols and open none of its crash dumps: it must carry the GUID and age the linker stamped into this version.dll.
- **`$ReleaseVersion`, `$publishedVersion`, `$assetVersion`**: The release workflow tells packaging the release name (1.2.0, or 1.2.0-pre.2 with its suffix, no leading v) instead of packaging working it out from modDesc: only the tag knows the suffix. Then the zip bundle, the staging folder, the symbols zip and the Setup exe are all named FS25_VR_v<release name>, and README.txt names that Setup exe. Without it (a local run, CI) the files keep the four-part version (FS25_VR_v1.2.0.0.zip) and README.txt names the Setup exe by modDesc's three-part version (1.2.0.0 is released as 1.2.0). A release name whose version is not modDesc's, or that is not MAJOR.MINOR.PATCH with an optional suffix, stops packaging before anything in build\release is touched. The Installer's own version stays modDesc's: the Inno Setup script takes the file name from /DAssetVersion. The naming rule is recorded under scripts\check_release_tag.ps1.
- **`Invoke-NativeCommand` / `Assert-TarSucceeded` (`scripts/tar_archive.ps1`)**: `package_release.ps1` dot-sources `scripts/tar_archive.ps1` so every `tar.exe -a -cf` call and the `ISCC.exe` call run inside `Invoke-NativeCommand`, and every `tar.exe` call is followed by `Assert-TarSucceeded`. `Invoke-NativeCommand` temporarily sets `$ErrorActionPreference = "Continue"` so native stderr does not abort the script before checking `$LASTEXITCODE` (including when invoked inside an in-process runspace or redirected host); a non-zero exit code, or no zip afterwards, deletes the zip and stops packaging, so a failed run leaves no partial archive in `build\release` for the symbols check or the Installer to pick up. Keeping `tar.exe -a -cf` inline inside `Invoke-NativeCommand { ... }` preserves `CompanionModTest`'s packaging script assertions in `tests/test_companion_mod.cpp`.
- **`$depsDir`**: version.dll statically links these dependencies; their licenses require shipping the notices. Fetched sources live wherever the build was configured to put them (the CMake presets put them in .deps).
- **`$modelAttribution`**: The Virtual Hand model is CC BY: its attribution also travels with the bundle, not only inside the mod zip.
- **`Copy-Item $licensePath "$bundleDir\LICENSE" -Force`**: GPL-3.0: every distributed copy (the bundle and the standalone mod zip) carries the license.
- **`$symbolsZip`**: Symbols zip: the PDB the linker wrote for the staged Injector, published next to the zip bundle and the Setup exe so a crash dump from this release opens with full symbols. It is a file, not a second FS25_VR_v\* folder: scripts\test_installer.ps1 takes the one such folder in build\release as its staging dir.
- **`$iscc`**: Build the Installer from the same staged bundle folder, so it carries the identical binaries, LICENSE and THIRD_PARTY_NOTICES as the zip bundle. Inno Setup's compiler is not on PATH by default.

### `scripts/symbols_identity.ps1`

- **the file**: Helpers for telling whether a PDB belongs to a DLL: the linker stamps both with the same GUID and age. The DLL holds them in the CodeView record (RSDS) of its debug directory, the PDB in the PDB info stream (stream 1) of its MSF container. Dot-source this file; it needs nothing but .NET. Used by package_release.ps1 and check_release_symbols.ps1, so a release cannot carry symbols that do not open the Injector it ships.

  Only the MSF 7.00 container that MSVC's linker writes is understood. Any other file is an error that says so, never a pass.

- **`Get-PdbIdentity`, `$directoryBlockCount`**: The directory lists, for every stream, its size and the blocks it lives in. The block map lists the directory's own blocks.
- **`Get-PdbIdentity`, `$skipBlocks`**: Stream 0 (the old directory) is skipped to reach the block list of stream 1; an empty one is 0xFFFFFFFF.

### `scripts/tar_archive.ps1`

- **the file**: Shared helper dot-sourced by `scripts/deploy.ps1` and `scripts/package_release.ps1` providing `Invoke-NativeCommand` (temporarily sets `$ErrorActionPreference = "Continue"` around a native command scriptblock and restores it in `finally`) and `Assert-TarSucceeded` (deletes any partial `$ZipPath` and calls `Write-Error` if `$LASTEXITCODE -ne 0` or the archive was not created).

### `scripts/test_check_pins.ps1`

- **the file**: Runs scripts\check_pins.ps1 against the repository and against scratch copies of its CMakeLists.txt and workflows with one pin broken, and inspects its exit code and message. Needs no build. Fails (non-zero exit) if any assertion fails. No Pester.

  Extending: add a Test-Case at the bottom. New-ScratchRepo copies what the check reads; Edit-File breaks one pin in the copy; Invoke-PinCheck runs the script via the shared in-process harness (`scripts/test_harness.ps1`).

- **`Edit-File`**: Replaces the first match of a regex in a scratch file; throws when it does not match, so a case cannot pass because the repository changed shape under it.

### `scripts/test_harness.ps1`

- **the file**: Shared in-process PowerShell test harness (`Initialize-TestSuite`, `Test-Case`, `Complete-TestSuite`, `Invoke-ScriptInProcess`) dot-sourced by the `scripts/test_*.ps1` suites so each test case does not pay a `Start-Process` PowerShell startup cost. Compatible with both Windows PowerShell 5.1 and PowerShell 7.
- **`Invoke-ScriptInProcess`**: Creates a fresh `[InitialSessionState]::CreateDefault2()` runspace per invocation and sets its location via `$runspace.SessionStateProxy.Path.SetLocation(...)` so scripts never share global/script variables, `$ErrorActionPreference`, or working directory state across runs.
- **Process state isolation (`$savedEnv`, `$savedCurrentDir`, `$savedOutputEncoding`)**: Snapshots all process environment variables (case-insensitively on Windows), `[Environment]::CurrentDirectory`, and `[Console]::OutputEncoding` before applying `-Environment`, and restores all of them in `finally` (guarding `[Console]::OutputEncoding` with `try { ... } catch {}` when no console handle is attached) so a script that mutates environment variables, directory, or console encoding cannot leak into subsequent tests.
- **Exit code and `$__scriptOk` / `LASTEXITCODE`**: Resets `$global:LASTEXITCODE = 0`, invokes `& $__scriptPath` (splatting `-Parameters` when non-empty), and captures `$__scriptOk = $?`. If `$ps.Invoke()` throws, `ExitCode` is `1` and `MethodInvocationException.InnerException` is unwrapped for the message; otherwise `-not $__scriptOk` maps to non-zero `LASTEXITCODE` (or `1`), while `$__scriptOk` maps to `0` so scripts that handle a failing native command (such as `git describe` or `cmd`) do not appear to fail.
- **Stream capture**: Collects pipeline output records, `$ps.Streams.Information` (`Write-Host`), `$ps.Streams.Warning`, `$ps.Streams.Error`, and any unwrapped `$thrownMessage` (when not already present) into a single `` "`n" ``-joined `Output` string.

### `scripts/write_release_checksums.ps1`

- **the file**:

  ```text
  Writes SHA256SUMS.txt into a folder of release assets, for a player who wants to check an unsigned
  download (ADR-0024) with sha256sum -c or by comparing Get-FileHash output. -ReleaseVersion is the
  release name without the leading v (1.2.0, or 1.2.0-pre.2). The file has exactly one line for each of
  the three shipped assets, in this order, and nothing else in the folder is listed:
    <hash>  FS25_VR_v<release version>.zip
    <hash>  FS25_VR_v<release version>_Setup.exe
    <hash>  FS25_VR_v<release version>_Symbols.zip
  The hash is the lowercase SHA-256 of the file in the folder, then two spaces, then the file name as
  published (no path): the form sha256sum -c reads from the folder holding the assets. LF line endings,
  UTF-8 without a byte order mark. An earlier SHA256SUMS.txt is replaced. A missing asset stops the
  script before anything is written, so a release cannot go out with a list that leaves a file out.
  release.yml runs it on assets\; a release attached by hand runs it on build\release after
  package_release.ps1 -ReleaseVersion. scripts\test_write_release_checksums.ps1 is its own check.
  ```

- **`Get-FileHash`**: The hashes are computed here, after the final names exist, and not in package_release.ps1: packaging builds the files in one job and the release collects them in another, so only this step sees the files that are uploaded.

### `scripts/write_release_notes.ps1`

- **the file**:

  ```text
  Writes the Markdown body of the draft GitHub release to -OutFile, for -Tag (v1.2.0, v1.2.0-pre.2), from
  the SHA256SUMS.txt named by -ChecksumsFile, in the git repository -Repository (the repo root by
  default; it needs the tag and the history behind it). Three parts, in this order:
    a reminder that the text is a draft to rewrite and a pointer at docs/installer-release-checklist.md;
    the checksums: one line on how to verify a download, then SHA256SUMS.txt verbatim in a fenced block;
    the commits since the previous release tag, one "- <subject> (<short hash>)" line each.
  The previous tag is the nearest release tag (v<number>.<number>.<number>, any suffix) behind the tag's
  own commit. A pre-release compares with the nearest of any kind; a final release skips pre-release
  tags, so its notes cover everything since the last final release, betas included. A tag with no
  earlier release tag (the very first, or the first final release when only pre-releases came before)
  lists every commit up to it and says it is the first release. LF line endings, UTF-8 without a byte
  order mark. A missing or empty checksums file, a missing tag or a tag that is not a version stops the
  script before anything is written. release.yml runs it before creating the draft and passes the file
  with --notes-file. scripts\test_write_release_notes.ps1 is its own check.
  ```

- **`git describe`**: Nearest tag behind the tag's own commit (`<tag>^`, so a tag never compares with itself) instead of version sorting: the question is what changed since the last release in this history, and a tag cut on another branch is not part of it. The previous tag is therefore found by ancestry (`git describe` on `<tag>^`), not by the latest tag in the repository: a final tag cut on a branch that lacks the last final tag (a hotfix branch off an older release, or beta before main has merged the last final) lists everything since the nearest final tag it does contain, which can be an older one, or every commit and the "first release" line when it contains none. The commit list is a draft to be rewritten (the notes say so), so the release manager checks that range. Tags that are not release tags (nightly, latest-build) are not matched.
- **`$sums`**: Read and embedded as it is. The hashes are computed once, in write_release_checksums.ps1, so the notes cannot disagree with the asset.

### `scripts/test_check_release_tag.ps1`

- **the file**: Runs scripts\check_release_tag.ps1 against scratch modDesc files and inspects its exit code, its message and the outputs it hands to the release workflow (the file named by GITHUB_OUTPUT). Needs no build. Fails (non-zero exit) if any assertion fails. No Pester.

  Extending: add a Test-Case at the bottom. Invoke-TagCheck runs the script via the shared in-process harness (`scripts/test_harness.ps1`).

- **`Assert-Rejected`, `if ($result.Outputs.Count -ne 0) { throw "a failed check must write no output...`**: The workflow must not go on to build from anything a failed check left behind.

### `scripts/test_write_release_checksums.ps1`

- **the file**: Runs scripts\write_release_checksums.ps1 against scratch folders of fake assets for a pre-release and a final release, and checks each line's hash against Get-FileHash, each name against the published asset name, and that exactly the three assets are listed. Needs no build. Fails (non-zero exit) if any assertion fails. No Pester.

- **`$abcSha256`**: A published SHA-256 value for the bytes abc, so one hash is checked against a literal and not only against another computation of the same hash.

### `scripts/test_write_release_notes.ps1`

- **the file**: Runs scripts\write_release_notes.ps1 against scratch git repositories whose commits and tags are built in the test, and checks the commit list (exactly the commits since the right previous tag, for a pre-release, a final release, annotated tags, non-release tags, a first tag), the fenced checksum block against the SHA256SUMS.txt it was given, the checklist reminder and the failures that must write nothing. Needs no build, only git. Fails (non-zero exit) if any assertion fails. No Pester.

  Extending: add a Test-Case at the bottom. New-History takes commit subjects and `tag <name>` / `atag <name>` steps in order; Invoke-Notes runs the script via the shared in-process harness (`scripts/test_harness.ps1`).

### `scripts/test_package_release.ps1`

- **the file**: Runs scripts\package_release.ps1 and scripts\deploy.ps1 against a scratch copy of the repo and inspects what they leave in the scratch build\release, or in a scratch game folder and Documents folder for deploy, so the real build\release, game and mods folder are never touched. Needs a built Injector and a configured build tree (build\version.dll, build\version.pdb, build\CMakeCache.txt); a run that has to succeed also needs Inno Setup, because packaging compiles the Installer. Fails (non-zero exit) if any assertion fails. No Pester.

  Extending: add a Test-ScratchCase at the bottom. New-ScratchRepo builds the world, Invoke-Packaging runs the script in it via the shared in-process harness (`scripts/test_harness.ps1`) (its second argument is a hashtable of named script parameters, for example `@{ ReleaseVersion = "1.2.0-pre.2" }`), the Assert-\* helpers check what it left behind.

- **`New-ScratchRepo`**: A copy of everything package_release.ps1 and deploy.ps1 read from the repo, with the real build's outputs in its build\ folder. CMakeCache.txt still names the real dependency sources, which the licence notices come from. Of installer\ only the .iss files are copied: they are all the Inno Setup compiler reads (fs25_vr.iss and the game_detection.iss it includes), and nothing else in the folder belongs in a scratch world.
- **`Remove-CompanionIcon`**: Makes tar fail without changing tar or the script: icon_vr.png is named on tar's command line, and tar exits non-zero when a listed file is missing. The cases that use it rely on that behaviour of tar.exe.
- **`Get-KeyLabel`, `$gamepadButtonLabels`**: The README.txt controls table is checked against modDesc.xml: the actions, their texts and their keys and pad buttons are read from it. modDesc.xml holds key codes (KEY_rctrl) and button numbers, and README.txt names them for a player (Right Ctrl, LB), so these two tables translate them by hand; a key or button the tables do not know fails the case instead of passing unchecked.
- **`$commandsLeftOutOfReadme`, `Get-RegisteredConsoleCommands`**: The console commands README.txt documents are read from the Companion Mod's source: every registered name, minus a name that shares its method with an earlier one (an alias such as vrHudLoadAlert). The commands README.txt does not list are the one hand-kept table: diagnostics, session-only commands, the DLSS tuning commands and the two view toggles. A command added to the Lua that is in neither README.txt nor this list fails the case, so documenting it or leaving it out is a decision made on purpose; a name in the list that is no longer registered fails it too.
- **`$stagingFolders`**: scripts\test_installer.ps1 stages its newer Installers from the one FS25_VR_v\* folder in build\release.
- **`. (Join-Path $PSScriptRoot "symbols_identity.ps1")`**: A PDB belongs to a DLL when both carry the GUID and age the linker stamped them with. These cases make a DLL that names another PDB than the one it was linked with, by changing its CodeView record, so that the real PDB in the scratch build no longer belongs to it.
- **`Get-OneLine`**: The console wraps an error message at its own width: compare the message with its line breaks folded away.

### `tools/vdxr_sim_layer/build.ps1`

- **the file**:

  ```text
  Builds the VDXR simulation layer (XrApiLayer_vdxr_sim.dll + its manifest) and harness.exe with the MSVC x64 toolchain.
  Outputs go to <BuildDir>\vdxr_sim_layer (git-ignored). The OpenXR headers come from the repository's CMake build, so
  configure the repository first (any target fetches them).
    .\build.ps1                     # <repo>\build
    .\build.ps1 -BuildDir <path>    # another CMake build folder
  ```

- **`$cache`**: The OpenXR SDK as the build fetched it: under FETCHCONTENT_BASE_DIR (the CMake presets put it in \<repo>\.deps; \<BuildDir>\_deps without them), in openxr-src with the generated headers in openxr-build; or the source folder FETCHCONTENT_SOURCE_DIR_OPENXR points at.

### `tools/vdxr_sim_layer/enable.ps1`

- **the file**:

  ```text
  Enables the test layer for every OpenXR app started afterwards by this user, from the folder build.ps1 built it into.
  Steam must be fully restarted (Steam > Exit) so the game inherits the variables. disable.ps1 undoes it.
    .\enable.ps1                     # <repo>\build\vdxr_sim_layer
    .\enable.ps1 -BuildDir <path>    # another CMake build folder
  ```

### `tools/vdxr_sim_layer/run.ps1`

- **the file**:

  ```text
  Runs the harness against the Injector in build\ (version.dll, from 1.2) in both startup orders, with the VDXR simulation
  layer enabled for this shell only (no User variables, no Steam restart). Each run uses a fresh copy of version.dll in its
  own folder under build\vdxr_sim_layer, since the Injector writes fs25_vr.log next to itself. Run build.ps1 first.
    .\run.ps1                       # <repo>\build\version.dll
    .\run.ps1 -Injector <path>      # another version.dll, or a proxy dxgi.dll up to 1.1.9 (one run, no modes)
    .\run.ps1 -BuildDir <path>      # another CMake build folder (its version.dll and its build.ps1 output)
  ```

## Status
Accepted.

## Considered Options
- Leave the decisions next to the code (rejected, ADR-0041).
- Rewrite each one as a short record of its own (rejected: 65 entries for one area, and every rewrite could lose a measured fact).
- **Move them as they stand into one record for the area, under the file and symbol they belong to (selected).**

## Consequences
- A change to one of these files starts with a search of this record for the symbol it touches. A change that overturns an entry edits the entry in the same pull request.
- An entry whose symbol is renamed or deleted has to be renamed or deleted here by hand. Nothing checks it.
