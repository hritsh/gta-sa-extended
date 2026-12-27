# Engineering Notes — GTA SAif Extended Fork Additions

This document details the runtime modifications added on top of upstream [Saif Runtime](https://github.com/saif-runtime/saif-runtime) (`v3.0.5`, commit `cae7049`) to support **Project Eagle v1.3** and **`Project2DFX 2026-12-12`** on Apple Silicon.

Where an implementation is partial, stubbed, or uses a cooperative-scheduler workaround rather than exact Windows semantics, those limitations are documented explicitly below.

---

## 1. `VirtualQuery` `MEM_FREE` Reporting (`src/guest.h`, `src/guest.cpp`, `src/win32_kernel.cpp`)

- **Problem:** `III.VC.SA.LimitAdjuster.asi` (Open Limit Adjuster, bundled with `Project2DFX 2026-12-12`) uses SafetyHook (`SafetyHookInline::create`) to hook `CPools::Initialise` (`0x550f10`) and `CPool<CDummy>::New` (`0x532630`). SafetyHook searches virtual memory with `VirtualQuery` for a `MEM_FREE` (`0x10000`) region to allocate a trampoline via `VirtualAlloc`. Upstream Saif reported `State = MEM_COMMIT` (`0x1000`) for every address, causing SafetyHook to scan ~205,000 pages on startup and silently skip `CPools::Initialise`, leaving `ms_pDummyPool` at 2,500 slots and crashing at `0x00538103`.
- **Change:**
  - Exposed `Guest::vm_top()` and `Guest::kVmEnd`.
  - Updated `Guest::virtual_alloc(addr, size)` to advance `vm_top_` when an explicit `addr` falls inside `[vm_top_, kHeap2Base)` so subsequent allocations do not collide.
  - Updated `VirtualQuery` to report `[rt.g.vm_top(), Guest::kVmEnd)` as `State = MEM_FREE` (`0x10000`), `AllocationBase = 0`, `Protect = PAGE_NOACCESS` (`0x01`), `Type = 0`, while keeping committed heap and module regions contiguous and `MEM_COMMIT`.
- **Observed Effect:** `VirtualQuery` calls on startup dropped from ~205k to negligible, `DummyPool` expanded cleanly to 20,000 slots (`2,860` used), and all five allowlisted vanilla mods ran without crashing.

---

## 2. Metal Shader Translation for `D3DSIO_TEXLDD` (`src/d3dshader.cpp`)

- **Problem:** Project Eagle shaders triggered `[shader] ps 551/533: not translated: unsupported opcode 93`.
- **Change:** Added D3D9 Shader Model 3.0 opcode `93` (`D3DSIO_TEXLDD`, 1 destination, 4 source operands: `coord, sampler, ddx, ddy`) translating to Metal `tN.sample(sN, (coord).xy, gradient2d((ddx).xy, (ddy).xy))` and `gradientcube(...)` for cubemap samplers.
- **Observed Effect:** Eliminated all untranslated pixel shader warnings during Project Eagle startup and gameplay.

---

## 3. Native ARM64 JIT Codegen for 32-bit `PUSHAD` / `POPAD` (`src/jit.cpp`)

- **Problem:** ASI hook trampolines in Project Eagle executed 32-bit `pushad` (`0x60`) and `popad` (`0x61`) hundreds of thousands of times during gameplay, falling back to Unicorn on every call.
- **Change:** Added direct ARM64 translation for `X86_INS_PUSHAL` (`in->size == 1 && in->bytes[0] == 0x60`) and `X86_INS_POPAL` (`in->size == 1 && in->bytes[0] == 0x61`), preserving the exact Intel SDM stack ordering (`EAX, ECX, EDX, EBX, original_ESP, EBP, ESI, EDI`) and skipping `ESP` restore on `POPAD`. 16-bit operand-size prefixed `pusha`/`popa` (`0x66`) remain on the Unicorn fallback.
- **Observed Effect:** Gameplay JIT fallbacks dropped from `654,153` to `185,875` (-72%), lifting measured M1 Pro Project Eagle steady-state gameplay from `62.6` to `~80–82 FPS` (`frame_ms_max` down from `28.8 ms` to `13.2–18.4 ms`). `a64_test` continues passing `134/134`.

---

## 4. Win32 Threadpool Work & Extended Sync APIs (`src/win32_pe_eagle.cpp`)

- **Problem:** Placing a waypoint on the Project Eagle pause map invokes `PECore.asi`'s `Gps::RequestRouteIfNeeded` via MSVC `std::async`, which called unimplemented `kernel32!CreateThreadpoolWork`.
- **Implementation:**
  - Implemented `CreateThreadpoolWork`, `SubmitThreadpoolWork`, `WaitForThreadpoolWorkCallbacks`, `CloseThreadpoolWork`, and `TrySubmitThreadpoolCallback`.
  - Each submitted work item allocates a 16-byte guest record `{fn, ctx, work_id, is_simple}` and launches a cooperative guest thread (`rt.new_thread`) entering a shared 32-bit x86 stdcall trampoline that calls `pfnwk(1, ctx, work)` (or `pfns(1, ctx)`) and then invokes host thunk `saif_pe!TpWorkDone` to decrement the active count and free the record.
  - Implemented real `KObj` handles for `CreateEventExW` and `CreateSemaphoreExW`.
- **Known Limitations & Incomplete Semantics:**
  - `PTP_CALLBACK_INSTANCE` passed to callbacks is a dummy non-null sentinel (`1`), not a full Windows callback instance structure; `FreeLibraryWhenCallbackReturns` is a no-op and `CallbackMayRunLong` always returns `1`.
  - `PTP_CALLBACK_ENVIRON` (`pcbe`) custom pools, cleanup groups, and priority settings are ignored.
  - `WaitForThreadpoolWorkCallbacks` ignores `fCancelPendingCallbacks` (all submitted callbacks already spawn immediately and run to completion).
  - `CreateEventExW` / `CreateSemaphoreExW` ignore security attributes, object names (no cross-handle name lookup), and access masks.
  - `CreateThreadpoolTimer` / `SetThreadpoolTimer` / `WaitForThreadpoolTimerCallbacks` / `CloseThreadpoolTimer` and `CreateThreadpoolWait` / `SetThreadpoolWait` / `WaitForThreadpoolWaitCallbacks` / `CloseThreadpoolWait` are **non-firing handle stubs** (they return valid dummy IDs and succeed without scheduling timers or wait callbacks); sufficient for MSVC ConcRT / `discord-rpc` initialization, but plugins relying on real threadpool timers/waits are not yet supported.

---

## 5. Cooperative-Scheduler `Sleep(0)` Workaround (`src/win32_kernel.cpp`)

- **Problem:** Under Saif's single-threaded cooperative guest scheduler, a background plugin thread spinning on `WaitForSingleObject(h, 0)` + `GetModuleHandleW(...)` + `Sleep(0)` remained immediately `Ready` on every `rt.yield()`, executing ~9.9 million loop iterations during Project Eagle startup and causing noticeable loading stalls.
- **Workaround vs. Windows Semantics:**
  - On real Windows, `Sleep(0)` relinquishes the remainder of the current thread's time slice to any equal-priority ready thread and returns immediately if none is runnable (it does **not** enforce a 1 ms delay).
  - As a pragmatic cooperative-scheduler mitigation, non-main guest threads (`rt.cur->id != 1000`) calling `Sleep(0)` now block for **1 ms** (`rt.block_until([] { return false; }, 1)`), while the main thread (`id == 1000`) retains immediate `rt.yield()`.
  - **Trade-off:** Slashed startup `Sleep` calls from `9.94M` to `11.4k` (870× fewer) and total session API calls by 70%, at the cost of capping background `Sleep(0)` polling loops to 1,000 Hz.

---

## 6. Project Eagle Loader, UCRT/GDI+ Compatibility & Memory Layout

- **Guest Heap Expansion (`src/guest.h`, `src/runtime.cpp`):** Expanded the overflow heap arena from `0x60000000..0x70000000` (256 MB) to `0x40000000..0x7d000000` (976 MB), providing **1.45 GB** total <2 GB guest heap capacity while consuming host RAM only for pages touched.
- **Deferred Post-CRT `DllMain` (`src/dll_loader.cpp`, `src/win32_kernel.cpp`):** Under `SAIF_ALLOW_ALL_MODS=1`, ASI `DllMain`s are deferred until the executable's first `GetCommandLineA` call (after `_heap_init` and `_mtinit`), chained on the main thread via `rt.jump_to()` + `DllInitNextDeferred` so helper threads created during `DllMain` (such as `PECore`'s splash window) can be scheduled normally.
- **`ntdll!LdrRegisterDllNotification` (`src/dll_loader.cpp`, `src/mods.cpp`, `src/win32_pe_eagle.cpp`):** Dispatches real `LDR_DLL_NOTIFICATION_REASON_LOADED` callbacks after `guest_dll_load` and before `DllMain`, allowing Project Eagle's `CLEO.asi` hybrid loader to populate its export trampoline table when `cleo5.dll` maps.
- **UCRT & Win32/GDI+ Compatibility (`src/dll_loader.cpp`, `src/win32_pe_eagle.cpp`, `src/win32_kernel.cpp`):**
  - Redirected `api-ms-win-crt-*`, `ucrtbase`, and `vcruntime140` imports to `msvcrt` with ~20 UCRT startup/stdio helpers (`__stdio_common_vsprintf` is minimal/literal-copy and does not implement full printf formatting).
  - Mapped minimal 16 KB `MZ`/`PE` headers for synthetic HLE module handles so PE header inspectors (`DllTricks.dll`) do not fault.
  - Added 30 GDI+ Flat API stubs with verified stdcall argument counts (no-op drawing stubs so `PECore`'s splash window proceeds cleanly without rendering a separate Win32 splash).
  - Added stubs for `SetProcessDEPPolicy` (returns `1`), `GetCurrentPackageId` (returns `15700` = `APPMODEL_ERROR_NO_PACKAGE`), `ReadDirectoryChangesW` (returns `0`), and `Thread32First`/`Next` (returns `0`).
- **`patches.cpp`:** Matched `saif!StrICmp` at both v1.0 US (`0x82abc0`) and v1.0 EU (`0x82ac00`), and disabled only `saif!GetAnimBlock` under `SAIF_ALLOW_ALL_MODS` because Fastman92 Limit Adjuster relocates `CAnimManager::ms_aAnimBlocks`.
- **Singleplayer Plugin Policy & Isolation (`src/mods.cpp`, `src/main.cpp`, `src/launcher.mm`):**
  - Unrestricted plugin loading is strictly opt-in (`--allow-all-mods`, `SAIF_ALLOW_ALL_MODS=1`, or launcher checkbox OFF by default).
  - Multiplayer-only SA-MP/S&SMP plugins (`ssmptw.asi`, `ssmp-rpc.asi`, `samp_grass.asi`, `SAMPGraphicRestore.asi`, `MiTurboFix.asi`) are skipped when `!samp_enabled()`.
  - Project Eagle folders (`gta_pe.exe` + `PECore.asi`) automatically isolate overlays, logs, and saves under `~/Library/Application Support/saif-project-eagle/`.

---

## 7. Phase 2 Optimizations (`v3.0.5-extended.2`): JIT, Metal Blend Factors & Gamepads

- **Expanded ARM64 JIT & SSE4.2 (`src/jit.cpp`, `src/a64.h`, `tests/a64_test.cpp`):**
  - Removed the `live_after() == 0` guard on 32-bit `XADD` (`adds` + `cfinv` + `keep_lastres`), eliminating ~145k `lock xadd` Unicorn fallbacks.
  - Added 8/16/32-bit `CMPXCHG` (`subs` + conditional branch preserving exact `NZCV` and parity), eliminating ~27k `lock cmpxchg` fallbacks.
  - Extended `BT` to support `BTS`/`BTR`/`BTC` (register & signed memory bit-offset addressing via `asr #5` + `add lsl #2`), eliminating ~20k `bts` fallbacks.
  - Moved `MOVLPS`/`MOVLPD`/`MOVHPS`/`MOVHPD` to 2-instruction native `ldr d`/`str d` ops, `PMOVMSKB` to branchless 64-bit SWAR (`(x & 0x8080...) * 0x0002040810204081 >> 56`), and `PSHUFLW`/`PSHUFHW` to native NEON `ins v.h[i]`, eliminating ~900k SSE C++ host calls.
  - Added C++ host acceleration for SSE4.2 `PCMPESTRI`/`PCMPISTRI` (all 4 aggregation modes, polarities, byte/word signed/unsigned, exact `CF`/`ZF`/`SF`/`OF`/`ECX`) plus `PSHUFB`/`PMINUD`/`PMAXUD`, reducing live gameplay Unicorn fallbacks by **93%** (`244,617 → 17,354`) and lifting live Project Eagle VSync gameplay on M1 Pro to **91.8 FPS avg** (`11.63 ms` avg frame time, `93.8%` CPU).
- **Metal `D3DRS_BLENDFACTOR` & Separate Alpha Blend (`src/gfx_metal.mm`, `src/d3d9.cpp`):**
  - Mapped `D3DBLEND_BLENDFACTOR` (14) and `D3DBLEND_INVBLENDFACTOR` (15) to `MTLBlendFactorBlendColor` / `MTLBlendFactorOneMinusBlendColor` (and `BlendAlpha` equivalents for alpha channels), applied `setBlendColorRed:green:blue:alpha:` from `rs[193]`, and added `D3DRS_SEPARATEALPHABLENDENABLE` (`rs[206..209]`) to pipeline state keys.
- **Native ANSI DirectInput8 Gamepads (`src/dinput.cpp`):**
  - Implemented `IDirectInput8A::EnumDevices`, `CreateDevice`, `EnumObjects`, `GetCapabilities`, `GetProperty`/`SetProperty`, and `GetDeviceState` (`DIJOYSTATE`/`DIJOYSTATE2`) on top of SDL3 `SDL_Gamepad` and `SDL_Joystick`, mapping standard dual-stick layouts (`LX/LY → X/Y`, `RX/RY → Z/Rz`, triggers → `Rx/Ry` + digital buttons 12/13, D-Pad → `rgdwPOV[0]`).
- **Launcher Profile Management (`src/launcher.mm`):**
  - Added a persistent recent-folders dropdown (`RecentGameDirectories`) for one-click switching between Vanilla GTA:SA and Project Eagle, plus a persistent ProMotion VSync toggle (`EnableVsync` → `GTA_VSYNC=1`).

---

## 8. Phase 3 Performance & Stability (`v3.0.5-extended.3`)

- **Inlined CriticalSection & Thread-ID Intrinsics (`src/jit.cpp`):**
  - Extended `api_intrinsic` to emit direct ARM64 code for `kernel32!GetCurrentThreadId` (`TEB+0x24`), `kernel32!LeaveCriticalSection` (lock-free single-host-thread decrement + clear without touching `NZCV`), and `kernel32!EnterCriticalSection` (uncontended fast path checking `owner == 0 || owner == me`, falling back to the blocking Win32 thunk only when contended). Eliminated 2.6M+ Win32 thunk exits per run.
- **Additional JIT Coverage (`src/jit.cpp`):**
  - Added `STD`, bidirectional `DF` support in `jit_repne_scasb` / `jit_repe_cmpsb`, `REPE CMPSD`, `FNSTENV`/`FLDENV`, `PBLENDVB`, and `LFENCE`/`SFENCE`/`MFENCE`. Reduced total Project Eagle Unicorn fallbacks by **97.1%** (`271,719 → 8,002`; ~2.2 fallbacks/frame during live gameplay + map GPS routing, peaking at **116.8 FPS** with ProMotion VSync).
- **Plugin & CRT Stability (`src/mods.cpp`, `src/win32_extra.cpp`):**
  - Enforced the singleplayer/RPC skip list inside runtime `mod_load_library` so dynamically loaded `discord-rpc.asi` is skipped cleanly instead of spawning dead Windows named-pipe IPC threads.
  - Added `kernel32!FlsGetValue2` alongside `FlsGetValue` for MSVC 2022 CRT probes.

---

## 9. HUD, Shadow & Streaming Stability Fixes (`v3.0.5-extended.4`)

- **Project Eagle Lua HUD & Perspective Minimap (`src/win32_wide.cpp`):**
  - Disassembling `SanViveLuaHudSA.asi` revealed it checks `std::filesystem::last_write_time("hud.lua")` against a zero-initialized timestamp before loading `hud.lua`. Because `kernel32!GetFileAttributesExW` previously zeroed all `FILETIME` fields, `last_write_time` always returned `0` and `hud.lua` never loaded while the plugin still suppressed GTA:SA's vanilla HUD and radar. Populating `ftCreationTime`, `ftLastAccessTime`, and `ftLastWriteTime` from `stat()` immediately restored the full Project Eagle HUD and perspective minimap.
- **Metal Real-Time Ped Shadows & Stencil Fixes (`src/gfx_metal.mm`, `src/d3d9.cpp`):**
  - `CShadowCamera` renders peds into a 128×128 `D3DFMT_X8R8G8B8` render target cleared to `0x00FFFFFF` and inverts it with `D3DBLEND_INVDESTCOLOR`. On D3D9, sampling an `X8R8G8B8` surface always yields alpha `1.0`; on Metal, `MTLPixelFormatBGRA8Unorm` retained alpha `0.0` in the inverted ped interior, causing `D3DRS_ALPHATESTENABLE` (`GREATER 0`) during the downsample/blur pass to discard the interior and leave a hollow 1-pixel outline. Creating a zero-copy `RGB1` swizzled `MTLTexture` view for sampling alpha-less render targets (`X8R8G8B8`, `X8B8G8R8`, `R5G6B5`, `X1R5G5B5`, `X4R4G4B4`) restores solid, soft-blurred ped shadows.
  - Separated `D3DCLEAR_ZBUFFER` (`flags & 2`) and `D3DCLEAR_STENCIL` (`flags & 4`) load actions so stencil-only clears never wipe the depth buffer, and implemented `D3DRS_TWOSIDEDSTENCILMODE` / `D3DRS_CCW_STENCIL*` (`rs[185..189]`).
- **Streaming `ReadFile` Heap-Overrun Guard (`src/win32_kernel.cpp`):**
  - When streaming certain Carcer City / `GTA3.IMG` models (`206097`, `151884`, `150530`), `CdStreamThread` can pass a malformed sector count (308–422 MB) into the 93 MB streaming buffer (`0x26d10000`). On Windows, writing past the buffer into read-only/unmapped pages causes `ReadFile` to fail with `ERROR_NOACCESS`; on Saif's flat RWX guest arena, `pread()` previously overwrote 210+ MB of heap and loaded ASI DLLs (`SIGBUS`). Guarding `ReadFile` against `big_chunk_end(buf)` before reading returns `ERROR_NOACCESS` (`998`), which `CdStreamThread` (`0x406610`) handles cleanly as `STREAM_STATUS_ERROR` (`0xFE`) with zero memory corruption.
- **ARM64 JIT for LuaJIT Hot Paths (`src/jit.cpp`, `src/a64.h`, `tests/a64_test.cpp`):**
  - Added x87 `FISTTP` (`0xDB /1`, `0xDD /1`, `0xDF /1`), `PSRLQ`/`PSLLQ` (immediate), `MINSD`/`MAXSD`, and all 8 `CMPccSD` predicates (`138/138` `a64_test` encodings verified), cutting `SanViveLuaHudSA.asi` Unicorn fallbacks from `3.85M` to `~3.2k` (-99.9%) and host SSE2 helper calls from `2.94M` to `1.5k` (-99.95%).
- **GUI Log Isolation (`src/main.cpp`):**
  - Moved `log_start(save_dir)` after `launcher_run(game_dir)` in GUI mode so Finder/Dock launches of Project Eagle write logs into `~/Library/Application Support/saif-project-eagle/logs/`.
