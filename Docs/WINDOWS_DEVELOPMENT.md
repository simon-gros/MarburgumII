# Windows development and compatibility roadmap

Windows 11 is the primary development platform (ADR-093). This page covers setting up a clean machine, the daily
commands, how Windows and Linux coexist, the Windows-specific rules learned during the port (ADR-094), and the
remaining work with measurable acceptance criteria. The latest validation run is
[WINDOWS_COMPATIBILITY_REVIEW_2026-11-28.md](WINDOWS_COMPATIBILITY_REVIEW_2026-11-28.md).

## 1. Clean-machine setup

Run `.\scripts\windows-doctor.ps1` at any point. It is read-only and reports each requirement below as `ok`, `FAIL`
or `note`. Exit 0 means every required item is present.

| Requirement | Version (validated 2026-11-28) | Notes |
| --- | --- | --- |
| Windows 11 | 26100+ (validated on Insider build 26340) | |
| Visual Studio 2026 (18) | 18.12, Community is enough | Workloads: *Desktop development with C++*, *Game development with C++*. Individual component **MSVC v14.50 (14.50.35717)** is required; 14.52 can stay installed |
| Windows SDK | 10.0.26100.0 | |
| Git for Windows + Git LFS | Git 2.56, LFS 3.8.1 | `git lfs install`, then `git lfs pull` after the clone |
| Rust | stable 1.100.1, host `x86_64-pc-windows-msvc` | via rustup |
| .NET SDK | 11.0.101 (`global.json`) | |
| Unreal Engine 5.9.0 | **source build** for Server/Client; the Launcher build is enough for Editor-only work | see section 2 |
| GPU | any DX12 SM6 GPU; NVIDIA RTX for DLSS/Reflex | validated on RTX 5080 16 GB, driver 621.40 |
| Disk | ~300 GB free | engine source + intermediates ~180 GB, DDC, staged builds |

Python and WSL are **not** needed for the game, the tools or the smokes (ADR-018). Only the optional TRELLIS asset
generator uses Python (section 6).

```powershell
git clone https://github.com/simon-gros/MarburgumII.git
cd MarburgumII
git lfs install
git lfs pull
.\scripts\windows-doctor.ps1 -EngineRoot D:\UE-Source\UE_5.9.0
```

`core.autocrlf` may stay at Git for Windows' default (`true`): `.gitattributes` sets the line endings of every file
that matters. C++, C#, Rust, INI, shell, JSON, CSV, TXT, Markdown, TOML and YAML files are LF everywhere, and
PowerShell is CRLF (ADR-094). No symlinks, no case-colliding paths, and the longest tracked path is 99 characters,
so `core.longpaths` is optional.

## 2. The engine

The Epic Games Launcher build of 5.9.0 builds `MarburgumIIEditor` but refuses the dedicated targets ("Server
targets are not currently supported from this engine distribution"). Packaging needs a source-built engine:

```powershell
# Needs a GitHub account linked to an Epic Games account (access to EpicGames/UnrealEngine).
.\scripts\source-engine-windows.ps1 -EngineRoot D:\UE-Source\UE_5.9.0 -Clone
$env:UE_ROOT = 'D:\UE-Source\UE_5.9.0'
```

The script is re-runnable (finished steps are skipped; `-Force` redoes them) and logs to
`<EngineRoot>\..\mb2-engine-logs\<EngineRoot folder name>` (one folder per engine, so an older engine's finished steps are never reused). It runs GitDependencies, applies the local engine patch, pins the MSVC toolset,
generates project files and builds ShaderCompileWorker plus the Editor, Server and Client targets (about 2.5 h on 24
cores the first time).

* **MSVC pin.** MSVC 14.52 builds an engine that asserts at start (`MemoryImage.cpp:221`). The script writes
  `<EngineRoot>\Engine\Saved\UnrealBuildTool\BuildConfiguration.xml` with `<CompilerVersion>14.50.35717</CompilerVersion>`.
  The Launcher engine ships prebuilt and is unaffected.
* **Local engine patch.** `Engine\Source\ThirdParty\nvtesslib\inc\nvtess.h` includes `<unordered_map>` on every
  platform. MSVC 14.5x no longer ships `<hash_map>`, and the include is dead code (`NO_STL=1`).
* **VC++ redistributable.** `Setup.bat`'s prerequisites step needs elevation. The script skips it, so install the
  x64 VC++ 2015-2022 redistributable once (the Launcher installs it too).

## 3. Daily commands

| Task | Windows | Linux |
| --- | --- | --- |
| Check the environment | `.\scripts\windows-doctor.ps1` | - |
| Check the engine pin | `.\scripts\check-engine-version.ps1 $env:UE_ROOT` | `scripts/check-engine-version.sh "$UE_ROOT"` |
| Build a target | `.\scripts\build-windows.ps1 MarburgumIIEditor` | `scripts/build-linux.sh MarburgumIIEditor` |
| Package Server + Client | `.\scripts\package-windows.ps1 [Development\|Shipping]` | `scripts/package-linux.sh` |
| Source validation | `.\scripts\mb2.ps1 validate all` | `scripts/mb2.sh validate all` |
| Rust / .NET tests | `cargo test --manifest-path tools/mb2/Cargo.toml` (and the other crates), `dotnet run --project tools/MarburgumII.Tools -- verify` | same |
| C++ automation tests | `UnrealEditor-Cmd.exe MarburgumII.uproject -ExecCmds="Automation RunTests Marburgum;Quit" -unattended -nullrhi -TestExit="Automation Test Queue Empty"` | same with `UnrealEditor` |
| A smoke suite | `.\scripts\net-smoke-windows.ps1 [staged\|editor]` | `scripts/net-smoke-linux.sh [staged\|editor]` |
| Build freshness | `.\scripts\build-stamp.ps1 check` | `scripts/build-stamp.sh check` |
| Owner playtest | `.\scripts\mb2.ps1 playtest build\|verify\|launch --profile <file>` | `scripts/mb2.sh playtest ...` |

Visual Studio and Rider open the generated `MarburgumII.sln` (`GenerateProjectFiles.bat -project=...` from the
engine, or right-click the `.uproject`). Debug the `MarburgumIIEditor` / `Development Editor` configuration.
Attach to a staged `MarburgumIIServer.exe` with the PDBs `package-windows.ps1` stages next to it.

## 4. Windows-specific rules (ADR-094)

* **Stopping a dedicated server.** UE's Windows console handler hard-terminates an `-unattended` process on *every*
  console control event (CTRL_C, CTRL_BREAK, close). Logout and world-teardown saves never run. A dedicated server
  therefore opens the named event `Local\MarburgumIIServerStop-<pid>` (`MarburgumIIServerModule.cpp`), and setting it
  requests the same clean exit SIGTERM gives on Linux. `Stop-SmokeRole` (smokes) and `mb2 playtest` use it. An
  operator wrapper or service can do the same: `OpenEvent(EVENT_MODIFY_STATE, ..., "Local\MarburgumIIServerStop-<pid>")`
  and `SetEvent`. Never stop a server with Task Manager or `Stop-Process` if its players must be saved.
* **Nothing on the desktop.** Every smoke role runs in its own job object with its **own hidden console**. Without one,
  UE's `-log` allocates a visible console window; sharing the runner's console would print the role's log into the
  runner's terminal. Clients that render use `-RenderOffScreen`, which `Get-CommonArgs` adds. Scripts that build their
  own argument lists must add it too.
* **Byte-exact data.** Ground files fingerprint their placement JSON. A CRLF checkout used to break that, and every lamp,
  plant and street-furniture piece fell back to tracing a ground that a streaming client does not hold. The fingerprint
  now reads CRLF as LF, and `.gitattributes` keeps data files LF.
* **MSVC naming.** C4458/C4459 (shadowing) are errors under UE's warning level, and Unreal declares a `Windows`
  namespace. See DEVELOPMENT.md. `TRUE`/`FALSE` are not defined after UE's Windows headers; use `1`/`0`.
* **Paths.** Use `FPaths` in C++, `Path`/`Join-Path` in scripts, and `PathBuf::join` in Rust. The tools find the home
  directory through `HOME`, then `USERPROFILE` (`repo::home_dir`).
* **Timestamps.** UE logs are stamped in UTC. Don't read them as local time.

## 5. Coexistence with Linux

* One source tree, no platform forks. Platform code stays behind `PLATFORM_WINDOWS` / `#[cfg(windows)]`, and every
  Windows change has kept the Linux path intact (Linux CI jobs unchanged).
* Every `scripts/*.sh` has a PowerShell twin with the same phases, evidence lines and exit codes. `mb2 validate
  scripts` fails when a twin is missing or a staged twin skips the build stamp.
* CI: `validation.yml` runs the Rust, .NET and contract checks on `ubuntu-latest` and on `windows-latest`. Unreal
  builds and smokes are not in CI (no engine on hosted runners); they run locally and are recorded as evidence.
* Interop: Windows and Linux builds of one commit share the network contract and the replay/encryption handler,
  so a Windows client should join a Linux server. **Not yet measured** (roadmap W-07).

## 6. Asset pipeline on Windows

* Unreal-side import, cooking, shader compilation and the content commandlets (`scripts\create-*.ps1`,
  `scripts\partition-world.ps1`) run natively. The editor, cook and package passed on 2026-11-28.
* `tools/lent-ground` (Rust) builds and passes its tests natively.
* Blender bakes (protagonist pipeline) run natively on Windows Blender 4.x. **Not re-validated** on Windows.
* **TRELLIS (ADR-071)** officially targets Linux with CUDA. Recommended on Windows: WSL2 Ubuntu with the NVIDIA CUDA
  WSL driver (included in current Game Ready drivers), and TRELLIS installed inside WSL following Microsoft's README.
  Read and write assets under `\\wsl$\...` or `/mnt/c/...`, then import the GLB into Unreal on Windows. VRAM: 16 GB
  (RTX 5080) is at the upper end of what TRELLIS needs for its large image-to-3D model (Microsoft lists 16 GB minimum).
  **BLOCKED on this machine:** WSL is not installed, and installing it needs an administrator and a reboot (roadmap W-10).

## 7. Roadmap: remaining Windows work

Status as of 2026-11-28. P0 = blocks development or multiplayer, P1 = high, P2 = medium, P3 = low.

| ID | Pri | Work | Acceptance criteria | Status |
| --- | --- | --- | --- | --- |
| W-01 | P0 | Source engine reproducible from the repo | `source-engine-windows.ps1 -Clone` on a clean machine yields an engine whose editor starts and whose Server/Client targets build. `windows-doctor.ps1` exits 0 | Done (scripted 2026-11-28; first clean-machine rerun by another person still owed) |
| W-02 | P0 | Packaged Win64 Development Server + Client | `package-windows.ps1` exit 0, `BUILD_STAMP` fresh, staged net/chat/account/encryption smokes PASS | Done (see review) |
| W-03 | P0 | Clean server stop on Windows | condition smoke phase 2 saves the still-connected runner (`why=shutdown\|logout`) against a staged build | Fix landed (ADR-094); staged rerun in the review |
| W-04 | P1 | Every staged smoke twin PASS on Windows | All 25 staged twins exit 0 on one clean SHA | See the review's table; FAIL rows have follow-up items |
| W-05 | P1 | Shipping configuration | `package-windows.ps1 Shipping` exit 0; the staged Shipping client reaches the front-end; the Shipping server accepts the net smoke | Not tested |
| W-06 | P1 | Rendered quality on DX12 | `gfx-baseline-windows.ps1` and `visual-survey-windows.ps1` complete on RTX hardware with no missing-asset/material warnings. Frame-time p95 recorded per scene in `GFX00_BASELINE.md` | Not tested |
| W-07 | P1 | Cross-OS interop | A Windows client completes the net smoke against a Linux staged server of the same SHA, and vice versa | Not tested (no Linux host available) |
| W-08 | P1 | Owner playtest on Windows | `mb2 playtest launch` on Windows: the owner signs in, plays the Lent opening and approves | Pending owner |
| W-09 | P2 | DLSS / Streamline plugins for 5.9.0 Win64 | `mb2 render-probe` lists the DLSS plugin with Win64 support; Settings shows DLSS available on RTX | Plugin not installed |
| W-10 | P2 | TRELLIS through WSL2 | One reference image to a GLB in WSL2, imported in the Windows editor, with VRAM and time recorded | Blocked (WSL not installed) |
| W-11 | P2 | Long-session stability | 4 h staged server + 2 clients: working set growth under 5 %/h after warm-up, no crash, no stuck players | Not tested |
| W-12 | P2 | 4K / HDR | Client at 3840x2160 with HDR output on a capable display: UI scaling legible, no clipped HUD, frame time recorded | Not tested |
| W-13 | P3 | Rust formatting | `cargo fmt --check` clean in `tools/mb2` (pre-existing drift, not CI-enforced) | Open |
| W-14 | P3 | Old shell references in comments and log hints | Source comments name `scripts/x-linux.sh`; also mention the twin, or name the suite | Open (cosmetic) |
