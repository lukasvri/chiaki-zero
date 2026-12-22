# Modification notice

This program is a modified version of chiaki-ng (<https://github.com/chiaki-ng/chiaki-ng>), which is
itself based on Chiaki by Florian Märkl and contributors.

It was modified from chiaki-ng commit `43728af` in December 2026. The modified work is distributed
under the same licence as chiaki-ng: GNU Affero General Public License v3.0 only, with the OpenSSL
exception (see `COPYING` and `LICENSES/`). This notice is given under section 5(a) of that licence.

Third-party parts are listed in `THIRD-PARTY.md`.

## Summary of modifications

### 2026-12-04 to 2026-12-06: first modification round

**Network (`lib/`)**
- FEC-aware video reorder queue (`lib/src/takionvideoqueue.c`, unit tests in `test/takionvideoqueue.c`);
  the old in-order queue stays available with `CHIAKI_EXP_REORDER_LEGACY=1`.
- Congestion control: fixed the sequence-number wrap that reported very high loss to the console;
  configurable report interval; loss totals for the adaptive bitrate.
- Frame processor: units arriving after an FEC rebuild are only counted; one missing-units line per
  frame; duplicate corrupt-frame reports suppressed.
- PSN connect waits for the control login instead of a fixed timeout; asynchronous UPnP discovery.
- Larger Takion socket receive buffer; thread priorities for network threads on Windows.
- Experiment switches (`chiaki_exp_get/set/reload`) and launch-spec overrides.
- Diagnostics: per-frame network stats, slice QP, SPS profile/level, connection-quality aggregates,
  optional elementary-stream dump.
- Decoder threading: hardware decoders use one thread, software decoders slice threads.
- Feedback: gyro and accelerometer values are clamped before conversion.

**Picture (`gui/`)**
- Render presets Fast / Balanced / Best / Custom, sharpness slider, picture modes.
- New shaders: RCAS with edge gate and overshoot clamp (from AMD FSR 1, MIT) and chroma-from-luma
  chroma upscaling (based on Artoriuz's CfL_Prediction, MIT).
- New shader ZeroWave-43 (MIT, own work), the default detail filter: a direction-aware upscaling kernel fitted on
  game video, with its own path for HDR10. `scripts/zerowave/` fits and measures it.
- Deband in Balanced; BT.1886 target for SDR streams (switchable).
- Windows: display refresh-rate matching during a stream; sleep block during a session.

**Decode and pacing (`gui/`)**
- Windows / Intel: Vulkan video decode with zero-copy rendering by default; D3D11VA to Vulkan
  shared-texture bridge; H.264 kept on D3D11VA because of a driver defect.
- Frame pacer with adaptive jitter hold; per-stage pipeline statistics.
- Optional Intel video-processor and frame-interpolation paths (off by default).

**Input and audio (`gui/`)**
- Low-latency audio queue with adaptive target, backlog trim, gap-aware floor and slow catch-up.
- 2 ms controller polling, touchpad clicks-only option.
- DualSense haptics over Bluetooth (HID report 0x32).
- Keyboard and mouse mapping with presets and raw mouse input on Windows (off by default).
- Adaptive bitrate rewrite and Home / Away stream profiles.

**UI (`gui/src/qml/`)**
- New settings window with sidebar, search and folded expert sections.
- Onboarding and add-console wizard replacing the registration and manual-host dialogs.
- In-stream panel (F1), statistics overlay (F2), toasts and hover bar.
- New icons (Material Icons, Apache-2.0) and generated background images.

**Removed**
- `ManualHostDialog.qml`, `PSNLoginDialog.qml` and `RegistDialog.qml` (replaced by the wizard and
  onboarding).

### 2026-12-19: preparation for publication

- Repository hygiene (`.gitignore`, `.gitattributes`), licence notices for third-party shaders and
  icons (`LICENSES/`, `THIRD-PARTY.md`), fork README, security policy and this notice.
- Fork CI workflow (`.github/workflows/ci.yaml`); upstream-only release, notification and maintenance
  workflows are skipped outside the upstream repository.
- Portability and UI work for more platforms (in progress).
