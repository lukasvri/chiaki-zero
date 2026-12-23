# Fork architecture: code map of the changes against chiaki-ng

Base: chiaki-ng commit `43728af`. This page lists what the fork added or changed, where it lives and how
to observe it in the logs. Line numbers are left out on purpose: search for the function or log tag.

Some parts were only tested on Windows with an Intel GPU; they are marked "Windows" or "Windows / Intel".
On other systems the upstream code path is used unless stated otherwise.

---

## 0. New and changed files at a glance

| Area | New files | Heavily changed upstream files |
|---|---|---|
| Render / picture | `gui/res/shaders/ZeroWave43.glsl`, `gui/res/shaders/RCAS.glsl`, `gui/res/shaders/CfL.glsl`, `gui/src/picturelogic.cpp` (testable decisions: detail filter, video path text, refresh rate, Vulkan start), `scripts/zerowave/` (makes and measures the numbers in ZeroWave-43) | `gui/src/qmlmainwindow.cpp` (render chain, picture filters, log lines), `gui/include/qmlmainwindow.h` |
| Decode / zero-copy | `gui/src/d3d11vkbridge.cpp`, `gui/include/d3d11vkbridge.h` | `gui/src/qmlbackend.cpp` (decoder choice), `lib/src/ffmpegdecoder.c` |
| Pacing / stats | `gui/src/framepacer.cpp`, `gui/include/framepacer.h`, `gui/include/pipelinestats.h` | `gui/src/qmlbackend.cpp` |
| Display | `gui/src/displayrefresh.cpp`, `gui/include/displayrefresh.h` | `gui/src/systemdinhibit.cpp` (Windows sleep block) |
| Intel extras (off by default) | `gui/src/intelvpp.cpp`, `gui/src/frameinterp.cpp` and headers | - |
| Bitrate / Home-Away | `gui/src/adaptivebitrate.cpp`, `gui/src/qml/ui/StreamProfiles.js` | `gui/src/settings.cpp` |
| Audio | `gui/src/audioqueue.cpp`, `gui/src/audioqueuetest.cpp`, `gui/src/deviceplan.cpp` | `gui/src/streamsession.cpp` (`PushAudioFrame`, `OpenAudioOut`) |
| Input | `gui/src/kbmbindings.cpp`, `gui/src/kbminput.cpp`, `gui/src/rawmouse_win.cpp`, `gui/src/dualsensebthaptics.cpp` | `gui/src/controllermanager.cpp`, `lib/src/feedback.c` |
| Network around the stream | `gui/src/networkwatch.cpp`, `gui/include/networkwatch.h` (Wi-Fi mode, router ping) | - |
| Network library | `lib/src/takionvideoqueue.c`, `lib/include/chiaki/takionvideoqueue.h`, `lib/src/qpdiag.c/.h`, `test/takionvideoqueue.c` | `lib/src/takion.c`, `lib/src/packetstats.c`, `lib/src/congestioncontrol.c`, `lib/src/videoreceiver.c`, `lib/src/frameprocessor.c`, `lib/src/session.c`, `lib/src/remote/holepunch.c`, `lib/src/ctrl.c`, `lib/src/launchspec.c` |
| Experiments | - | `lib/src/launchspec.c`, `lib/include/chiaki/launchspec.h` (`chiaki_exp_*`) |
| UI | `gui/src/qml/settings/*`, `gui/src/qml/stream/*`, `gui/src/qml/ui/*`, `OnboardingView.qml`, `AddConsoleWizard.qml`, `StreamOverlayHost.qml`, icons in `gui/res/` | `SettingsDialog.qml`, `StreamView.qml`, `Main.qml`. Deleted: `ManualHostDialog.qml`, `PSNLoginDialog.qml`, `RegistDialog.qml` |
| Text for the player | `gui/src/playererror.cpp`, `gui/src/playertext.cpp`, `gui/src/qml/ui/Privacy.js` | `gui/src/qmlbackend.cpp` |
| Reconnecting over PSN | `gui/src/psnreconnect.cpp`, `gui/include/psnreconnect.h` | `gui/src/qmlbackend.cpp`, `gui/src/streamsession.cpp` |
| Process | - | `gui/src/main.cpp` (timer resolution, priorities), `gui/CMakeLists.txt` |
| Stub | `gui/src/psnwebview2_win.cpp` (`PsnWebView2Available()` returns false; the WebView2 build option was removed) | - |

Headers of the new GUI files are in `gui/include/`, not next to the `.cpp` files in `gui/src/`.

---

## 1. Video data flow

```
console --UDP/Takion--> lib/src/takion.c
   -> FEC-aware reorder queue  lib/src/takionvideoqueue.c        [reorder]
   -> lib/src/frameprocessor.c (FEC rebuild, units)               "Missing units" (one line per frame)
   -> lib/src/videoreceiver.c                                     [netframe] [qp] [netquality] [esdump]
   -> lib/src/ffmpegdecoder.c                                     [content]
        decoder chosen in gui/src/qmlbackend.cpp                  [decode] [zerocopy]
          Windows / Intel: d3d11va -> D3D11VkBridge (default; HDR goes through the CPU)
          Windows / Intel, opt-in and HEVC only: Vulkan video decode (zero copy)
   -> FramePacer (gui/src/framepacer.cpp, high-priority thread)   [latency] pacer_*
   -> QmlMainWindow::render() (gui/src/qmlmainwindow.cpp)
        libplacebo: fixed params + CfL hook (CHROMA stage) + detail filter (ZeroWave-43 or RCAS) + deband + dither
        [render] [upscale] [gpu_pass] [colour] [display] [pace] [drop] [present]
   -> Vulkan swapchain present
```

### 1.1 Decoder choice (`gui/src/qmlbackend.cpp`)
- **Default for "auto" on Windows with an Intel adapter:** d3d11va plus the bridge below
  (`Settings::IntelVulkanDecodeChoice`). Vulkan video decode lost the device on Intel's Windows driver, so it
  is opt-in with `CHIAKI_VK_DECODE=1`, and there is no setting for it. It maps the frame with no copy. Log: `[zerocopy] path=vulkan frames mapped directly (no copy)`.
- **Device loss.** After a Vulkan device loss while decoding, `settings/intel_vk_decode_failed` is set and the
  app restarts with the Vulkan renderer and d3d11va decoding. From then on `CHIAKI_VK_DECODE=1` is ignored, or every
  stream would crash again. Choosing Vulkan under "Video decoder" is still followed; after a loss that restarts with
  OpenGL.
- **H.264 guard.** H.264 on Intel always uses d3d11va, because Vulkan decode of multi-slice H.264
  corrupted the heap with an Intel Windows driver. `CHIAKI_VK_DECODE_H264=1` lifts the guard (not
  recommended).
- **Bridge** `D3D11VkBridge` (`gui/src/d3d11vkbridge.cpp`, Windows; no-op stubs elsewhere):
  - A pool of shared NV12 slots between D3D11 and Vulkan, synchronised with a fence and a timeline
    semaphore. Used only on the d3d11va path.
  - Key methods: `Create`, `CreateMatchingD3D11Device`, `D3D11DeviceUsable`, `BeginSession`, `Submit`,
    `MapTicket`/`UnmapFrame`, `EnsurePool`, `CollectRetired`, `SelfCheck`, `Disable`, `Describe`.
  - Runs a self-check on the first 3 frames of each session.
  - Takes NV12 only. HDR frames (P010) are copied through the CPU.
  - Off switch: "Zero copy" in Settings, or `CHIAKI_D3D11_VK_BRIDGE=0/off/false/no` for the bridge alone
    (read via `Settings::GetEffectiveD3D11VkBridge()`).
- **Zero copy** is one setting stored in two keys, `use_zero_copy` and the older `d3d11_vk_bridge`: Off in either means
  Off, and switching it on sets both. It counts from the next connection.
- **Video path text** (`VideoPathText` in `gui/src/picturelogic.cpp`): the "Path" row of F2 and "Last used" in
  Settings. It is the plan until the first frames are counted, then follows them every second: Smooth or Intel VPP
  only when at least half of the frames came out of it (Smooth refuses HDR, Ctrl+R skips both), "zero copy" only
  when at least half stayed on the GPU, otherwise "CPU copy" with the reason. Changes are logged as
  `Video pipeline: ...`.
- **Decoder threads** (`lib/src/ffmpegdecoder.c`): hardware decoders use 1 thread; software decoders use
  slice threads only. `CHIAKI_DEFAULT_THREADS` keeps FFmpeg's default threading.
  Log: `[content] stream_fps repeat_frames game_fps~ avg_frame_kb`.
- **Known open issue:** H.264 on the d3d11va path can show a magnified picture. The cause is unknown; the
  bridge was verified offline with no mismatches. Zoom and geometry log lines were added to help.

### 1.2 Frame pacer (`gui/src/framepacer.cpp`, `gui/include/framepacer.h`), on by default
- **API:** `FramePacer(Release, Discard, interval_us, grid_interval_us)`, `Deliver`, `Push`, `SetFixedHoldUs`,
  `TakeStats`, `Loop`.
- **Order.** All frames of a session go through `Deliver`, also those decoded with a replaced reference after
  packet loss. A frame that skips the pacer would be shown before an older one that still waits in it.
- **Behaviour** (`FramePacerSchedule`, no thread or clock of its own). Frames are numbered, lost ones included. The
  frame of the last 20 that came through the network fastest tells when each frame was sent. Every frame is shown
  a fixed time (the hold) after that; one that comes later is shown at once.
  - The hold covers 90 % of the lateness of the last 240 frames plus 0.6 ms. It is at most 16.7 ms (12 ms at 30 fps), and
    never so long that frames wait more than 7 ms on average. It grows at once and shrinks by 0.25 ms per 30 frames.
  - Of several frames that are due, only the newest is shown. When the next one is overdue as well, the pacer waits up
    to 2 ms for it. At least 10 ms between two frames, at most two waiting.
  - Smooth 30->60 forces a hold of at least 4 ms.
  - **Wakeable sleep:** `FramePacer::Loop()` waits on a Windows high-resolution waitable timer together with an
    auto-reset wake event (`WaitForMultipleObjects`), and falls back to a wakeable `condition_variable` wait on
    other platforms, so new frames, hold reductions, or shutdown wake the thread immediately.
- **Before 2026-12-23** the clock restarted at the first late frame, so frames were shown at the time that one came plus
  the hold. `CHIAKI_EXP_PACER_LEGACY=1` brings that back. Simulated with arrivals like those in four session logs over
  the internet (5 x 60 s each, old -> new): average wait 7.6..8.6 -> 7.6..8.6 ms, longest wait 27 -> 20 ms, spread of the
  time between frames 9.6..14.9 -> 8.2..13.4 ms, gaps over 40 ms 12.7..27.0 -> 9.4..22.2 per 5 s. The cost: 4 to 5 more
  frames of 300 are left out, because a newer one is due already. Where most frames are a few ms late but few come in
  clumps, frames wait up to 2.5 ms longer, with Smooth 30->60 up to 2 ms, at 30 fps 0.5 ms; on a calm network they wait
  0.5 ms shorter.
- **Grid.** `grid_interval_us = 1e6 / stream_fps` (33333 us at 30 fps), the time between two frames of the console.
- **Built in** `QmlBackend::createSession`; `chiaki_exp_reload()` is called just before.
- **Logs:**
  - `Frame pacing: jitter grid <N> us`. It is logged before the session log is
    attached, so it only appears on stderr (`QT_FORCE_STDERR_LOGGING=1`).
  - `[latency] ... pacer_hold_ms= pacer_target_ms= pacer_drops=`.
- **No setting.** It is always on with the adaptive hold; `frame_pacing` and `pacer_hold_us` in an old store are
  ignored. Overrides: `CHIAKI_EXP_PACING`, `CHIAKI_EXP_PACER_HOLD_US`, `CHIAKI_EXP_PACER_LEGACY`.

### 1.3 Render chain (`QmlMainWindow::render()`)

The player has one switch, "Picture filters" (section 1.4), and a sharpness slider. Everything else is fixed.

| Picture filters | Luma scaler | Chroma | Deband | Antiring | Hooks |
|---|---|---|---|---|---|
| **On** (default) | lanczos (`CHIAKI_EXP_UPSCALER` overrides) | CfL, or the luma scaler with `CHIAKI_EXP_CHROMA_LANCZOS=1` (disables CfL) | on | 0.65 | CfL, then the detail filter |
| **Off** | spline16 | bilinear | off | 0 | none |

With RCAS as the detail filter, On took about 2.1 ms from 1080p to 1440p on an integrated GPU. On an Intel
Arc 140T (1080p to 1440p live PS5 stream, 2026-12-23), the 3-pass ZeroWave-43 filter measured 7.7 to 8.4 ms
in `gpu_render`. `CHIAKI_EXP_GPU_PASSES=1` logs per-pass cost on a live stream.
On an RTX 3070 it adds about 1.5 ms at 1440p and 3.0 ms at 4K (RCAS 0.2 to 0.5 ms), measured offline with
`scripts/zerowave/compare.py gpu` while other programs used the PC too.

- **Detail filter** (`DetailFilterFor` in `gui/src/picturelogic.cpp`). `render()` rebuilds the hook when the choice
  changes:
  - Sharpness 0 %: no filter.
  - ZeroWave-43 cannot be parsed, or libplacebo disables it while it runs: RCAS until the app is closed
    (`fallBackToRcas`). Logged once as `[upscale] ZeroWave-43 is not available: ...`. `CHIAKI_EXP_SHARPEN_MODE=rcas`
    chooses RCAS from the start.
  - The picture is enlarged in both directions: the whole of `ZeroWave43.glsl` (3 passes: luma, edge direction, kernel).
  - Not enlarged (1080p window or smaller): only the last pass of that file has work to do, shown as "ZeroWave 1:1
    detail". For an SDR stream whose transfer curve differs from the screen's, that pass is cut out by
    `ZeroWaveNativeShader` and runs alone: 3 GPU passes instead of 6 at 1:1, and the same picture to within
    2.5 of 1023 steps in an offscreen comparison.
  - Otherwise (HDR, the same curve on both sides as with `CHIAKI_EXP_SDR_PASSTHROUGH=1`, or stretched in one
    direction only) the whole file stays. Its LINEAR stage also clips colours below black and makes libplacebo scale
    HDR in linear light. Without it coloured edges differ by up to 18 of 1023 steps, and stretched HDR far more.
- **ZeroWave-43** (`gui/res/shaders/ZeroWave43.glsl`, MIT). Its header explains the passes. What matters elsewhere:
  - The kernel makes the brightness of every pixel from the stream's own pixels. The luma scaler still makes the
    colours, which the filter then sharpens a little. At 50 % sharpness its brightness is not used at all. At other
    strengths it is mixed in.
  - HDR10 (PQ) has its own path in the shader (`ZW_PQ`): any hook on LINEAR makes libplacebo scale HDR in linear light,
    which rings and shifts colours. There the filter makes the colours and the plain brightness from the stream itself, in PQ.
  - Its two weight tables are `//!TEXTURE`s, so parsing the file creates two textures of 1 KB on the GPU, and every
    rebuild of the hook makes new ones. The 1:1 pass on its own has none. The format has to stay `rgba16hf`: for `rgba16f`
    libplacebo compiles a compute shader on Vulkan first, and the first hook took 265 ms on an RTX 3070. With `rgba16hf`
    it takes 1 ms, and each later one 0.04 ms (measured with one table).
  - The hook may be destroyed while the GPU still draws with it: libplacebo counts the references of a texture on
    Vulkan. `~QmlMainWindow` destroys the hooks before the GPU device. An offscreen test with 200 rebuilds between
    unfinished frames gave no errors with Vulkan (also with its validation layer) and OpenGL.
  - The tables, and the small network that mixes them for each pixel, are fitted by `scripts/zerowave/fit.py`. Results
    and limits are in `scripts/zerowave/README.md`.
- **Scaler cache.** `render()` reads atomics filled by `refreshScalerCache()` on the GUI thread (`upscaler_cfg`,
  `chroma_lanczos`, `deband_wanted`, `sharpness_pct`). Slider changes are debounced by 250 ms.
- **RCAS** (`gui/res/shaders/RCAS.glsl`, MIT, from AMD FSR 1): output hook with an edge gate (smoothstep
  0.02..0.06 on the local luma range) and an overshoot clamp (`OVERSHOOT 0.05`, 4-neighbour range).
  - The `SHARPNESS` define is replaced at load time: `Settings::UpscaleSharpnessToRcasDefine(pct)` =
    `2 * (1 - pct / 100)`.
  - Default `kUpscaleSharpnessDefault = 50` (SHARPNESS 1.0). 100 % is SHARPNESS 0.0 (strongest);
    0 % loads no hook. The slider works the same way for ZeroWave-43.
  - Rebuild log: `[upscale] <filter> hook rebuilt|FAILED sharpness= define= parse_us=`.
- **CfL** (`gui/res/shaders/CfL.glsl`, MIT, based on Artoriuz's CfL_Prediction): a 2-pass CHROMA-stage
  chroma-from-luma hook with `SHIFT_X -0.5` for left-sited chroma.
  - Runs only when Picture filters is on, the chroma siting is left
    or unspecified (checked on chroma planes only) and the upscale factor is above 1.01x.
  - Load log: `[upscale] chroma-from-luma hook loaded|FAILED ...`.
- **Deband:** libplacebo `pl_deband_default_params`; removes banding in dark gradients of 8-bit SDR
  streams.
- **SDR passthrough:** for SDR on an sRGB swapchain the target transfer is set to BT.1886 (identity).
  Off by default; `CHIAKI_EXP_SDR_PASSTHROUGH=1` turns it on.
- **One picture per video frame.** Every picture costs the whole filter chain (about 7.5 ms on an integrated GPU), and a
  video frame that comes meanwhile waits for it. So while video runs, a change of the menu, a message or the statistics
  is drawn with the next video frame (`OverlayWaitUs` in `picturelogic.cpp`). It gets a picture of its own when no
  frame has come for 50 ms (20 ms while the menu or a dialog is open), and at once when the video has stood still for
  250 ms. `CHIAKI_EXP_OVERLAY_NOW=1` draws every change at once, as before 2026-12-23.
- **Waiting in `swap_call`** (p95 about 7 ms in logs) is libplacebo waiting while two pictures are unfinished on the GPU
  (`swapchain_depth` 2), so for the picture before. It happens when two pictures follow each other closely. Nothing is
  queued for the screen: `start_frame_block` stays at 0.01 ms.
- **Present throttle:** off while the frame pacer runs a session (every OS); `CHIAKI_EXP_THROTTLE=1` keeps it on.
- **HDR:** the target's primaries, transfer and contrast come from the screen. Only the peak can be chosen, as "HDR
  brightness" (`settings/display_target_peak`, 0 = Auto). A stored value that is not in the list is kept and shown.
  It is used only for HDR frames (`TargetPeakFor`): an SDR picture would get darker, with the row hidden.

### 1.4 Picture filters (Ctrl+R)
- `settings/picture_filters`, on by default. Settings, the F1 panel and Ctrl+R change the same stored value, and
  `QmlMainWindow::updatePictureFilters()` applies it to the running picture.
- **Old stores.** Without that key, `placebo_preset=fast` from an earlier version means Off and every other preset On.
  The old keys (`placebo_preset`, `sharpen_mode`, `balanced_*`, the `pl_render_params` set) are neither changed nor
  removed, so an older version still finds its own.
- Logs: `[display] picture filters on|off`.
- Overlay text: `QmlMainWindow::renderChainLabel()`, shown in the F2 "Picture" row. It names the scaler and the
  detail filter that really ran: the downscaler in a small window, "no scaling" at 1:1, "filters off: spline16".
- Other shortcuts: Ctrl+S stretch, Ctrl+Z zoom, Ctrl+M mute, Ctrl+O menu, F1 panel, F2 stats.

### 1.5 Window mode
- `settings/window_type`: Window, Fullscreen (default), Fullscreen zoomed or Fullscreen stretched
  (`applyStartupWindowSizing` in `gui/src/qmlbackend.cpp`). Old names for a window of a chosen size mean Window.
- **Window** opens where it was last, or in the size of the stream, made to fit the screen
  (`QmlMainWindow::showStreamWindow`). When the stream ends, a home window that was maximised is maximised again.
  "Reconnect to apply" leaves the window as it is.
- A stream started from the command line opens before the setting is read; there the flags decide.
- The pointer is hidden during a stream, except while the mouse works as a touchpad (`updateStreamCursor`).

### 1.6 Render log lines
- `[render] active: filters= scaler= chroma= antiring= deband= sigmoid= hooks=`: one line
  each time the active chain changes.
- `[upscale] sharpness= filter= define= scaler= chroma= deband=`: the plan, once per stream start.
  `filter=none define=off` at sharpness 0 %; `[upscale] picture filters off: spline16 only` with the filters off.
- `[colour] stream tags: range= space= trc= primaries= chroma_loc= fmt= -> placebo ...`. The first line of
  a session comes from a synthetic warm-up frame; the second shows the real stream.
- `[gpu_pass] stage=frame|blend ...`: only with `CHIAKI_EXP_GPU_PASSES=1`; dumps one frame's passes
  every 5 s.
- `[pipeline]`: every 5 s from `gui/include/pipelinestats.h` (avg/p95/max per stage and `gpu_render`);
  `frame_to_swap` is the time from a video frame leaving the pacer until its picture is handed to the screen;
  also feeds the F2 overlay.

### 1.7 Renderer start and recovery (`gui/src/qmlmainwindow.cpp`)
- **Marker.** `settings/vulkan_startup_pending` is set while Vulkan starts and, on Windows, for the first 15 s of
  every stream. A launch that finds it knows that the last run ended there.
- **Two strikes** (`PlanVulkanStartup`): such a launch adds one to `settings/vulkan_startup_failures`. The first
  time Vulkan is tried again and a dialog says so; the second time OpenGL is saved. On Windows only a stream that
  has shown its picture for 15 s resets the count, however late the first picture came. The menu does not, or a
  crash at every stream start would loop. Choosing a renderer or `--opengl` resets it too.
- **Menu texture** (`beginFrame`): Qt draws the menu and overlay into a texture that libplacebo hands over
  (`AfterQuickHoldFailure` decides what follows a failure).
  - Refused: the swapchain and the texture are rebuilt.
  - Submitted, but not finished within 5 s: nothing is drawn or rebuilt, and the app waits for the same hand-over
    again. The window handles its events between the waits. Rebuilding would freeze it for good, because
    `pl_swapchain_destroy` waits without a limit for everything submitted.
  - After three failures over at least 3 s the app restarts with OpenGL for that run. If the GPU still does not
    answer, the old process ends itself after 10 s (`endProcessSoon`), because its clean-up waits for the GPU too.
  - Not covered: a stall that libplacebo meets first, in `pl_swapchain_start_frame` or `pl_swapchain_swap_buffers`.
    Those waits have no limit and freeze the window.
- **Restarts** use `RestartEnvironment()` (`gui/src/restartenv.cpp`), which drops the variables meant for one run.

---

## 2. Intel extras (Windows, experiments, no setting)
Both are off and only start with their override; what an old store says about them is ignored.
- **`gui/src/intelvpp.cpp`:** Intel video super resolution and denoise through the D3D11 video
  processor: `CHIAKI_EXP_INTEL_VSR`, `CHIAKI_EXP_INTEL_DENOISE`, `CHIAKI_EXP_INTEL_SHARPEN`. The driver only
  engages super resolution at about 1.45x scale or more, so it does nothing for 1080p -> 1440p.
- **`gui/src/frameinterp.cpp`:** Smooth 30->60 (D3D11 compute block matching):
  `CHIAKI_EXP_SMOOTH=1`; forces d3d11va. It produced visible artefacts and is not
  recommended.

---

## 3. Display
- **Refresh match** (`gui/src/displayrefresh.cpp`, Windows; stubs elsewhere):
  `DisplayRefreshMatcher::Apply(native_window, stream_fps)` / `Restore()`.
  - Uses `ChangeDisplaySettingsEx` with `CDS_FULLSCREEN`, so Windows restores the rate even after a
    crash.
  - Picks the highest rate that is a multiple of the stream fps and not above the current rate (for
    example 144 -> 120 Hz). A rate one below a multiple counts as one, because Windows reports 59.94, 119.88 and
    239.76 Hz as 59, 119 and 239 (`RefreshFits`, the same rule as in `gui/src/qml/ui/SystemAdvice.js`).
  - Called from `QmlMainWindow::updateDisplayRefresh()`, also on `QWindow::screenChanged`.
  - Off: `settings/match_refresh` (default true) or `CHIAKI_MATCH_REFRESH=0`. Log:
    `[display] refresh match ...`. It fails with rc=-1 while Windows is locked (expected).
- **Sleep block** (`gui/src/systemdinhibit.cpp`, Windows): holds
  `SetThreadExecutionState(ES_CONTINUOUS|ES_SYSTEM_REQUIRED|ES_DISPLAY_REQUIRED)` for the session.
  A game controller does not reset the Windows idle timer. Logs:
  `[power] sleep and display-off blocked while streaming` / `[power] sleep allowed again`.
- **App background:** `gui/src/qml/ui/DitheredBackground.qml` with pre-dithered `bg_dither*.png` (a noise
  overlay cannot dither an already-quantised 8-bit gradient).

---

## 4. Audio (`gui/src/audioqueue.cpp`, `gui/src/streamsession.cpp`)
- **Entry point:** `StreamSession::PushAudioFrame` applies the volume (zero-copy at 100 %, reused buffer below
  100 %) and calls `AudioQueue::Push`; SDL's audio callback calls `AudioQueue::Pull` with a 10 ms device buffer.
  `AudioQueue::StartFill` uses pre-allocated buffers from `Open()` so the audio callback never allocates on the
  heap. `AudioQueue` knows neither SDL, Qt nor the clock.
- **Low-latency mode** (`settings/audio_low_latency`, default true; `CHIAKI_EXP_AUDIO_LOWLAT=0` plays everything as it
  comes, with a 30 ms device buffer):
  - **What is measured:** how late each frame is compared with the fastest one of the last 3 s. The queue plus that
    lateness is the delay the player hears. Unlike the queue alone it does not swing when packets come in clumps.
  - **Target:** the larger of the 97 % lateness of the last 3 s and the worst of the last 45 s minus 25 ms, plus one
    device period and 4 ms, at most 90 ms. A stall that did not come again counts for 10 s only: in the first session
    on the home Wi-Fi (2026-12-23) one of 183 ms kept the queue at 69 ms for 45 s, and it was 25 ms after that. A device that runs dry although the frame was in time gets up to 40 ms more.
  - **Device runs dry:** the last sound goes on, one period of its waveform repeated, and fades to silence within 50 ms.
    The late frames that then come in a burst are skipped down to the target, so a stall leaves no delay behind.
    Every join is a 2.5 ms crossfade.
  - **The way gets longer** (the last 20 frames all 20 ms late or more, and the device ran dry): those 20 are the new
    measure, so that the queue fills again at once and not when the old frames are 3 s old.
  - **Any other excess** is played 1 % faster, 2 % from 5 ms on (17 and 34 cents higher).
- **Why these numbers:** `AudioQueueSelfTest` runs both sets of rules through simulated networks that have the gap
  percentiles of four logged sessions away from home, and through calm, drifting and rarely stalling ones. The old rules
  give the same average queue there as the logs did. Per 5 s away from home:

  | | queue avg / p95 | dropouts (silence) | silence | filled | skipped |
  |---|---|---|---|---|---|
  | `legacy` | 100 / 170 ms | 0.44 | 30 ms | - | 20 ms |
  | now | 67 / 88 ms | 0.26 | 24 ms | 28 ms | 45 ms |

  The cost: gaps in the real sound, filled or not, go from 0.44 to 1.0 per 5 s. The queue level alone gives no such gain:
  without the filling, any rule that waits less has more dropouts. Removing whole waveform periods instead of playing
  faster was tried and made no difference, because skipping after a gap already removes nearly everything.
- **`CHIAKI_EXP_AUDIO_QUEUE=legacy`:** the rules before that. A minimum level of `min(45, 1.2 * peak gap - 10)` ms, a
  margin that grows by 10 ms when the device runs dry, a 10 ms frame dropped at most every 100 ms, faster playing only
  after 30 s without a gap of 40 ms, and silence in every gap.
- **Log every 5 s:** `[audio] frames= frame_ms= queued_ms avg/min/max arrival_gap_ms p50/p95/max starved= filled_ms=
  silent_ms= trimmed= caught_up_ms= device_buffer_ms= queue_target_ms=`. `starved` counts the times the device found too
  little, `trimmed` the skipped frames. `queue_target_ms` is for the delay above, so on a bursty network `queued_ms avg`
  is lower.
- **Opening the device:** `InitAudio` runs for an audio header from the console; only the first one of a
  session applies "mic on at start". `OpenAudioOut` opens the device, also for a changed setting or a lost
  device, and never touches the microphone. `audio_out_device_name` stays the wanted device while the
  system default stands in for it. When to reopen is decided in `gui/src/deviceplan.cpp`. A device that
  comes back is tried for about 14 s, beside the default, which plays until it opens.
- **Threads:** the GUI thread opens and closes the device under `audio_out_mutex`. `PushAudioFrame` runs on
  the network thread, only tries that mutex and drops the frame if it is taken. SDL's audio callback must never
  take it, because closing the device waits for the callback.
- **Microphone:** `MicState` in `gui/src/deviceplan.cpp` holds what the player wants and decides what the console is
  told. While the connection is lost, mute only changes the player's choice: no device is opened and nothing is sent.
  Every connection starts muted, so the new one is told again when the microphone should be on.
- **Haptics device:** the same pattern with `haptics_output_mutex`. `PushHapticsFrame` must not touch the
  `controllers` map (GUI thread); it reads `rumble_from_haptics_target`, set by `UpdateGamepads`. When a
  controller leaves, `PlanHaptics` decides which haptics stay. Only one pad plays them at a time.
- **Haptics:** `[haptics]` log. The gate is 3000 (`CHIAKI_EXP_HAPTIC_GATE`) and the game's rumble events are on
  (`CHIAKI_EXP_RUMBLE_EVENTS`); neither has a setting.
- **Vibration strength** (`settings/vibration_strength`, 0-400 %, default 100; `gui/include/vibration.h`) scales
  everything that vibrates: haptics over USB, Bluetooth and on the Steam Deck, rumble made from haptics, and the game's
  own rumble events. 0 % is silent. Adaptive triggers are not vibration and do not follow it.
  - Without that key, the old ones are combined on read (`Vibration::FromOldSettings`): `haptic_override` times
    `bt_haptics_gain`, at most 400 %; with both at their default, `rumble_haptics_intensity` as a factor.
  - A change during a stream sends the game's last rumble again, because the game itself sends only changes.

---

## 5. Input
- **`gui/src/controllermanager.cpp`:** precise 2 ms poll timer (upstream 4 ms). Log every 5 s:
  `[input] poll_interval_ms p50 p95 max polls controller_events event_age_max_ms`.
- **Touchpad:** `settings/touchpad_clicks_only` (default true): only physical clicks reach the console.
  Log: `[input] DualSense touchpad: clicks only`.
- **Bluetooth haptics** (`gui/src/dualsensebthaptics.cpp`): HID report 0x32 at 3 kHz through SDL_hid.
  Key `settings/bt_haptics` (true), override `CHIAKI_EXP_BT_HAPTICS`; `CHIAKI_EXP_BT_HAPTICS_GAIN` comes on top of
  the vibration strength. Log `[bt-haptics]`. The report layout follows
  SAxense (protocol reference only, see `THIRD-PARTY.md`).
- **Controller shortcuts** (stream menu, D-pad as touchpad): up to four buttons each, and four times "Not used" is off.
  An old `stream_menu_enabled=false` or `dpad_touch_enabled=false` reads as four times "Not used"; choosing a button
  then switches the shortcut on (`GetShortcutButton`, `SetShortcutButton` in `settings.cpp`).
- **Keyboard and mouse** (`gui/src/kbmbindings.cpp`, `gui/src/kbminput.cpp`, `gui/src/rawmouse_win.cpp`).
  Log `[kbm]`.
  - `settings/keyboard_enabled` defaults to false; the one-time flag `settings/kbm_off_default_migrated`
    turned it off for existing installs.
  - Bindings are stored as `key:<scancode>` or `qtkey:<n>`, plus mouse and wheel inputs, each with hold,
    toggle or turbo mode. Presets: gaming (default), classic, custom. Gaming also has the arrow keys, Enter and
    Backspace of the former menu preset, which reads as gaming. A vehicle layer is toggled with Caps Lock.
  - Mouse aim uses Raw Input on Windows (full stick at 2400 counts/s, 4 ms tick). Elsewhere it warps the
    cursor, which Wayland compositors do not allow.
  - Other keys: `kbm_bindings`, `kbm_preset`, `kbm_vehicle_bindings`, `kbm_vehicle_toggle`, `mouse_aim`,
    `mouse_sensitivity`, `mouse_boost`, `mouse_invert_y`, `mouse_anti_deadzone`.
  - Fixed: 8 ms of smoothing, a straight curve, the same speed up and down as sideways, half speed while walking, and a
    click in the picture captures the mouse.
- **`lib/src/feedback.c`:** gyro and accelerometer values are clamped before the uint16 cast (fixes sign
  flips on fast movements).

---

## 6. Network library (`lib/`)
- **FEC-aware reorder queue** (`lib/src/takionvideoqueue.c`), default:
  - API: `chiaki_takion_video_queue_init/fini/flush/push/next_timeout_ms`.
  - Rule A (`dispatch_ahead`): packets of the gap's own frame are released early.
  - Rule B (`skip_rebuildable_frame`): when FEC can already rebuild a frame, its missing packets are
    skipped once the next frame is complete and 2 ms have passed.
  - Removes a stall of roughly one frame per isolated lost packet in simulation.
  - Mode chosen in `lib/src/takion.c`. `CHIAKI_EXP_REORDER_LEGACY=1` restores the old in-order queue with
    a 16 ms hold. Logs: `[reorder] video reorder mode: ...`, then periodic
    `[reorder] early_releases held_ms_saved timeouts rebuildable_skips dropped`.
  - After an outage in which the 16-bit packet index moved on by more than half its range, new packets look
    old. When nothing usable came for 500 ms, a packet more than 64 behind therefore starts the queue again
    (both modes) instead of being dropped. The picture then returns with the first new frame, or up to 500 ms
    later if some old packets still arrive after the outage, because the 500 ms count from the last of them.
  - Side effects: "attempting FEC" lines can appear without real loss, and reordering more than 2 ms late
    counts as loss.
  - Each gap waits 16 ms from when the first packet behind it arrived, so the waits of several gaps run at the same
    time. The queue has 1024 places: with fewer, packets that had arrived were pushed out.
  - Tests: `test/takionvideoqueue.c`, suite `/chiaki/takion_video_queue` in `chiaki-unit`.
  - Not yet verified under real packet loss.
- **`lib/src/frameprocessor.c`:** units that arrive after an FEC rebuild are only counted; missing-unit
  warnings are merged into one line per frame. `lib/src/videoreceiver.c` (`send_corrupt_once`)
  deduplicates CORRUPTFRAME ranges.
- **Congestion wrap fix** (`lib/src/packetstats.c`): `seq_diff = (ChiakiSeqNum16)(seq_max - seq_min)`,
  plus a guard in `congestioncontrol.c`; `push_seq` now runs under the mutex. The old code reported very
  high loss to the console on every 16-bit audio sequence wrap (about every 10 minutes). Inherited from
  upstream.
- **`lib/src/congestioncontrol.c`:** report interval from `CHIAKI_EXP_CC_MS`; adds
  `chiaki_congestion_control_get_totals()` (received and lost totals) for the adaptive bitrate. Log
  `[netquality] congestion report interval`.
- **`lib/src/videoreceiver.c`:** `[netframe]`; `[qp]` slice QP and frame type via `lib/src/qpdiag.c`;
  `[netquality] stream SPS: ...` (codec profile and level); `[esdump]` with `CHIAKI_EXP_DUMP_ES=1`
  (writes `remoteplay_dump/stream-<ts>.hevc|.h264` in the temp directory).
- **`lib/src/takion.c`:** socket receive buffer `TAKION_SOCKET_RCVBUF` = 4 MB (upstream used `a_rwnd`,
  about 100 KB).
- **`lib/src/streamconnection.c`:** calls `chiaki_exp_reload()` and logs the active switches as
  `[netquality] experiment NAME=VALUE`; aggregates connection-quality samples into
  `[netquality] ps_target_kbps= received_mbps= ... rtt= loss=` (note: `ps_target_kbps` is in bit/s).
- **Lost connection** (`lib/src/streamconnection.c`): the heartbeat loop checks every second whether any
  packet with a valid MAC came from the console (`takion->packets_received`), not whether video did: a
  console with a still picture acknowledges our heartbeats. It logs a warning after 3 s of silence and ends
  the stream after 30 s (`lost_after_ms`, LAN and PSN alike), because the console gives up after 30 s too and
  a shorter outage may recover. It counts ticks, not time, so a PC that wakes from sleep gets the full limit.
  - `stream_connection->lost` is also set when Takion's socket fails while streaming. The session then ends
    with `CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST`; a console that says goodbye keeps `REMOTE_*`.
  - Except when it says so within 5 s of an outage of half `lost_after_ms` or more, by the clock: then the console had
    given up on us, and that is a loss too. Seen on a PS5 on 2026-12-23 (this app frozen for 25 s, the console says
    "Server shutting down" one second after it runs again). Nobody pressed anything, so the app connects again.
  - `chiaki_stream_connection_get_silence_ms()` gives the length of the current outage. The player sees it as
    described under "No data" in section 9.
  - The stream then connects again, see "Reconnecting" below.
  - Not measured on a real console: how long it may pause its acknowledgements, and whether picture and input
    really recover after 10 to 25 s.
- **Reconnecting on the home network** (`StreamSession::HandleQuit`): after `STREAM_CONNECTION_LOST` the same session tries again every
  3 s for 45 s (`chiaki_session_should_retry` in `session.h` decides, also for the first connection, which gets 20 s).
  Never after the console ended the stream itself. Over PSN hole punching has to start anew, see below.
  - A connection that breaks again within 60 s shares the window of the loss before it, so a stream that comes and
    goes ends after a while. Only the time without a connection uses up the window (`ChiakiReconnectWindow`), not the
    30 s of silence before a loss is reported. When the window is over, the session quits with
    `STREAM_CONNECTION_LOST`; what the last attempt failed with is in the log.
  - `StreamSession` stays the same object: window, decoder, last picture and session log are kept. `connected` is
    false and `reconnecting` true meanwhile. Connecting, quitting and the PIN are handled on the GUI thread, in the
    order of the library's events, so Cancel, closing the window and sleep only need `Stop()`.
  - `ReleaseAfterLoss` lets go of what the console had switched on: rumble, trigger effects, queued haptics, its
    keyboard, the mouse capture. `chiaki_ffmpeg_decoder_stream_interrupted` makes the timestamps skip the pause,
    because the frame queue (direct frame mapping off) would take all later frames for late ones.
  - A login PIN that let the player in is kept in memory for as long as the session exists and sent once per attempt.
    If the console refuses it, the player is asked. Waiting for the player has no time limit.
  - Not measured on a real console: how long it reports "in use" after a loss, and whether games send their trigger
    effects again.
- **Reconnecting over PSN** (`PsnReconnect` decides, `QmlBackend` does the work): the same causes as at home, and
  "Reconnect to apply". Every attempt is a new `StreamSession` with a new hole punch, so the last picture is gone and
  every attempt has its own session log.
  - At most 5 attempts, after pauses of 3, 5, 10, 15 and 20 s, because the console may say for some seconds that
    Remote Play is in use. A stream that is lost within 90 s of connecting shares the attempts with the loss before it.
  - Each attempt first refreshes the PSN sign-in, which also shows whether the internet is there. Without it the app
    asks again every 5 s for 2 minutes, and that uses up no attempt. An expired sign-in or a console that needs an
    update ends it at once.
  - `QmlBackend::reconnecting` stays true until a session is connected, so the stream view stays open and the overlay
    keeps the input (`grab_input`) from one session to the next. `connectProgress` has `reconnect` ("lost" or
    "apply"), `attempt`, `maxAttempts` and `offline` for it. Cancel, Back and closing the window all go through
    `cancelConnect()`, and `connect_generation` stops what was still waiting. Discovery stays off meanwhile.
  - The login PIN that let the player in goes along in memory only.
  - Taking down the old hole punch talks to PSN and the router. That runs on a thread of its own, because without
    internet it may take 20 s, and the next connect over PSN waits for it (`StreamSession::PsnCleanupRunning`), for at most 30 s.
  - The library says CANCELED also when the console or PSN breaks the hole punch off. `PsnConnectResult` tells that from
    a cancel by the player or sleep, so that it counts as a failed attempt.
  - `session.c` gives back `state_mutex` while it makes the data offer and punches the data hole, and
    `chiaki_session_stop()` cancels the punch, which looks for that every half second. Before, Cancel at that moment
    froze the window until the punch was over.
  - Tested on a PS5 on 2026-12-23: the first try after a pause of 3 s worked, and the picture was back about 25 s after
    the loss was noticed. A connect over PSN took 18.4 to 21.4 s.
- **Calls from outside the connection** (`lib/src/streamconnection.c`): microphone sound, IDR requests and the
  lost-frames counter come from threads of the app. They go through `chiaki_stream_connection_send_mic_packet`,
  `_request_idr` and `_get_frames_lost_total`, which hold `feedback_sender_mutex` and return
  `CHIAKI_ERR_DISCONNECTED` when no stream runs, because Takion, its keys and the receivers are freed then.
- **`lib/src/takion.c`:** `chiaki_takion_connect` also resets `key_state`; a second connection on the same
  session would otherwise fail every MAC check once the first one had received more than 2 GB.
- **`lib/src/discovery.c`:** a receive error caused by one packet (on Windows a refused ping or a packet
  longer than the buffer) is skipped; it used to end the discovery thread.
- **`lib/src/thread.c`:** on Windows a join closes the thread handle, so a thread can only be joined once.
- **`lib/src/ctrl.c`:** logs the RP-Server-Type bytes at verbose level.
- **`lib/src/takion.c`:** SO_RCVBUF is best effort (4 MB, halved on failure); logs
  `[netquality] socket rcvbuf requested=N effective=M`.
- **Choosing the route:** `Settings::AutomaticRoute` decides, `QmlBackend::automaticServer` carries it out. Play uses the
  address when the console answers, except over Tailscale: then it uses PSN, if the player is signed in and the account
  has the console. A saved private address that does not answer 3 s into the search counts as away too. Why: on the one evening both were measured, the detour through a home PC on Wi-Fi gave 23 % late
  frames, PSN 0.5 %. A forwarded port is used as before.
  - **At home** means that the console answered a broadcast on this network (`DiscoveryManager::AnsweredBroadcast`), now
    or within the last minute of searching. The address does not tell: on a PC with Tailscale, a `/32` route to the
    console makes `RouteKind` say "tailscale" although the console is in the same room. Never PSN then, also not for
    Try again right after a stream, before the search has found the console again. Windows still sends that stream
    through Tailscale (the sockets are not bound to an adapter), so the stream panel says Away and the card menu "saved
    address". A PC that wakes up forgets the minute, because it may be somewhere else.
  - `settings/use_tailscale` (Settings > Advanced, off) brings back Tailscale as the first choice, and its rows in the
    card menu. While it is off, no page mentions Tailscale; `routetext.test.mjs` checks that. Two exceptions: the stream
    panel names the way a running stream takes, and after a failure over PSN the error screen offers Tailscale when the
    console answers that way (`tailscaleHostId`).
  - The card menu also offers the ways by name (`ui/RouteText.js`, `connectRoutes` / `connectToHostVia`). Try again keeps
    a chosen way and decides anew otherwise.
  - Play waits up to 10 s for the console list from PSN when it is still loading, and auto-connect gives the home network
    and PSN 5 s before it uses a Tailscale address.
- **PSN connect** (ported from other forks):
  - `lib/src/session.c`: over PSN, waits for the control Login success instead of a 10 s Session-ID
    timeout. If the RUDP connection or the registration cannot be started, the session quits at once with
    `CHIAKI_QUIT_REASON_PSN_REGIST_FAILED`.
  - `lib/src/remote/holepunch.c`: asynchronous UPnP (`upnp_wait_discovery` /
    `chiaki_holepunch_upnp_finish`); `state_cond` uses broadcast. It `#define`s `CURLSSLOPT_SCHANNEL_AIA`
    if the curl headers lack it.
  - Asks only for routers, 1 s for each of two types. `upnpDiscover()` waits 2 s for each of four types: without a
    router that answers, the offer took 5.7 s of a connect of 21.4 s (PS5, 2026-12-23), now 1.9 s of 18.4 s. Cancel
    ends the wait.
- **PSN connect, waits** (`lib/src/remote/holepunch.c`, checked against a fake console in `test/holepunch.c`):
  - After the console answered, a hole waits for 1 s without a request from it, before we send ACCEPT. Upstream waits
    that second again after ACCEPT. Here the second wait only answers what came meanwhile, and lasts 1 s only if
    something did. Tries (20, 0.5 s apart) and time limits are upstream's: a slow network loses nothing.
    What follows starts a second earlier, so it waits a second longer: registration sends RUDP INIT 4 times, not 3, and
    the Session Id has 6 s after the data hole, not 5.
  - `chiaki_rudp_select_recv` skips a hole punching packet that comes after that, else it would cost a try.
    `chiaki_rudp_recv_only` (ctrl thread) gives an empty message for it, else its bytes could end the session.
  - The connect no longer fetches the session state from PSN after each step; the answer was only logged.
  - `http_begin` / `http_end`: requests to web.np.playstation.com share one curl handle and so one connection. A second
    thread that sends at the same time gets a handle of its own.
  - `[psn] connect timing (ms)`: one line per connect with the time of each step since the step before it, `-` when it
    was not reached. Written when the data connection is there, or when a failed connect is cleaned up. `first_packet=0`
    means the console was already asking before we listened. `connections` above 1 means that the server did not keep
    the connection open or two threads sent at once. What follows (Session Id, Senkusha, stream) has lines of its own.
- **`gui/src/main.cpp` (Windows):** `timeBeginPeriod(1)`, EcoQoS power throttling off, above-normal
  process priority; Takion and feedback threads HIGHEST, send, congestion, crypt and ctrl threads
  ABOVE_NORMAL. `quick_sem_value` is no longer reset on swapchain resize (`qmlmainwindow.cpp`).

These library changes are also active in the Android and Switch front-ends, which were not tested.

### 6.1 Network around the stream (`gui/src/networkwatch.cpp`, Windows)
`NetworkWatch::start()` runs beside the sleep block when a session starts, `stop()` in `teardownSession()`. Everything
happens on a low-priority thread of its own; neither call waits for it. At the end of the app it is waited for, about
as long as one ping, at most 1 s.
- **Wi-Fi mode:** asks every connected Wi-Fi adapter for media streaming mode (`WlanSetInterface`), as Moonlight does.
  **Not a proven fix here**: on the PC it was tried on, the round trip to the router was the same with and without it.
  - Windows documents the mode as on while at least one client asks for it, and off again when the adapter disconnects.
    So closing the handle ends it (checked with a second client: back within 0.3 s), also after a crash, and the
    request is repeated every 30 s.
  - Background scans stay on: turning them off gave nothing measurable, and a laptop that is carried around would stay
    on a far access point for longer.
  - `wlanapi.dll` is loaded at run time, because some editions of Windows lack it. Never query the current connection,
    networks or a scan: Windows 11 asks the player for the location permission then.
  - Log, when it changes: `[wifi] streaming mode on`, or why not.
- **Router ping:** five times a second to the router the stream meets first, every 5 s
  `[wifi] router_rtt_ms p50= p95= max= lost= n= link=wifi|cable|mobile`. With Tailscale or another tunnel that is the
  router of the network under it, never the tunnel (`OuterAdapter`).
  - Reading it: high p95 and max together with late frames (`[netframe] gap_ms`) means the Wi-Fi here holds packets
    back. Low while the frames come in bursts means the cause is further away: the internet line, Tailscale, or the
    console's side.
  - `lost` is no answer within 0.3 to 0.5 s, because Windows rounds the time limit. `lost` equal to `n` all the time is a
    router that does not answer pings. Whole milliseconds, measured by Windows and not by the thread.

---

## 7. Adaptive bitrate and Home/Away (`gui/src/adaptivebitrate.cpp`, `gui/src/qmlbackend.cpp`)
- **Pure logic:** `AbrEvaluate`, `AbrIntervalPlausible` (rejects counter wrap), `AbrStoredRejectReason`,
  `AbrConfirmsStored`, `AbrSelfTest`. Lowers the bitrate only on repeated loss that correlates with high
  bitrate, and steps back up x1.3 after clean sessions. It decides when a session ends; the running stream
  is never changed. Floor 30000 kbps (20000 after heavy loss), but 6000 (4000) when the maximum is 50000 or
  less, or when the session already ran at 30000 or less (then at most down to 40 % per session).
- **Away starts low:** with nothing stored, Away asks for `AbrStartKbps` (20000, or the maximum if that is less) and
  goes up x1.3 per clean session of 2 minutes. Once the maximum is reached it is stored as well, or the next
  session would start low again. Home starts at the maximum.
- **Samples:** `AbrSampler`, one per second. The first 15 s and the last 5 s of a connection are not counted. Seconds
  4 to 15 are kept apart (`early`) and only used for heavy loss in a session of under 2 minutes: a player whose
  picture breaks up quits before the normal rules have enough to go by. When the
  connection is lost, `interrupted()` treats the next one the same way, so the outage does not lower the bitrate.
- **Settings keys:** `settings/auto_bitrate_local` (false), `settings/auto_bitrate_remote` (true),
  `settings/abr_<local|remote>_*` (stored state), `settings/location_mode` (0 auto, 1 Home, 2 Away),
  `settings/last_location`, `settings/stream_profile_{local,remote}_ps5` (`recommended` / `fps30` /
  `stable`), `settings/bitrate_{local,remote}_ps5`, migration flag `settings/home_away_migrated`.
- **Profile tables:** `gui/src/qml/ui/StreamProfiles.js` must stay in sync with `stream_profile_table` in
  `settings.cpp`.
  - recommended = 1080p60 HEVC, 120000 kbps for Home and 50000 for Away, adaptive bitrate on for Away only.
  - fps30 = 1080p30 HEVC, same bitrates, adaptive bitrate on for Away only.
  - stable = 1080p60 HEVC, 30000 kbps for Home and 8000 for Away, adaptive bitrate on for both.
- **Session-start logs:** `[location] Home|Away (reason, mode N)` and
  `Adaptive bitrate [Away]: cap X, stored Y -> requesting Z`.
- **Settings group `experiment/`:** keys `min_bw`, `rtt`, `bw_loss`, `enc_profile`, `adaptive`, `cc_ms`,
  `min_fps` are pushed with `chiaki_exp_set` in `QmlBackend::createSession`. Log:
  `Stream experiment k = v`. There is no UI for them.

---

## 8. Experiment switches (`CHIAKI_EXP_*`)

- **Code:** `lib/src/launchspec.c`, `lib/include/chiaki/launchspec.h`.
- **Table:** 32 slots (cleared names keep their slot for the process lifetime); names and values are at most 31 characters. Each entry is `{name, value, from_file}`.
- **`chiaki_exp_set(name, value)`:** used by the GUI; these entries survive a reload.
- **`chiaki_exp_get(name)`:** looks in the table first, then falls back to `getenv(name)`, so every switch
  can also be set as an environment variable.
- **`chiaki_exp_reload()`** reads the file the GUI sets with `chiaki_exp_set_file()` at start
  (`QStandardPaths::AppDataLocation` on Windows = `%APPDATA%\Chiaki\Chiaki\chiaki_exp.txt`,
  `AppConfigLocation` elsewhere). Without a path: the Windows default above, no file elsewhere.
  The table is guarded by a static lock; a value is only rewritten when it changed.
  - Format: one `NAME=VALUE` per line. A line starting with `#` is skipped (no trailing comments); the
    value ends at the first whitespace; the last line for a key wins.
  - File entries override values set by the GUI. A key removed from the file disappears at the next
    reload.
  - Reloads happen at stream start (`streamconnection.c`, `streamsession.cpp`, `qmlbackend.cpp` before
    the pacer is built).
  - The QML side has its own cache: `QmlSettings::reloadExperimentOverrides()` runs at startup and when
    Settings or the F1 panel opens; QML reads `Chiaki.settings.experimentOverride(key)` (file, then
    environment).
- **Effective values:** runtime code uses `Settings::GetEffective*()`; a non-empty switch beats the
  stored setting. QML rows with `overrideKey:` show an "overridden by chiaki_exp.txt" state
  (`gui/src/qml/ui/SettingRow.qml`, `gui/src/qml/stream/StreamPanel.qml`).
- **Windows cmd note:** `echo X=0>>file` drops the `0` (cmd reads `0>>` as a handle redirect); write
  `>>"file" echo X=0` instead.

### 8.1 Full table

| Switch | Effect | Default when unset | Where |
|---|---|---|---|
| `CHIAKI_EXP_MIN_BW` | LaunchSpec minBandwidth | library: 0 (as upstream); the GUI sets the requested bitrate for PS5 | `lib/src/launchspec.c`, `gui/src/qmlbackend.cpp` |
| `CHIAKI_EXP_RTT` | LaunchSpec rtt | `launch_spec->rtt` | `launchspec.c` |
| `CHIAKI_EXP_BW_LOSS` | LaunchSpec loss string | `"0.001000"` | `launchspec.c` |
| `CHIAKI_EXP_MIN_FPS` | appSpecification minFps | 30 | `launchspec.c` |
| `CHIAKI_EXP_MAX_FPS` | maxFps override | from the profile | `launchspec.c` |
| `CHIAKI_EXP_ENC_PROFILE` | encoder profile string | `"hw4.1"` | `launchspec.c` |
| `CHIAKI_EXP_ADAPTIVE` | adaptiveStreamMode | `"resize"` | `launchspec.c` |
| `CHIAKI_EXP_WIDTH` / `_HEIGHT` | custom resolution request | from the profile; the console refused 2560x1440 in testing | `launchspec.c` |
| `CHIAKI_EXP_RES_LIST` | `1440` or `2160`: offer a high resolution plus a 1080p fallback | off (experimental) | `launchspec.c` |
| `CHIAKI_EXP_RES_LIST_SCORE2` | score of the 1080p fallback entry | 5 | `launchspec.c` |
| `CHIAKI_EXP_CC_MS` | congestion report interval, 10..1000 ms | 200 | `lib/src/congestioncontrol.c` |
| `CHIAKI_EXP_REORDER_LEGACY` | `1` = old in-order queue with a 16 ms hold | off | `lib/src/takion.c` |
| `CHIAKI_EXP_DUMP_ES` | `1` = dump the elementary stream to the temp directory | off | `lib/src/videoreceiver.c` |
| `CHIAKI_EXP_WIFI_MODE` | `0` = do not ask Windows for the Wi-Fi streaming mode (section 6.1) | on | `gui/src/networkwatch.cpp` |
| `CHIAKI_EXP_NET_WATCH` | `0` = no router ping (section 6.1) | on | `gui/src/networkwatch.cpp` |
| `CHIAKI_EXP_PACING` | frame pacer on (non-zero) or off | on | `Settings::GetEffectiveFramePacing` |
| `CHIAKI_EXP_PACER_HOLD_US` | fixed jitter hold, 0..20000 us | 0 (adaptive) | `GetEffectivePacerHoldUs`, `framepacer.cpp` |
| `CHIAKI_EXP_PACER_LEGACY` | `1` = the pacer's rules before 2026-12-23 (section 1.2) | off | `framepacer.cpp` |
| `CHIAKI_EXP_OVERLAY_NOW` | `1` = menu and statistics changes get a picture of their own while video runs (section 1.3); read when the window opens | off | `qmlmainwindow.cpp` |
| `CHIAKI_EXP_UPSCALER` | libplacebo filter name while Picture filters is on; antiring is then 0.35 for spline16 and 0.6 for others | lanczos | `GetEffectiveUpscaler` |
| `CHIAKI_EXP_CHROMA_LANCZOS` | `1` = the luma scaler also for chroma; disables CfL | off | `GetEffectiveChromaLanczos` |
| `CHIAKI_EXP_DEBAND` | `1` on, other values off | on | `GetEffectiveDeband` |
| `CHIAKI_EXP_SHARPEN_MODE` | detail filter, `zerowave` or `rcas` | `zerowave` | `GetEffectiveSharpenMode` |
| `CHIAKI_EXP_EXTRA_HOOK` | one more mpv/libplacebo `.glsl` file after the others: a path, or a name in `shaders` of the data folder | none | `qmlmainwindow.cpp` |
| `CHIAKI_EXP_SMOOTH` | `1` = Smooth 30->60 (section 2) | off | `GetEffectiveSmoothFrames` |
| `CHIAKI_EXP_INTEL_VSR` | Intel super resolution, 0..2 (section 2) | 0 (off) | `GetEffectiveIntelVsrMode` |
| `CHIAKI_EXP_INTEL_DENOISE` / `_SHARPEN` | Intel noise reduction and sharpening, 0..100 | 0 (off) | `GetEffectiveIntelDenoise`, `GetEffectiveIntelSharpen` |
| `CHIAKI_EXP_UPSCALE_SHARPNESS` | 0..100, in steps of 5 | `settings/upscale_sharpness` = 50 | `GetEffectiveUpscaleSharpness` |
| `CHIAKI_EXP_SDR_PASSTHROUGH` | `1` = BT.1886 identity for SDR | off | `qmlmainwindow.cpp` |
| `CHIAKI_EXP_THROTTLE` | `1` = keep the present throttle without a frame mixer | off | `qmlmainwindow.cpp` |
| `CHIAKI_EXP_GPU_PASSES` | `1` = `[gpu_pass]` lines every 5 s | off | `qmlmainwindow.cpp` |
| `CHIAKI_EXP_STATS_WIDGET` | `1` = old stats widget as a fallback | off | `gui/src/qml/StreamView.qml` |
| `CHIAKI_EXP_AUDIO_LOWLAT` | `0` = no queue rules, everything plays as it comes, 30 ms device buffer | `settings/audio_low_latency` = true | `GetEffectiveAudioLowLatency` |
| `CHIAKI_EXP_AUDIO_QUEUE` | `legacy` = the queue rules up to 2.2 (section 4); read when the audio device opens | the new rules | `StreamSession::OpenAudioOut` |
| `CHIAKI_EXP_BT_HAPTICS` | Bluetooth haptics on or off | `settings/bt_haptics` = true | `GetEffectiveBtHaptics` |
| `CHIAKI_EXP_BT_HAPTICS_GAIN` | 0.1..4.0, on top of the vibration strength | 1.0 | `GetEffectiveBtHapticsGain` |
| `CHIAKI_EXP_HAPTIC_GATE` | 0..60000 | 3000 | `GetEffectiveHapticGate` |
| `CHIAKI_EXP_RUMBLE_EVENTS` | the game's rumble events on or off | on | `GetEffectiveRumbleEvents` |
| `CHIAKI_EXP_IDR_ON_FEC_FAILURE` | `1` = ask the console for a new picture when a damaged frame cannot be repaired | off | `GetEffectiveIdrOnFecFailure` |
| `CHIAKI_EXP_DEFERRED_SWAP` | `1` = present from a thread of its own (Vulkan) | off | `GetEffectiveDeferredSwap` |
| `CHIAKI_EXP_FRAME_QUEUE` | `1` = frames go through libplacebo's queue; read when the window opens | off (straight to the renderer) | `GetEffectiveFrameQueue` |
| `CHIAKI_EXP_FRAME_MIXER` | libplacebo frame mixer by name, for example `oversample`; only with `CHIAKI_EXP_FRAME_QUEUE=1` | `none` | `GetEffectiveFrameMixer` |

### 8.2 Other switches
- **Read through `chiaki_exp_get`** (file or environment):
  - `CHIAKI_VK_DECODE=1`: Vulkan video decode on Intel with the "auto" decoder, until it loses the device (section 1.1).
  - `CHIAKI_VK_DECODE_H264=1`: lifts the H.264 guard (not recommended).
  - `CHIAKI_D3D11_VK_BRIDGE`: turns the bridge off (`0`) or on, whatever `d3d11_vk_bridge` says.
  - `CHIAKI_SETTINGS_SELFTEST=1`: see section 10.
  - `CHIAKI_UPDATE_REPO=owner/repo`: the repository the updater asks, for local builds, which have none of their own.
- **Environment only:**
  - `CHIAKI_TEST_STORE=1`, `CHIAKI_TEST_SETTINGS`: see section 10.
  - `CHIAKI_RCAS_SELFTEST`, `CHIAKI_ABR_SELFTEST=1`, `CHIAKI_MATCH_REFRESH=0`.
  - `CHIAKI_VERBOSE_LOG_NOISE=1`, `CHIAKI_ENABLE_PENDING_OVERFLOW=0`, `CHIAKI_TEST_QUEUE_DEPTH`.
  - `CHIAKI_FORCE_VULKAN_FALLBACK` and `CHIAKI_FORCE_VULKAN_FALLBACK_REASON`: set internally on relaunch.
  - `CHIAKI_UPDATE_TRIAL`, `CHIAKI_UPDATE_NOTICE`: set by the updater for the process it starts (section 9.2).
  - `CHIAKI_DEFAULT_THREADS`, `FRAMEINTERP_PROFILE`, `QT_FORCE_STDERR_LOGGING=1`.

---

## 9. Settings and QML UI
- **Settings window:** `gui/src/qml/SettingsDialog.qml` is a shell with a sidebar and search
  (`gui/src/qml/settings/SettingsSearchIndex.js`).
- **Pages** (`gui/src/qml/settings/`): StreamPage (Home/Away profiles; advanced fold with frame rate, bitrate,
  adaptive bitrate, codec, resolution, the Wi-Fi warning, sleep, and PS4 resolution when a PS4 is linked), PicturePage (Picture filters,
  sharpness, window mode, HDR brightness when an HDR codec is chosen, statistics; advanced fold with refresh
  matching and vsync), SoundPage, ControllerPage, KeyboardMousePage, AdvancedPage (interface size, Tailscale, port
  guessing, renderer, decoder, zero copy), ConsolesPage, AccountPage, AboutPage.
- **Shared components** (`gui/src/qml/ui/`): Theme, SettingRow (`overrideKey`), SettingCard,
  ExpertSection (extra settings are folded, not deleted; row ids stay stable), SegmentedControl,
  ConnectOverlay, ConsoleCard, NotificationHost and others.
- **In-stream** (`gui/src/qml/stream/`): `StreamPanel.qml` (F1: Stream / Picture / Sound / Controls /
  Session, with a "More" fold), `StatsOverlay.qml` (F2: levels 0/1/2 with a "Picture" row), TopHoverBar,
  StreamToast, Ps5TextInput, Sparkline.
- **Removed settings.** A setting without a row has a fixed value, whatever an old store or an imported file says:
  the getter does not read the key, and the key stays for older versions. `Settings::FixedSettingsSelfTest` stores an
  old value for each and checks that it has no effect; **add a line there when you remove a row**.
- **PS4 streams** always ask for 60 fps and the bitrate of the resolution; only the resolution is a setting.
- **Wi-Fi warning:** `settings/wifi_dropped_notif_percent` is 0 (off) or on; any other stored value counts as 3 %.
- **Looking for consoles** is always on. `QmlBackend::applyDiscoveryState` pauses it while a stream is connected or
  connecting through PSN, and in the test store. The home screen only says so while its list is empty: with a console
  in the list the same pings just keep Ready / Rest mode up to date.
- **Tips** at the start of a stream (menu key, mouse) are shown for the first five streams (`Settings::TakeStreamHint`).
- **Live vs reconnect:** picture, volume, output device and keyboard/mouse settings apply live. The other
  audio settings, codec, bitrate, resolution and fps need "Reconnect to apply". `QmlBackend::isLiveSetting`
  has the list.
- **Errors:** what the player reads when a stream fails comes from `gui/src/playererror.cpp`, by quit reason
  or `Exception::Kind`. The technical reason and the console's own text go to the log only.
- **No data:** `StreamSession::secondsWithoutData` follows the library's count of silent seconds. From 3 s the
  stream view says "No data from the console" and keeps the top bar (Disconnect) down; the game keeps the input.
  From 8 s "Connection lost" covers the last picture and takes the input. Neither depends on the setting for the
  network warning, both go away when data comes again, and the connection stays up until the library gives up
  after 30 s. While the stream then connects again (section 6), the same overlay says "Reconnecting" and its button
  "Cancel". Over PSN it also says which attempt it is, or that it waits for the internet. A dialog for the login PIN takes its place. Over an open settings page it is only the notice, which then
  says the same. Leaving then does not ask about rest mode, because the console would not hear it. The limits are in
  `stream/ConnectionState.js`. OpenGL shows both as separate windows.
- **Streamer mode:** hides the PSN name, addresses and account IDs. Show a PSN name in QML through
  `Privacy.onlineId()`, and a console name through `PlayerVisibleName()`, because a console without a name
  is shown by its address.
- **Onboarding:** `OnboardingView.qml` and `AddConsoleWizard.qml` replace the deleted dialogs. PSN sign-in
  is in `PSNTokenDialog.qml`.

### 9.1 Export and import of settings
- **Export** (`Settings::ExportSettings`) leaves out consoles, addresses, the PlayStation sign-in and the names of
  audio devices (`IsPrivateKey`),
  the updater's repository and the names of settings sets, and marks the file with `export/without_private`.
  "Export with sign-in" writes everything, after a warning.
- **Import of a marked file** goes into the settings set in use, which keeps its own private keys. A file without
  the mark replaces the set it came from and switches to it. Both write a backup first.
- **Never taken from a file:** `settings/update_repo`. This version does not read it, but older ones share the store,
  and there it decides whose program the updater installs.
- **Never exported or imported:** the state of this PC and whether it looks for updates (`IsPerPcKey`). Add new keys
  of that kind there.
- **Refused** (`Settings::CanImport`): a file of a set with a backslash or control character in its name. In the
  registry it would be a place inside another set, where none of these lists apply.
- Versions up to 2.2.0 don't know the mark: importing such a file there clears consoles and sign-in, with a backup.

### 9.2 Updates
`AppUpdater` (`appupdater.cpp`) talks to GitHub and runs the steps; the parts that need no network are in
`updateinstall.cpp`. It asks the repository the build was made for (`CHIAKI_FORK_SOURCE_URL`); a local build has none and
does not check, unless `CHIAKI_UPDATE_REPO` names one.
1. Only the asset `Chiaki-Zero-Windows-x64.zip` with a `sha256:` digest can be installed from the app, and only in an
   installed or unzipped release whose folder can be changed. Otherwise the button opens the release page. The digest comes from
   the same release, so it finds damaged downloads, not a stolen GitHub account.
2. The zip is downloaded to `.update-staging` in the app's folder, compared with size and digest, and unpacked with
   the `tar.exe` of Windows.
3. The new `chiaki.exe --check-start` has to exit with 0 and print the version of the release tag. **Every release has
   to keep this flag.** It loads Qt and the QML modules; it must not depend on settings, the network or timing.
4. `UpdateFolder::Swap` moves the old files to `previous-version.new` and the new ones in: first everything in
   subfolders, then the DLLs beside the exe, the exe last. The file list is in `manifest.json` before the first move.
   Any failure undoes the swap; after a crash `RecoverInterruptedUpdate` does it at the next start, before Qt loads
   its plugins. That needs an exe that starts, so a crash during the last moves (DLLs and exe) leaves an app that does
   not start. README tells the player to copy `previous-version.new` back then.
5. The old process hides its window and starts the new version, which writes `.update-staging/started` once its window
   has been on screen for a second. If it exits first or needs more than 30 s, the old process stops it, puts its own
   files back, starts again and shows a message. A new version that was on screen and is closed, or that relaunches
   itself after a Vulkan failure, reports too. Undoing sets the manifest to `undoing` before the first move, so the
   next start finishes an undo that was interrupted.
6. After the old process has ended, the new one renames `previous-version.new` to `previous-version` and deletes the
   download. What it finds in `previous-version.new` without a manifest is moved to `previous-version-<date>`, or
   removed if there are no files in it. `.update.lock` keeps two copies of the app from doing this at the same time.

`package-files.txt` in the package lists the package's own files. Files that the old list has and the new package does
not are moved to `previous-version` too. Everything else in the folder stays where it is. Versions before the list
existed leave such files behind.

If the folder was made by the installer, the new version writes its number to the entry in Windows' "Installed apps"
(`UpdateInstalledVersion`). The entry has to be about this folder, so a portable copy never touches it. The updater
makes no shortcuts, so one the player did not want does not come back.

**Notice at start** (`updatenotice.cpp`): 5 s after the start `UpdateNotice` calls `checkForUpdates()` and shows one
notice per version. It never downloads.
- At most one question a day. The time is saved before the answer, so a PC without internet does not ask at every
  start. The time and the version told about belong to the PC, not to the settings set.
- It waits while a stream runs or is starting (`QmlBackend::streamRunningOrStarting`), with the question and with the
  notice, and looks again every 30 s. A card that is already up goes away when a stream starts and comes back after it.
- It only asks while the updater is `idle`, so it never replaces the result of the player's own check. If its question
  fails, only the log and the About page say so.
- `settings/update_check_on_start` (default on) switches it off.

**Streams come first:** a stream that starts ends a running download, and the files are not replaced while one runs or
is starting. The app restarts without the `stream` command it may have been started with (`UpdateRestartArguments`).

### 9.3 Installer
`scripts/chiaki-zero.iss` (Inno Setup 6.7.1) makes `Chiaki-Zero-Setup.exe` from the same folder as the zip.
- It installs for one user in `%LOCALAPPDATA%\Programs\Chiaki-Zero` without an administrator, because the updater has to
  be able to change the folder. Its `AppId` is also in `updateinstall.cpp`; never change it, or old installations can't be
  updated or removed.
- The player chooses the Start menu and the desktop shortcut separately. Inno Setup keeps the choice in the uninstall
  entry. Taking a tick away removes the shortcut, but only if an earlier installation made it.
- Installing over any version works. Files that only the old list has are deleted afterwards, and an update from inside
  the app that was not finished or undone is over. In a folder that is not Chiaki-Zero's it refuses to replace files of the
  same name. In its own folder it renames a file of the player's to `<name>.old1` when a new version brings that name.
- It can't be cancelled while it replaces files, because Inno Setup does not put replaced files back. Before the first
  file it writes the names of the old and the new files to `.chiaki-zero-setup.txt`, and deletes that at the end. If it is
  stopped, the next installer or the uninstaller finds everything there. After an error it says that it has to be run again.
- Uninstalling removes what is on the list, what the updater left (`previous-version*`, `.update-staging`,
  `.update.lock`, and the files that `manifest.json` says it added) and nothing else. The list lies in the player's folder
  and is not trusted: it has to name `chiaki.exe`, `Qt6Core.dll`, `CHANGES-FORK.md` and itself, so **keep these four in
  the package**, and a line counts only if it is a plain path inside the folder with no link on the way.
- A running app is closed only after the player said yes in the wizard. A silent run refuses. The uninstaller never closes
  the app; it looks after its question whether the app runs.
- Versions 2.0.0 to 2.2.0 put the `.exe` of a release over their own `chiaki.exe` and start it. The installer notices the
  `chiaki.exe.bak-<date>-<time>` next to it, gives itself another name, puts the old version back and goes on from there
  (`UndoOldUpdater`). So the old copy works again before the first page is shown, also if the player cancels.
- It is not signed, so Windows may warn.

---

## 10. Self-tests

| How to run | What it does | Code |
|---|---|---|
| `CHIAKI_TEST_STORE=1` | Starts the real app with a store of its own (organisation `ChiakiSelfTest`), so settings, logs and caches are never the player's. It is emptied at every start; `CHIAKI_TEST_SETTINGS=<file.ini>` fills it (`[settings]` and the key names of the real store). No console search and no update check. **Always set it when you start the app for a check** | `InTestStore`, `PrepareTestStore` in `settings.cpp`, `main.cpp` |
| `CHIAKI_SETTINGS_SELFTEST=1` | Opens Settings, loads every page, unfolds the folds, finds every search-index row. Together with `CHIAKI_TEST_STORE=1` the app then ends by itself with exit code 0 or 1; `scripts/dev.ps1 test` runs that as `settings-pages`, which also fails on QML errors in the log. It opens a window for a few seconds and needs a GPU, so CI does not run it. With the variable set in the environment it also runs the RCAS self-test | `Main.qml`, `SettingsDialog.qml`, `qmlmainwindow.cpp` |
| `CHIAKI_RENDER_SELFTEST=1` with `CHIAKI_TEST_STORE=1` | Shows grey video frames with uneven gaps for 11 s, changes the overlay meanwhile, and counts the pictures drawn: one per video frame, and the overlay must still be seen. Ends with exit code 0 or 1. `scripts/dev.ps1 test` runs it as `render-count`, last and alone; it opens a window and needs a GPU, so CI does not run it | `startRenderSelfTest` in `qmlmainwindow.cpp` |
| `CHIAKI_SCREEN=2` | Opens the window on the second screen, for tests on a PC that is in use. The saved place of the window is not used. Goes with every test above that shows a window | `QmlMainWindow::show` in `qmlmainwindow.cpp` |
| `CHIAKI_RCAS_SELFTEST=1` | Parses the detail filters at sharpness 0, 50 and 95 % | `qmlmainwindow.cpp` |
| `CHIAKI_ABR_SELFTEST=1` | `AbrSelfTest()` plus `Settings::HomeAwaySelfTest` (settings migrations) on a temporary INI store | `qmlbackend.cpp`, `adaptivebitrate.cpp`, `settings.cpp` |
| `chiaki.exe --test-stream-profiles` | The app's own checks without a window. Settings migrations, export and import, adaptive bitrate, decoder choice, frame pacer order and evenness (simulated networks, with limits for the added delay), the audio queue on simulated networks, picture decisions, ZeroWave-43 parsed with libplacebo's dummy GPU, log sanitizer, player texts and errors, device choice, the notice about a new version, settings without a row that must have no effect, the way Play takes, a console search that cannot start, what counts as at home, when a stream over PSN connects again, the router ping numbers, and the updater's file swap (in temporary folders and a settings store of its own) | the list is in `main.cpp` |
| `chiaki.exe --check-start` | Loads Qt and the QML modules, prints the version and exits; also used by the updater (section 9.2) | `main.cpp` |
| `powershell -ExecutionPolicy Bypass -File scripts/test-installer.ps1` | Builds test versions of the installer with their own AppId and checks files, shortcuts, entry, over-install, installers that are stopped, uninstall, a running app and the update from 2.2.0. The real places of the settings are checked only on the CI runner. Needs Inno Setup and the package. Stays in `build/installer-test`; windows of the installer open and close meanwhile, so leave the mouse and keyboard alone | `scripts/` |
| `node test/qml/routetext.test.mjs` | The rows for PSN and the address in the menu of a console, and that no page mentions Tailscale | `test/qml/` |
| `node test/qml/privacy.test.mjs` | The QML files show PSN names and addresses only through the streamer mode helpers | `test/qml/` |
| `qmltestrunner -platform offscreen -import test/qml/mock -input test/qml` | Loads the real `StreamView.qml` with a stand-in for the C++ side and checks what it shows, and where the input goes, when the connection drops or the stream ends; what the real `ConnectOverlay.qml` offers after a failure; and where the real `NotificationHost.qml` puts its cards. Missing icons and settings only give warnings | `test/qml/` |
| `chiaki-unit` (CTest `unit`) | Library unit tests, including the reorder queue with a fake clock, a receiver model and the real FrameProcessor. `/chiaki/stream_connection` runs the real stream connection against a small fake console on loopback, also on Windows; `CHIAKI_TEST_VERBOSE=1` prints the client's log | `test/` |
| Dummy stream, with `CHIAKI_TEST_STORE=1`: `chiaki --registkey 00000000 --morning AAAAAAAAAAAAAAAAAAAAAA== stream x 127.0.0.1` | The renderer's warm-up frames produce `[render]` and `[upscale]` lines (`[gpu_pass]` only with `CHIAKI_EXP_GPU_PASSES=1`) without a console. The session then ends with "Session quit: Unknown Session Request Error", which is expected | - |

Session logs are written as `chiaki_session_*.log` in the `log` folder of the app's data directory
(`%APPDATA%\Chiaki\Chiaki\log` on Windows); only the last 6 are kept.

### Releases and upstream
- `.github/workflows/release-windows.yaml` runs for a tag like `v1.2.3`. It refuses a tag that is already published
  or belongs to another commit, runs `test-installer.ps1`, installs the real installer, and tests the unzipped and the
  installed app without the build tools in PATH. The file version of `chiaki.exe` has to be the tag
  (`CHIAKI_VERSION_OVERRIDE`). Then it uploads to a draft, reads the draft back and publishes it. A draft prepared by
  hand for the tag keeps its text; the lines about the two files and updating from 2.2.0 or older are put in front.
- Exactly two files are published, `Chiaki-Zero-Setup.exe` and `Chiaki-Zero-Windows-x64.zip`. **Never publish another
  `.exe`**: versions up to 2.2.0 take the first one they find, put it over their own `chiaki.exe` and start it.
- `scripts/package-windows-x64.sh` writes `package-files.txt`, and fails when that, the exe, `COPYING`, `THIRD-PARTY.md`
  or `LICENSES/` is not in the zip.
- `.github/workflows/sync-upstream.yaml` only reads. Red means that chiaki-ng has commits to merge by hand.

---

## 11. Log rules and tags

Players share their logs, so these rules hold at every level:
- Keys, tokens, nonces, ids of the account, the console or the PSN session, and typed text are never written, also not
  as a hexdump. HTTP headers go through `chiaki_log_http`, JSON through `chiaki_log_json` (`lib/src/log.c`). Both print
  every name but only the values on their short list, so anything new from Sony is hidden until it is added there.
- Control messages are dumped only for the types in `ctrl_message_payload_loggable` (`lib/src/ctrl.c`); others, and all
  RUDP and stream messages, are logged as type and size.
- `chiaki_log` checks its arguments like `printf`, and text from elsewhere as the format is a build error.
- Names of audio devices are not written, because headsets are often named after their owner: only whether it was the
  selected or the default device.
- `SanitizeLogMessage` (`gui/src/sessionlog.cpp`) takes addresses and ids out of single lines on top of that, for the
  session log, the registration log and the PSN console list. It cannot be turned off.
- `RegistReasonFromLog` (`gui/src/playererror.cpp`) reads why linking failed from the log texts of `regist.c`. Keep them.
- `/chiaki/log/sources` fails for a new hexdump in `lib/src` and for a PSN message logged without `chiaki_log_json`.
- Still open: `lib/src/takion.c` dumps packets it could not check or did not expect.

| Tag | Written by |
|---|---|
| `[render]` `[upscale]` `[gpu_pass]` `[display]` `[colour]` `[pace]` `[drop]` `[present]` | `gui/src/qmlmainwindow.cpp` |
| `[latency]` | `qmlbackend.cpp`, `qmlmainwindow.cpp`, `intelvpp.cpp` |
| `[decode]` `[zerocopy]` `[location]`, `Frame pacing: jitter grid`, `Adaptive bitrate [...]` | `gui/src/qmlbackend.cpp` |
| `[updater]` | `appupdater.cpp`, `updateinstall.cpp`, `updatenotice.cpp` |
| `ABR selftest` | `gui/src/adaptivebitrate.cpp` |
| `Picture selftest`, `Frame pacer selftest` | `gui/src/picturelogic.cpp`, `gui/src/framepacer.cpp` |
| `[audio]` `[haptics]` | `gui/src/streamsession.cpp` |
| `[input]` | `controllermanager.cpp`, `streamsession.cpp`, `kbminput.cpp` |
| `[kbm]` | `kbminput.cpp`, `streamsession.cpp` |
| `[bt-haptics]` | `dualsensebthaptics.cpp`, `streamsession.cpp` |
| `[power]` | `systemdinhibit.cpp` |
| `[wifi]` | `networkwatch.cpp` |
| `[pipeline]` | `pipelinestats.h` |
| `[netquality]` | `streamconnection.c`, `congestioncontrol.c`, `ctrl.c`, `videoreceiver.c` (SPS) |
| `[netframe]` `[qp]` `[esdump]` | `lib/src/videoreceiver.c` |
| `[psn]` | `lib/src/remote/holepunch.c` |
| `[reorder]` | `lib/src/takion.c`, `lib/src/takionvideoqueue.c` |
| `[content]` | `lib/src/ffmpegdecoder.c` |
| `Clamping reported packet loss: measured=100.0% reported_max=...` | `lib/src/congestioncontrol.c`, debug level; should no longer appear periodically after the wrap fix |

---

## 12. Building

- Requirements: Qt >= 6.6, libplacebo >= 7.349, SDL2 >= 2.24 or sdl2-compat, FFmpeg. See the README and
  upstream's `docs/diy/buildit.md`.
- Windows (MSYS2 UCRT64): `powershell -ExecutionPolicy Bypass -File scripts/dev.ps1 check` builds and runs all
  checks; output `build/gui/chiaki.exe`. The packages are listed in `.github/workflows/ci.yaml`.
- QML lint: `qmllint <file>` from `gui/src/qml` (warnings about unqualified access are expected).
- Package and installer: `scripts/package-windows-x64.sh` in the UCRT64 shell, then `ISCC.exe scripts\chiaki-zero.iss`.
- CI: `.github/workflows/ci.yaml` builds Windows x64 (MSYS2), runs `chiaki-unit`, the app's self-test
  and start check on the package, `test-installer.ps1`, the node tests,
  `qmllint` and a qrc consistency check.

## 13. Design decisions

Measured and rejected in this fork, so please discuss before re-proposing:
- Neural or AI upscalers (several ms of added latency for a difference that was not visible in blind
  tests), temporal upscaling and home-made frame generation, FSR 1 / FSRCNNX and the libplacebo
  `high_quality` preset as the default chain.
- For ZeroWave-43 (`scripts/zerowave/README.md` has the numbers): the earlier back-projection and edge-shock passes (12
  passes, slower and further from the original than the fitted kernel), a kernel fitted only on sharply scaled pictures
  (better on those, clearly worse on soft ones), and adapting the kernel to one measure of local sharpness (no gain; the
  small network, which sees nine measurements, does gain). A neural net of 2,564 weights was 0.4 dB better than a kernel
  with one table on five clips it had not seen. The present filter gains 0.3 dB on twelve such clips, and the net took
  17 to 24 % more GPU time than the 12 passes.
- For the frame pacer (simulated 2026-12-23, section 1.2 has the network traces): a hold of up to 20 or 24 ms (24 ms: 57 to
  76 % fewer gaps over 40 ms, but 4 to 5 ms more delay), three frames waiting (2 to 3 ms more delay, no fewer gaps), one
  frame waiting (many more left out), and restarting the old clock at once after a gap (2 to 3 ms more delay, less even).
- Limiting stick and motion packets to the console (sticks at most every 4 ms, motion every 8 ms; tried 2026-12-23): 40 %
  fewer packets, but moving sticks waited 1.5 ms longer on average, and in four session logs the picture did not arrive
  more evenly when less input was sent.
- Requesting resolutions above 1080p from the console (refused in testing).
- Requesting bitrates above 120 Mbit/s (the console's real output is variable and far below the target).
