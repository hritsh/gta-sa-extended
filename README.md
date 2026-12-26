<div align="center">

<img src=".github/icon.png" width="92" alt="Saif Icon" />

# Saif Eagle

**Experimental Apple Silicon compatibility fork of [Saif Runtime](https://github.com/saif-runtime/saif-runtime) for GTA: San Andreas and [Project Eagle v1.3](https://www.projecteaglemod.games/).**

Run vanilla GTA: San Andreas, enhanced vanilla with the five supported mods, and the 20-city Project Eagle v1.3 total conversion natively on macOS ARM64 & Apple Metal — no Wine, CrossOver, Rosetta, or VMs.

[![Website: GitHub Pages](https://img.shields.io/badge/Website-hritsh.github.io%2Fsaif--project--eagle-f59e0b.svg)](https://hritsh.github.io/saif-project-eagle/)
[![License: GPL v2](https://img.shields.io/badge/License-GPL%20v2-blue.svg)](LICENSE)
[![macOS: Apple Silicon](https://img.shields.io/badge/macOS-Apple%20Silicon%20(arm64)-black.svg)](#requirements)
[![Graphics: Apple Metal](https://img.shields.io/badge/Graphics-Apple%20Metal-orange.svg)](#architecture)
[![Upstream Base: Saif v3.0.5](https://img.shields.io/badge/Upstream%20Base-Saif%20v3.0.5-brightgreen.svg)](https://github.com/saif-runtime/saif-runtime)

**[⬇ Download &amp; Setup Website (hritsh.github.io/saif-project-eagle)](https://hritsh.github.io/saif-project-eagle/)** · **[Releases](https://github.com/hritsh/saif-project-eagle/releases)** · **[Engineering Notes](docs/ENGINEERING.md)** · **[Changelog](CHANGELOG.md)**

</div>

> **About this fork:** Saif Eagle is an **experimental compatibility extension** of [Saif Runtime](https://github.com/saif-runtime/saif-runtime) by [@musa11971](https://github.com/musa11971) — **not** an independently developed GTA engine. Upstream Saif provides the PE loader, x86-to-ARM64 JIT, Metal Direct3D 9 renderer, audio/input backends, and native macOS launcher. This fork adds targeted Win32, JIT, Metal shader, memory allocator, and profile-isolation support required by Project Eagle v1.3 and `Project2DFX 2026-12-12`.
>
> **No game files included:** This repository and its releases contain **zero** GTA: San Andreas or Project Eagle game files, executables, or assets. You must provide your own legitimate PC copy of GTA: San Andreas (v1.0 US) and download Project Eagle directly from its official site.

---

## Screenshots (Apple M1 Pro, Native Metal)

| Liberty City — Vespucci Park | Vice City — Vice Beach |
| :---: | :---: |
| ![Liberty City Vespucci Park](docs/screenshots/01-liberty-city.jpg) | ![Vice City Vice Beach](docs/screenshots/02-vice-city.jpg) |
| **Los Santos — Grove Street** | **Las Venturas — The Strip** |
| ![Los Santos Grove Street](docs/screenshots/03-los-santos.jpg) | ![Las Venturas The Strip](docs/screenshots/04-las-venturas.jpg) |
| **Full Interconnected World Map** | **Map View & GPS Waypoint** |
| ![Project Eagle Full World Map](docs/screenshots/05-full-world-map.jpg) | ![Project Eagle Map GPS Waypoint](docs/screenshots/06-world-map-gps.jpg) |

---

## What Saif Eagle Offers

- **Vanilla GTA: San Andreas** — full upstream Saif compatibility with strict SHA-256 mod allowlisting enabled by default.
- **Enhanced Vanilla (All 5 Supported Mods)** — runs `SilentPatch`, `SkyGfx`, `Widescreen Fix`, `CLEO 5`, and **`Project2DFX 2026-12-12`** (`III.VC.SA.LimitAdjuster.asi`, fixed via `VirtualQuery` `MEM_FREE` reporting).
- **Project Eagle v1.3 (Experimental, Opt-In)** — boots `gta_pe.exe` and its 21 singleplayer plugins (including Fastman92 Limit Adjuster, `PECore.asi` with map right-click GPS routing, `CLEO 5`, `ModLoader`, and Lua HUD) in an automatically isolated profile.
- **Automatic Save & Config Isolation** — game folders stay read-only; vanilla saves go to `~/Library/Application Support/saif/overlay/`, while Project Eagle automatically uses `~/Library/Application Support/saif-project-eagle/overlay/`.
- **Coexists with Official Saif.app** — uses its own macOS bundle identifier (`io.github.hritsh.saif-eagle`) and preferences so your official `/Applications/Saif.app` installation is never modified.

---

## Quick Start & Installation

### Requirements
- **Apple Silicon Mac** (`arm64`) running **macOS 13.0 or later** *(tested on M1 Pro 16 GB, macOS 27.2.1)*
- A legitimate Windows install of **GTA: San Andreas v1.0 US** (`gta_sa.exe`, `14,383,616` bytes)
- *(Optional, for Project Eagle)* Official **Project Eagle v1.3** release from [projecteaglemod.games](https://www.projecteaglemod.games/)

### Option 1: Download the Experimental Pre-Release App
1. Download `Saif-Eagle-*-macOS-arm64.zip` from [Releases](https://github.com/hritsh/saif-project-eagle/releases) and copy `Saif Eagle.app` to `/Applications`.
2. Because this pre-release is **ad-hoc signed** (not Apple Developer ID notarized), remove the Gatekeeper quarantine attribute once before opening:
   ```zsh
   xattr -dr com.apple.quarantine "/Applications/Saif Eagle.app"
   ```
3. Open **Saif Eagle.app**:
   - **Vanilla / Enhanced Vanilla:** Select your GTA:SA folder, leave **"Allow unlisted plugins"** **unchecked**, and click **Launch Singleplayer**.
   - **Project Eagle v1.3:** Select your Project Eagle folder, check **"Allow unlisted plugins (opt-in, required for Project Eagle)"**, and click **Launch Singleplayer**.

### Option 2: Build from Source
```zsh
git clone https://github.com/hritsh/saif-project-eagle.git
cd saif-project-eagle
cmake -S . -B build -G Ninja
ninja -C build saif-core

# Vanilla or Enhanced Vanilla (strict SHA-256 allowlist, 120 Hz ProMotion VSync):
./build/saif-core ~/Games/GTA-San-Andreas --vsync

# Project Eagle v1.3 (opt-in unlisted plugins, automatic isolated profile):
./build/saif-core ~/Games/Project-Eagle --allow-all-mods --vsync
```

### Recommended Project Eagle Setup Tips
- **Avoid duplicating vanilla files on macOS (APFS Copy-on-Write):** Clone your clean GTA:SA directory with `cp -c -R` before extracting Project Eagle so unmodified base files share disk blocks on APFS:
  ```zsh
  cp -c -R ~/Games/GTA-San-Andreas-Vanilla ~/Games/Project-Eagle
  ```
- **Avoid white-screen overexposure in Vice City (`skygfx1.ini`):** Set `doRadiosity=0` in `Project-Eagle/skygfx1.ini` (and `fixShadows=1` to reduce z-fighting stripes on snowy plazas).
- **Tune memory & restore classic PC cheat codes (`fastman92limitAdjuster_GTASA.ini`):**
  - Set `Memory available = 1024` (recommended on 16 GB Macs).
  - Set `Enable cheat string loader = 0` (keeping `Fix cheats typed by keyboard not working = 1`) if you want classic codes like `HESOYAM` instead of Project Eagle's custom cheat strings.

### Security Note: Opt-In Unlisted Plugin Loading
Unrestricted plugin loading is **disabled by default** in both the GUI launcher and CLI. Upstream Saif uses a strict SHA-256 allowlist so unknown x86 binaries cannot run inside the guest process. Enabling **"Allow unlisted plugins"** (or passing `--allow-all-mods` / `SAIF_ALLOW_ALL_MODS=1`) executes arbitrary x86 `.asi`, `.cleo`, and `.dll` files inside the selected game folder with the same user permissions as the app. Keep it **off** for vanilla GTA:SA and only enable it for modpacks you have verified and trust.

---

## Compatibility & Measured Results (Apple M1 Pro, 16 GB)

> **Scope of testing:** Measurements below come from short, targeted automated test runs on a single **14" MacBook Pro (Apple M1 Pro, 16 GB RAM, 120 Hz ProMotion, macOS 27.2.1)** using Saif's `--dev-socket` profiler and `ps` sampling. They are **not** long-duration stability, battery/power, or cross-chip benchmarks; performance and stability on other Macs or extended sessions may vary.

| Configuration | Mode | Measured FPS | Frame Time (Avg / Max) | RSS Avg | CPU Avg |
|---|---|---:|---:|---:|---:|
| Vanilla GTA:SA (v1.0 EU, Limiter ON) | Official Saif v3.0.5 | 25.1 FPS | 39.9 ms / — | 222 MB | 100.1% |
| Vanilla GTA:SA (v1.0 EU, Limiter OFF) | Official Saif v3.0.5 | 130.8 FPS | 7.6 ms / 16.9 ms | 300 MB | 83.4% |
| Enhanced Vanilla — 4 Mods *(SilentPatch, SkyGfx, Widescreen Fix, CLEO 5)* | Official Saif v3.0.5 | 223.9 FPS | 4.5 ms / 9.2 ms | 308 MB | 46.0% |
| Enhanced Vanilla — All 5 Mods *(+ Project2DFX, uncapped)* | Saif Eagle (allowlist) | 182.9–212.3 FPS | 4.7 ms / 14.7 ms | 370 MB | 56.5% |
| Enhanced Vanilla — All 5 Mods *(120 Hz ProMotion `--vsync`)* | Saif Eagle (allowlist) | 119.9 FPS | 8.3 ms / 9.7 ms | 367 MB | 46.4% |
| **Project Eagle v1.3** *(all 21 SP plugins, native 1512×982)* | Saif Eagle (`--allow-all-mods`) | **~80–82 FPS** | **12.5–17.1 ms / 13.2–18.4 ms** | **753 MB** | **83.5%** |

On APFS with `cp -c -R` cloning, Vanilla GTA:SA (`4.7 GB` logical) + Enhanced Vanilla + Project Eagle v1.3 (`10.0 GB` logical) share unmodified base files, keeping combined physical disk usage near ~10 GB *(actual APFS block sharing depends on file overwrites and snapshots)*.

---

## Architecture

```mermaid
flowchart TB
    subgraph Guest["32-bit x86 Windows Guest Space"]
        EXE["gta_sa.exe / gta_pe.exe (v1.0 US)"]
        ALLOW["Default: SHA-256 Allowlisted Mods<br/>SilentPatch · SkyGfx · Project2DFX · Widescreen Fix · CLEO 5"]
        OPTIN["Opt-In (--allow-all-mods): Project Eagle v1.3<br/>Fastman92 FLA · PECore (GPS) · CLEO 5 · ModLoader · Lua HUD"]
    end

    subgraph Host["Saif Eagle Native ARM64 Host Runtime (macOS)"]
        JIT["x86-32 → ARM64 JIT (+ PUSHAD/POPAD)<br/>Unicorn fallback oracle"]
        WIN32["Win32 / UCRT / GDI+ / Threadpool HLE<br/>VirtualQuery MEM_FREE · LdrRegisterDllNotification · Sleep(0) throttle"]
        METAL["D3D9 → Apple Metal Renderer<br/>+ D3DSIO_TEXLDD (opcode 93) · ProMotion VSync"]
        VFS["Read-Only Game Dir + Isolated Overlays<br/>~/Library/Application Support/saif (Vanilla)<br/>~/Library/Application Support/saif-project-eagle (Project Eagle)"]
    end

    EXE --> JIT
    ALLOW --> WIN32
    OPTIN --> WIN32
    JIT <--> WIN32
    WIN32 --> METAL
    WIN32 --> VFS
```

For full technical implementation notes — including ARM64 JIT `PUSHAD`/`POPAD`, `D3DSIO_TEXLDD` Metal shader translation, `VirtualQuery` SafetyHook analysis, Win32 Threadpool Work semantics and stubs, the `Sleep(0)` cooperative-scheduler workaround, and UCRT/GDI+ compatibility — see **[docs/ENGINEERING.md](docs/ENGINEERING.md)**.

---

## Known Issues & Limitations

- **Vice City radiosity overexposure:** With Project Eagle's default `doRadiosity=1` in `skygfx1.ini`, Vice City renders overexposed/white; set `doRadiosity=0` in `skygfx1.ini`.
- **Dynamic ped shadows on snowy plazas:** With `pedShadows=1` and `fixShadows=1`, ped shadows on flat snow meshes can appear lightly outlined; set `pedShadows=0` in `skygfx1.ini` if you prefer cleaner snow surfaces.
- **Multiplayer plugins skipped in singleplayer:** SA-MP/S&SMP-only plugins (`ssmptw.asi`, `ssmp-rpc.asi`, `samp_grass.asi`, `SAMPGraphicRestore.asi`, `MiTurboFix.asi`) are skipped when SA-MP is inactive.
- **BASS radio static log:** Menu startup logs one non-fatal `audio\pe\radio\static.mp3` unsupported URL message; world audio and SFX play normally.
- **Experimental status & coverage:** Verified only on M1 Pro (16 GB, macOS 27.2.1) in short test sessions; long-play stability, full campaign/activity coverage, and other Apple Silicon models have not yet been validated.
- **Ad-hoc signing:** Pre-release builds are ad-hoc signed with hardened runtime + `allow-jit` and require `xattr -dr com.apple.quarantine` on first run.

---

## Changelog

<!-- CHANGELOG:START -->
### `v3.0.5-eagle.1` (2026-12-26)
**Added**
- **Project Eagle v1.3 compatibility (opt-in):** Support for `gta_pe.exe` and its 21 singleplayer plugins (Fastman92 Limit Adjuster, `PECore.asi`, `CLEO 5`, `ModLoader`, Lua HUD, `ProperRadarSA`, etc.) behind an explicit opt-in toggle (`Allow unlisted plugins` / `--allow-all-mods`).
- **Win32 Threadpool Work APIs:** Implemented `CreateThreadpoolWork`, `SubmitThreadpoolWork`, `WaitForThreadpoolWorkCallbacks`, `CloseThreadpoolWork`, `TrySubmitThreadpoolCallback`, `CreateEventExW`, and `CreateSemaphoreExW`, fixing the crash when right-clicking the Project Eagle map to calculate a GPS route.
- **ARM64 JIT `PUSHAD` / `POPAD`:** Native ARM64 stack codegen for 32-bit `0x60`/`0x61`, cutting Project Eagle gameplay JIT fallbacks by 72% and lifting M1 Pro steady gameplay from ~62.6 to ~80–82 FPS.
- **Metal `D3DSIO_TEXLDD` shader translation:** Implemented D3D9 Shader Model 3.0 opcode `93` (`gradient2d` / `gradientcube`), eliminating untranslated pixel shader warnings (`ps 551`, `ps 533`).
- **Automatic profile & save isolation:** Project Eagle directories automatically use `~/Library/Application Support/saif-project-eagle/` while vanilla GTA:SA stays in `~/Library/Application Support/saif/`.
- **Expanded guest heap & DLL loader compatibility:** Expanded overflow guest heap to 1.45 GB total, added UCRT forwarding, `ntdll!LdrRegisterDllNotification` dispatch, deferred post-CRT `DllMain` execution, GDI+ flat API stubs, and minimal PE headers for synthetic HLE module handles.
- **Retro GTA-modding GitHub Pages site:** Added static portal at `https://hritsh.github.io/saif-project-eagle/` with direct release download, screenshot lightbox, setup guide, and auto-synced changelog.

**Fixed**
- **`Project2DFX 2026-12-12` (`III.VC.SA.LimitAdjuster.asi`) crash:** Updated `VirtualQuery` to report the unallocated VM arena tail as `MEM_FREE` so SafetyHook allocates trampolines on the first probe (submitted upstream as [saif-runtime#34](https://github.com/saif-runtime/saif-runtime/pull/34)).
- **Startup loading stall:** Added a 1 ms cooperative-scheduler throttle for non-main-thread `Sleep(0)` polling loops, reducing startup `Sleep` calls from ~9.94M to ~11.4k.
- **v1.0 EU `_stricmp` detection:** Extended `saif!StrICmp` intrinsic matching to cover both v1.0 US (`0x82abc0`) and v1.0 EU (`0x82ac00`).

See the full history in [CHANGELOG.md](CHANGELOG.md).
<!-- CHANGELOG:END -->

---

## Roadmap (Future Phases)

- Further x86-to-ARM64 JIT instruction coverage and Metal shadow/depth-bias refinements
- Detailed battery and power-consumption profiling across VSync and FPS modes
- Extended multi-hour driving stability and memory-retention testing across all Project Eagle states
- Compatibility testing across M1 / M2 / M3 / M4 Macs (8 GB – 64 GB)
- Broader total-conversion testing (e.g. GTA Mixed, GTA Underground)
- Improved controller/gamepad support and in-launcher profile/mod management
- Optional graphical enhancements

---

## Credits, Licenses & Disclosure

- **[Saif Runtime](https://github.com/saif-runtime/saif-runtime)** by **[@musa11971](https://github.com/musa11971)** — upstream runtime and native launcher (GPL-2.0-only).
- **[Project Eagle Team](https://www.projecteaglemod.games/)** — creators of Project Eagle v1.3.
- **Community Mod Authors:** Fastman92, CookiePLMonster/Silent, aap, ThirteenAG, CLEO Library team, Link2012.
- **Third-Party Open-Source Libraries:** [Unicorn](https://github.com/unicorn-engine/unicorn) (GPL-2.0), [Capstone](https://github.com/capstone-engine/capstone) (BSD-3-Clause), [SDL3](https://github.com/libsdl-org/SDL) (zlib), [stb_vorbis](https://github.com/nothings/stb) & [pl_mpeg](https://github.com/phoboslab/pl_mpeg) (Public Domain / MIT).

### AI-Assisted Development Disclosure
Portions of the debugging analysis, Win32/JIT/Metal compatibility code, automated verification scripts, and documentation in this fork were created with AI coding assistance under human direction, review, and live testing on Apple Silicon hardware.

### License
Licensed under the **[GNU General Public License v2.0 (GPL-2.0-only)](LICENSE)**, preserving all upstream Saif copyright notices and licensing terms.
