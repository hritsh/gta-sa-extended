<div align="center">

<img src="docs/icon.png" width="96" alt="a palm tree at sunset in pixel art">

# gta saif extended

project eagle, a mod that puts 20 cities in gta san andreas, running natively on apple silicon macs.

**[download](https://hritsh.github.io/gta-saif-extended/)** | [releases](https://github.com/hritsh/gta-saif-extended/releases) | [how it works](docs/ENGINEERING.md)

</div>

![standing outside cj's house on grove street](docs/screenshots/03-los-santos.jpg)

| liberty city | vice city |
| :---: | :---: |
| ![liberty city in the snow](docs/screenshots/01-liberty-city.jpg) | ![vice city](docs/screenshots/02-vice-city.jpg) |
| **las venturas** | **the whole map** |
| ![las venturas](docs/screenshots/04-las-venturas.jpg) | ![the map with every city on it](docs/screenshots/05-full-world-map.jpg) |

## what this is

[saif runtime](https://github.com/saif-runtime/saif-runtime) by [@musa11971](https://github.com/musa11971) runs the windows version of gta san andreas on a mac without wine, rosetta or a vm. it translates the game's x86 code to arm64 and its direct3d 9 calls to metal. all of that is their work.

i wanted to play [project eagle](https://www.projecteaglemod.games/) on it, and it crashed. this fork adds what was missing. it used to be called saif eagle.

there are **no game files** in here. you need your own copy of gta san andreas and you have to download project eagle from its own site.

## what i added

- **project eagle v1.3**, with all 21 of its singleplayer plugins
- **project2dfx**, which crashed in saif because of how it reported free memory. sent back upstream as [#34](https://github.com/saif-runtime/saif-runtime/pull/34)
- **native `pushad`/`popad`, `xadd`, `cmpxchg`, `bt`/`bts`/`btr`/`btc`, `movlps`/`movhps`, `pmovmskb`, `pshuflw`, `fnstenv`/`fldenv`, `repe cmpsd`, fast `pcmpestri`/`pcmpistri`, and inlined `EnterCriticalSection`/`LeaveCriticalSection`.** cuts project eagle unicorn fallbacks by 97% (down to ~2 per frame) and lifts it from ~62 fps up to **~78–92 fps** avg (peaking at **117 fps** with vsync)
- **the `texldd` shader instruction** and **`D3DBLEND_BLENDFACTOR` / separate alpha blending** in metal
- **windows threadpool calls**, so putting a waypoint on the map doesn't crash the game
- **native macos gamepad support** via sdl3 in ansi `IDirectInput8A` (dualsense, xbox, switch pro, usb joysticks)
- **launcher profile switcher & vsync toggle**, plus **isolated saves** so project eagle can't touch your normal ones

the details, including the parts that are only stubbed, are in [docs/ENGINEERING.md](docs/ENGINEERING.md).

## how it runs

on a 14" macbook pro with an m1 pro and 16gb of ram:

| what | fps | cpu | memory |
| --- | ---: | ---: | ---: |
| san andreas, no mods, limiter off (official saif) | 131 | 83% | 300 mb |
| san andreas with all 5 supported mods, vsync | 120 | 46% | 367 mb |
| project eagle (`v3.0.5-extended.4`, full lua hud + shadows) | ~33–58 (city dependent) | 94–97% | 556–1036 mb |
| project eagle (`v3.0.5-extended.3`, vanilla hud / no lua hud) | ~78–92 avg (54–117) | 94–97% | 556–1036 mb |

these are from live gameplay & map-gps stress runs on my own mac (11.6–13.7 ms avg frame time, zero crashes). i haven't tried other macs or multi-hour sessions yet.

## setup

you need an apple silicon mac on macos 13 or later, and a windows copy of gta san andreas v1.0 us (`gta_sa.exe`, 14,383,616 bytes).

1. download the zip from [releases](https://github.com/hritsh/gta-saif-extended/releases) and move `GTA SAif Extended.app` to `/Applications`
2. it isn't notarized, so clear the quarantine flag once:
   ```zsh
   xattr -dr com.apple.quarantine "/Applications/GTA SAif Extended.app"
   ```
3. open it and pick your game folder
   - **normal san andreas:** leave **allow unlisted plugins** off
   - **project eagle:** turn **allow unlisted plugins** on

it won't replace the official `Saif.app`, you can have both.

> [!WARNING]
> allow unlisted plugins runs whatever `.asi`, `.cleo` and `.dll` files are in the game folder, with the same permissions as the app. only turn it on for mods you trust.

### project eagle tips

- put the mod on top of a copy of your game. `cp -c -R ~/Games/GTA-San-Andreas ~/Games/Project-Eagle` makes one that shares disk space with the original
- if vice city is completely white, set `doRadiosity=0` in `skygfx1.ini`
- on a 16gb mac, set `Memory available = 1024` in `fastman92limitAdjuster_GTASA.ini`
- for the normal cheat codes, set `Enable cheat string loader = 0` in the same file

## building it

```zsh
git clone https://github.com/hritsh/gta-saif-extended.git
cd gta-saif-extended
cmake -S . -B build -G Ninja
ninja -C build saif-core

./build/saif-core ~/Games/GTA-San-Andreas --vsync
./build/saif-core ~/Games/Project-Eagle --allow-all-mods --vsync
```

## known problems

- people's shadows can have a light outline on snow. `pedShadows=0` in `skygfx1.ini` hides them
- multiplayer plugins are skipped
- the menu logs an error about `static.mp3`. it doesn't affect anything

## changelog

<!-- CHANGELOG:START -->
### `v3.0.5-extended.4` (2026-12-27)
**Fixed**
- **Missing Project Eagle HUD & perspective minimap (`GetFileAttributesExW` timestamps):** Populated `ftCreationTime`, `ftLastAccessTime`, and `ftLastWriteTime` in `kernel32!GetFileAttributesExW` (`src/win32_wide.cpp`). Previously, all three `FILETIME` fields were zeroed, so `SanViveLuaHudSA.asi`'s `std::filesystem::last_write_time("hud.lua")` check stayed permanently equal to its zero-initialized cache and skipped loading `hud.lua` while still suppressing the vanilla HUD and radar.
- **Hollow / broken real-time ped shadows in Metal (`X8R8G8B8` render-target alpha swizzle):** Added an `RGB1` swizzled `MTLTexture` view for alpha-less render targets (`D3DFMT_X8R8G8B8`, `X8B8G8R8`, `R5G6B5`, `X1R5G5B5`, `X4R4G4B4`) in `src/gfx_metal.mm`. GTA:SA clears its 128×128 `X8R8G8B8` shadow target with `0x00FFFFFF` and inverts it via `D3DBLEND_INVDESTCOLOR`; without the alpha-1 view, the ped interior had alpha `0.0` and was discarded by `D3DRS_ALPHATESTENABLE`, leaving only a hollow 1-pixel bilinear outline. Also separated `D3DCLEAR_ZBUFFER` and `D3DCLEAR_STENCIL` load actions and implemented `D3DRS_TWOSIDEDSTENCILMODE` / `D3DRS_CCW_STENCIL*`.
- **Carcer City / streaming `ReadFile` heap-overrun crash guard:** Added a pre-read `big_chunk_end` bounds check in `kernel32!ReadFile` (`src/win32_kernel.cpp`) that refuses reads exceeding a guest heap chunk (`ERROR_NOACCESS`, which GTA:SA's `CdStreamThread` handles cleanly as status `0xFE`) instead of corrupting 200+ MB of guest heap and loaded ASI DLLs when Project Eagle / Fastman92 Limit Adjuster emits malformed sector counts (`206097`, `151884`, `150530`).
- **GUI log isolation (`src/main.cpp`):** Deferred `log_start(save_dir)` until after `launcher_run()` resolves the chosen game folder so Finder/Dock launches of Project Eagle write logs to `~/Library/Application Support/saif-project-eagle/logs/` instead of `saif/logs/`.

**Added**
- **Native ARM64 JIT for LuaJIT / HUD hot paths (`FISTTP`, `PSRLQ`/`PSLLQ`, `MINSD`/`MAXSD`, `CMPccSD`):** Implemented x87 `FISTTP` (`m16`/`m32`/`m64`) and native ARM64 `PSRLQ`/`PSLLQ`, `MINSD`/`MAXSD`, and all 8 `CMPccSD` predicates (`138/138` `a64_test` passing), cutting `SanViveLuaHudSA.asi` Unicorn fallbacks by **99.9%** (`3.85M` → `~3.2k`) and host SSE2 helper calls by **99.95%** (`2.94M` → `1.5k`), lifting live Lua-HUD gameplay from `~18–19 FPS` to `~33–58 FPS` across Liberty City, Los Santos, Las Venturas, and Vice City.

### `v3.0.5-extended.3` (2026-12-27)
**Changed**
- **Renamed to GTA SAif Extended (`hritsh/gta-saif-extended`):** Updated app display name (`GTA SAif Extended.app`), GitHub repository, and GitHub Pages portal (`https://hritsh.github.io/gta-saif-extended/`). Bundle ID (`io.github.hritsh.saif-eagle`) and save paths remain unchanged so existing saves and launcher preferences carry over automatically.

**Added**
- **Inlined CriticalSection & Thread-ID JIT intrinsics:** Emitted fast-path ARM64 code directly inside `api_intrinsic` for `kernel32!EnterCriticalSection` (with contended fallback to the Win32 blocking thunk), `kernel32!LeaveCriticalSection`, and `kernel32!GetCurrentThreadId`, eliminating 2.6M+ Win32 thunk exits per session.
- **Additional JIT string, x87, and SIMD coverage:** Added `STD`, bidirectional `DF` support in `REPNE SCASB`/`REPE CMPSB`, `REPE CMPSD`, `FNSTENV`/`FLDENV`, `PBLENDVB`, and `LFENCE`/`SFENCE`/`MFENCE`, cutting total Project Eagle Unicorn fallbacks by **97%** (271.7k → 8.0k; ~2.2 fallbacks/frame in live gameplay, peaking at **116.8 FPS** with ProMotion VSync).
- **`kernel32!FlsGetValue2`:** Implemented Windows 11/MSVC CRT `FlsGetValue2` alongside `FlsGetValue` so modern CRT probes succeed cleanly.

**Fixed**
- **Runtime `discord-rpc.asi` skip:** Enforced the singleplayer/RPC skip list inside runtime `mod_load_library` (`LoadLibraryA`/`W`) so dynamically loaded `discord-rpc.asi` no longer spawns dead Windows named-pipe IPC threads mid-gameplay.

### `v3.0.5-extended.2` (2026-12-27)
**Added**
- **Expanded ARM64 JIT & SSE4.2 coverage:** Native ARM64 emission for `XADD` (with live flags), `CMPXCHG` (8/16/32-bit), `BT`/`BTS`/`BTR`/`BTC` (register & signed memory offsets), `MOVLPS`/`MOVLPD`/`MOVHPS`/`MOVHPD`, SWAR `PMOVMSKB`, NEON `PSHUFLW`/`PSHUFHW`, plus host-accelerated `PCMPESTRI`/`PCMPISTRI`, `PSHUFB`, `PMINUD`, and `PMAXUD`. Cuts live Project Eagle gameplay Unicorn fallbacks by 93% (244.6k → 17.4k) and lifts steady M1 Pro gameplay with `--vsync` to **~92 FPS average** (55–110 FPS, 11.6 ms avg).
- **Native macOS gamepad support (`IDirectInput8A`):** Wired ANSI DirectInput8 device enumeration and polling (`DIJOYSTATE`/`DIJOYSTATE2`) to SDL3 `SDL_Gamepad` and `SDL_Joystick` so PlayStation, Xbox, Switch Pro, and generic USB controllers work natively in GTA:SA and Project Eagle.
- **Launcher profile switcher & ProMotion VSync toggle:** Added a saved recent-folders dropdown to switch between Vanilla GTA:SA and Project Eagle in one click, plus a persistent ProMotion VSync checkbox.

**Fixed**
- **Metal `D3DBLEND_BLENDFACTOR` / `D3DRS_BLENDFACTOR` & separate alpha blending:** Implemented `MTLBlendFactorBlendColor` / `OneMinusBlendColor`, `setBlendColorRed:green:blue:alpha:`, and `D3DRS_SEPARATEALPHABLENDENABLE` in `src/gfx_metal.mm`, fixing the missing blend factor behind SkyGfx's PS2 radiosity overexposure.
- **Official full world map screenshot:** Replaced the partial in-game pause radar shot with the full seamless interconnected world map from `projecteaglemod.games/world/map` and updated remaining website branding & release checksums.

### `v3.0.5-extended.1` (2026-12-27)
**Changed**
- **Renamed to GTA SA Extended:** it used to be called Saif Eagle. Saves, settings and the bundle ID stay the same, so nothing has to be moved.

### `v3.0.5-eagle.1` (2026-12-26)
**Added**
- **Project Eagle v1.3 compatibility (opt-in):** Support for `gta_pe.exe` and its 21 singleplayer plugins (Fastman92 Limit Adjuster, `PECore.asi`, `CLEO 5`, `ModLoader`, Lua HUD, `ProperRadarSA`, etc.) behind an explicit opt-in toggle (`Allow unlisted plugins` / `--allow-all-mods`).
- **Win32 Threadpool Work APIs:** Implemented `CreateThreadpoolWork`, `SubmitThreadpoolWork`, `WaitForThreadpoolWorkCallbacks`, `CloseThreadpoolWork`, `TrySubmitThreadpoolCallback`, `CreateEventExW`, and `CreateSemaphoreExW`, fixing the crash when right-clicking the Project Eagle map to calculate a GPS route.
- **ARM64 JIT `PUSHAD` / `POPAD`:** Native ARM64 stack codegen for 32-bit `0x60`/`0x61`, cutting Project Eagle gameplay JIT fallbacks by 72% and lifting M1 Pro steady gameplay from ~62.6 to ~80–82 FPS.
- **Metal `D3DSIO_TEXLDD` shader translation:** Implemented D3D9 Shader Model 3.0 opcode `93` (`gradient2d` / `gradientcube`), eliminating untranslated pixel shader warnings (`ps 551`, `ps 533`).
- **Automatic profile & save isolation:** Project Eagle directories automatically use `~/Library/Application Support/saif-project-eagle/` while vanilla GTA:SA stays in `~/Library/Application Support/saif/`.
- **Expanded guest heap & DLL loader compatibility:** Expanded overflow guest heap to 1.45 GB total, added UCRT forwarding, `ntdll!LdrRegisterDllNotification` dispatch, deferred post-CRT `DllMain` execution, GDI+ flat API stubs, and minimal PE headers for synthetic HLE module handles.
- **Retro GTA-modding GitHub Pages site:** Added static portal at `https://hritsh.github.io/gta-saif-extended/` with direct release download, screenshot lightbox, setup guide, and auto-synced changelog.

**Fixed**
- **`Project2DFX 2026-12-12` (`III.VC.SA.LimitAdjuster.asi`) crash:** Updated `VirtualQuery` to report the unallocated VM arena tail as `MEM_FREE` so SafetyHook allocates trampolines on the first probe (submitted upstream as [saif-runtime#34](https://github.com/saif-runtime/saif-runtime/pull/34)).
- **Startup loading stall:** Added a 1 ms cooperative-scheduler throttle for non-main-thread `Sleep(0)` polling loops, reducing startup `Sleep` calls from ~9.94M to ~11.4k.
- **v1.0 EU `_stricmp` detection:** Extended `saif!StrICmp` intrinsic matching to cover both v1.0 US (`0x82abc0`) and v1.0 EU (`0x82ac00`).

See the full history in [CHANGELOG.md](CHANGELOG.md).
<!-- CHANGELOG:END -->

everything older is in [CHANGELOG.md](CHANGELOG.md).

## credits

- [saif runtime](https://github.com/saif-runtime/saif-runtime) by [@musa11971](https://github.com/musa11971), which does all the hard work here
- the [project eagle](https://www.projecteaglemod.games/) team
- fastman92, silent, aap, thirteenag, the cleo library team and link2012, for the mods
- [unicorn](https://github.com/unicorn-engine/unicorn), [capstone](https://github.com/capstone-engine/capstone), [sdl3](https://github.com/libsdl-org/SDL), [stb_vorbis](https://github.com/nothings/stb) and [pl_mpeg](https://github.com/phoboslab/pl_mpeg)

parts of the debugging, code and docs were done with ai coding tools.

[gpl v2](LICENSE), same as saif.
