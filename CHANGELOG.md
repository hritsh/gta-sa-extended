# Changelog

All notable changes to **GTA SAif Extended** (the Project Eagle compatibility fork of [Saif Runtime](https://github.com/saif-runtime/saif-runtime)) are documented in this file.

This file is the single source of truth for both `README.md` and the GitHub Pages website (`docs/index.html`), kept in sync automatically via `tools/sync_docs.py` and `.github/workflows/sync-docs.yml`.

## [Unreleased]

- _No unreleased changes yet._

## [v3.0.5-extended.4] - 2026-12-27

### Fixed
- **Missing Project Eagle HUD & perspective minimap (`GetFileAttributesExW` timestamps):** Populated `ftCreationTime`, `ftLastAccessTime`, and `ftLastWriteTime` in `kernel32!GetFileAttributesExW` (`src/win32_wide.cpp`). Previously, all three `FILETIME` fields were zeroed, so `SanViveLuaHudSA.asi`'s `std::filesystem::last_write_time("hud.lua")` check stayed permanently equal to its zero-initialized cache and skipped loading `hud.lua` while still suppressing the vanilla HUD and radar.
- **Hollow / broken real-time ped shadows in Metal (`X8R8G8B8` render-target alpha swizzle):** Added an `RGB1` swizzled `MTLTexture` view for alpha-less render targets (`D3DFMT_X8R8G8B8`, `X8B8G8R8`, `R5G6B5`, `X1R5G5B5`, `X4R4G4B4`) in `src/gfx_metal.mm`. GTA:SA clears its 128×128 `X8R8G8B8` shadow target with `0x00FFFFFF` and inverts it via `D3DBLEND_INVDESTCOLOR`; without the alpha-1 view, the ped interior had alpha `0.0` and was discarded by `D3DRS_ALPHATESTENABLE`, leaving only a hollow 1-pixel bilinear outline. Also separated `D3DCLEAR_ZBUFFER` and `D3DCLEAR_STENCIL` load actions and implemented `D3DRS_TWOSIDEDSTENCILMODE` / `D3DRS_CCW_STENCIL*`.
- **Carcer City / streaming `ReadFile` heap-overrun crash guard:** Added a pre-read `big_chunk_end` bounds check in `kernel32!ReadFile` (`src/win32_kernel.cpp`) that refuses reads exceeding a guest heap chunk (`ERROR_NOACCESS`, which GTA:SA's `CdStreamThread` handles cleanly as status `0xFE`) instead of corrupting 200+ MB of guest heap and loaded ASI DLLs when Project Eagle / Fastman92 Limit Adjuster emits malformed sector counts (`206097`, `151884`, `150530`).
- **GUI log isolation (`src/main.cpp`):** Deferred `log_start(save_dir)` until after `launcher_run()` resolves the chosen game folder so Finder/Dock launches of Project Eagle write logs to `~/Library/Application Support/saif-project-eagle/logs/` instead of `saif/logs/`.

### Added
- **Native ARM64 JIT for LuaJIT / HUD hot paths (`FISTTP`, `PSRLQ`/`PSLLQ`, `MINSD`/`MAXSD`, `CMPccSD`):** Implemented x87 `FISTTP` (`m16`/`m32`/`m64`) and native ARM64 `PSRLQ`/`PSLLQ`, `MINSD`/`MAXSD`, and all 8 `CMPccSD` predicates (`138/138` `a64_test` passing), cutting `SanViveLuaHudSA.asi` Unicorn fallbacks by **99.9%** (`3.85M` → `~3.2k`) and host SSE2 helper calls by **99.95%** (`2.94M` → `1.5k`), lifting live Lua-HUD gameplay from `~18–19 FPS` to `~33–58 FPS` across Liberty City, Los Santos, Las Venturas, and Vice City.

## [v3.0.5-extended.3] - 2026-12-27

### Changed
- **Renamed to GTA SAif Extended (`hritsh/gta-saif-extended`):** Updated app display name (`GTA SAif Extended.app`), GitHub repository, and GitHub Pages portal (`https://hritsh.github.io/gta-saif-extended/`). Bundle ID (`io.github.hritsh.saif-eagle`) and save paths remain unchanged so existing saves and launcher preferences carry over automatically.

### Added
- **Inlined CriticalSection & Thread-ID JIT intrinsics:** Emitted fast-path ARM64 code directly inside `api_intrinsic` for `kernel32!EnterCriticalSection` (with contended fallback to the Win32 blocking thunk), `kernel32!LeaveCriticalSection`, and `kernel32!GetCurrentThreadId`, eliminating 2.6M+ Win32 thunk exits per session.
- **Additional JIT string, x87, and SIMD coverage:** Added `STD`, bidirectional `DF` support in `REPNE SCASB`/`REPE CMPSB`, `REPE CMPSD`, `FNSTENV`/`FLDENV`, `PBLENDVB`, and `LFENCE`/`SFENCE`/`MFENCE`, cutting total Project Eagle Unicorn fallbacks by **97%** (271.7k → 8.0k; ~2.2 fallbacks/frame in live gameplay, peaking at **116.8 FPS** with ProMotion VSync).
- **`kernel32!FlsGetValue2`:** Implemented Windows 11/MSVC CRT `FlsGetValue2` alongside `FlsGetValue` so modern CRT probes succeed cleanly.

### Fixed
- **Runtime `discord-rpc.asi` skip:** Enforced the singleplayer/RPC skip list inside runtime `mod_load_library` (`LoadLibraryA`/`W`) so dynamically loaded `discord-rpc.asi` no longer spawns dead Windows named-pipe IPC threads mid-gameplay.

## [v3.0.5-extended.2] - 2026-12-27

### Added
- **Expanded ARM64 JIT & SSE4.2 coverage:** Native ARM64 emission for `XADD` (with live flags), `CMPXCHG` (8/16/32-bit), `BT`/`BTS`/`BTR`/`BTC` (register & signed memory offsets), `MOVLPS`/`MOVLPD`/`MOVHPS`/`MOVHPD`, SWAR `PMOVMSKB`, NEON `PSHUFLW`/`PSHUFHW`, plus host-accelerated `PCMPESTRI`/`PCMPISTRI`, `PSHUFB`, `PMINUD`, and `PMAXUD`. Cuts live Project Eagle gameplay Unicorn fallbacks by 93% (244.6k → 17.4k) and lifts steady M1 Pro gameplay with `--vsync` to **~92 FPS average** (55–110 FPS, 11.6 ms avg).
- **Native macOS gamepad support (`IDirectInput8A`):** Wired ANSI DirectInput8 device enumeration and polling (`DIJOYSTATE`/`DIJOYSTATE2`) to SDL3 `SDL_Gamepad` and `SDL_Joystick` so PlayStation, Xbox, Switch Pro, and generic USB controllers work natively in GTA:SA and Project Eagle.
- **Launcher profile switcher & ProMotion VSync toggle:** Added a saved recent-folders dropdown to switch between Vanilla GTA:SA and Project Eagle in one click, plus a persistent ProMotion VSync checkbox.

### Fixed
- **Metal `D3DBLEND_BLENDFACTOR` / `D3DRS_BLENDFACTOR` & separate alpha blending:** Implemented `MTLBlendFactorBlendColor` / `OneMinusBlendColor`, `setBlendColorRed:green:blue:alpha:`, and `D3DRS_SEPARATEALPHABLENDENABLE` in `src/gfx_metal.mm`, fixing the missing blend factor behind SkyGfx's PS2 radiosity overexposure.
- **Official full world map screenshot:** Replaced the partial in-game pause radar shot with the full seamless interconnected world map from `projecteaglemod.games/world/map` and updated remaining website branding & release checksums.

## [v3.0.5-extended.1] - 2026-12-27

### Changed
- **Renamed to GTA SA Extended:** it used to be called Saif Eagle. Saves, settings and the bundle ID stay the same, so nothing has to be moved.

## [v3.0.5-eagle.1] - 2026-12-26

### Added
- **Project Eagle v1.3 compatibility (opt-in):** Support for `gta_pe.exe` and its 21 singleplayer plugins (Fastman92 Limit Adjuster, `PECore.asi`, `CLEO 5`, `ModLoader`, Lua HUD, `ProperRadarSA`, etc.) behind an explicit opt-in toggle (`Allow unlisted plugins` / `--allow-all-mods`).
- **Win32 Threadpool Work APIs:** Implemented `CreateThreadpoolWork`, `SubmitThreadpoolWork`, `WaitForThreadpoolWorkCallbacks`, `CloseThreadpoolWork`, `TrySubmitThreadpoolCallback`, `CreateEventExW`, and `CreateSemaphoreExW`, fixing the crash when right-clicking the Project Eagle map to calculate a GPS route.
- **ARM64 JIT `PUSHAD` / `POPAD`:** Native ARM64 stack codegen for 32-bit `0x60`/`0x61`, cutting Project Eagle gameplay JIT fallbacks by 72% and lifting M1 Pro steady gameplay from ~62.6 to ~80–82 FPS.
- **Metal `D3DSIO_TEXLDD` shader translation:** Implemented D3D9 Shader Model 3.0 opcode `93` (`gradient2d` / `gradientcube`), eliminating untranslated pixel shader warnings (`ps 551`, `ps 533`).
- **Automatic profile & save isolation:** Project Eagle directories automatically use `~/Library/Application Support/saif-project-eagle/` while vanilla GTA:SA stays in `~/Library/Application Support/saif/`.
- **Expanded guest heap & DLL loader compatibility:** Expanded overflow guest heap to 1.45 GB total, added UCRT forwarding, `ntdll!LdrRegisterDllNotification` dispatch, deferred post-CRT `DllMain` execution, GDI+ flat API stubs, and minimal PE headers for synthetic HLE module handles.
- **Retro GTA-modding GitHub Pages site:** Added static portal at `https://hritsh.github.io/gta-saif-extended/` with direct release download, screenshot lightbox, setup guide, and auto-synced changelog.

### Fixed
- **`Project2DFX 2026-12-12` (`III.VC.SA.LimitAdjuster.asi`) crash:** Updated `VirtualQuery` to report the unallocated VM arena tail as `MEM_FREE` so SafetyHook allocates trampolines on the first probe (submitted upstream as [saif-runtime#34](https://github.com/saif-runtime/saif-runtime/pull/34)).
- **Startup loading stall:** Added a 1 ms cooperative-scheduler throttle for non-main-thread `Sleep(0)` polling loops, reducing startup `Sleep` calls from ~9.94M to ~11.4k.
- **v1.0 EU `_stricmp` detection:** Extended `saif!StrICmp` intrinsic matching to cover both v1.0 US (`0x82abc0`) and v1.0 EU (`0x82ac00`).
