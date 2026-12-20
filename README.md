<!-- "RemotePlay" is a working name. The final name of this fork is not decided yet. -->

# RemotePlay - an unofficial chiaki-ng fork

An unofficial fork of [chiaki-ng](https://github.com/chiaki-ng/chiaki-ng), the free and open source
PlayStation 4 / PlayStation 5 Remote Play client. It is based on chiaki-ng commit `43728af` and focuses
on low latency, picture quality on upscaled displays, and a redesigned desktop UI.

This is not an official chiaki-ng release and is not supported by the chiaki-ng team. Please report
problems with this fork here, not upstream.

## What is different from chiaki-ng

A dated list of the modifications is in [CHANGES-FORK.md](CHANGES-FORK.md); a code map is in
[docs/fork/ARCHITECTURE.md](docs/fork/ARCHITECTURE.md).

**Network**
- FEC-aware video reorder queue: packets the FEC can rebuild no longer stall the frame queue
  (`CHIAKI_EXP_REORDER_LEGACY=1` restores the old queue). Covered by unit tests in `test/`.
- Fix for a congestion-report bug inherited from upstream: on every 16-bit sequence wrap the client
  reported very high packet loss to the console.
- Adaptive bitrate rewritten: lowers the bitrate only on repeated loss that correlates with high
  bitrate, steps back up after clean sessions, remembers values per place.
- Home / Away stream profiles with automatic detection of the network location.
- Faster PSN connect (waits for the control login instead of a fixed timeout; asynchronous UPnP).
- Larger socket receive buffer, more network diagnostics in the log.

**Picture**
- Render presets Fast / Balanced / Best / Custom on top of libplacebo. Balanced uses spline16, deband,
  a chroma-from-luma chroma upscaler (CfL) and an edge-gated RCAS sharpening pass with an overshoot
  clamp. A sharpness slider controls RCAS live.
- Picture modes (Normal / No filter / Original 1:1) switchable during a stream.
- On Windows: display refresh matching while streaming (for example 144 Hz to 120 Hz for a 30 or 60 fps
  stream; restored afterwards) and a sleep block during a session.

**Decode and pacing**
- On Windows with an Intel GPU: Vulkan video decode with zero-copy rendering by default, and a D3D11VA
  to Vulkan shared-texture bridge for the D3D11VA path (H.264 uses D3D11VA because of a driver bug).
- Frame pacer that holds about one frame and releases on a steady clock, with an adaptive jitter hold.
- Per-stage pipeline timing (`[pipeline]` log lines and the stats overlay).

**Input and audio**
- Low-latency audio: smaller device buffer and an adaptive queue that follows the measured arrival
  jitter, with backlog trimming and a gap-aware floor.
- 2 ms controller polling, touchpad "clicks only" option, gyro/accel clamp fix.
- DualSense haptics over Bluetooth (HID report 0x32), with gain setting.
- Keyboard and mouse mapping with presets (off by default).

**UI**
- New dark settings window with a sidebar and search, folded expert sections.
- Onboarding and an add-console wizard that replace the old registration and manual-host dialogs.
- In-stream panel (F1) and statistics overlay (F2), toasts and a hover bar.

The library changes (network, decoder threading, experiment switches) also affect the Android and
Switch front-ends, but they were only tested with the desktop GUI.

## Platform status

| Platform | Status |
|---|---|
| Windows 10/11 x64, MSYS2 build | Tested, on Intel Arc graphics |
| Windows on NVIDIA or AMD graphics | Builds expected via CI; not yet tested on hardware |
| Linux (incl. Steam Deck, AppImage, flatpak) | Builds expected via CI; not yet tested on hardware |
| macOS | Builds expected via CI; not yet tested on hardware. Keyboard & mouse play and mouse aim are hidden there for now |
| Android, Nintendo Switch | Library only; the GUI changes of this fork do not apply |

Several features are Windows-only for now (refresh matching, Intel zero-copy decode paths, raw mouse
input). On other systems the upstream behaviour is used.

## Building

Requirements on top of upstream chiaki-ng's:

- Qt >= 6.6 (Quick, Quick Controls, SVG)
- libplacebo >= 7.349
- SDL2 >= 2.24, or SDL3 with sdl2-compat
- FFmpeg (libavcodec, libavformat, libavutil)

Follow upstream's build instructions in [docs/diy/buildit.md](docs/diy/buildit.md). The GitHub Actions
workflow [.github/workflows/ci.yaml](.github/workflows/ci.yaml) shows complete builds for Windows
(MSYS2), macOS and Linux (AppImage), and runs the unit tests (`chiaki-unit`).

## Experiment switches

Some behaviour can be changed without a rebuild through `CHIAKI_EXP_*` switches. They are read from
the environment, or from a text file with one `NAME=VALUE` per line (`#` starts a comment line):
`%APPDATA%\Chiaki\Chiaki\chiaki_exp.txt` on Windows, `chiaki_exp.txt` in the app's config directory
elsewhere. Values in the file override the stored settings.

| Switch | Effect |
|---|---|
| `CHIAKI_EXP_REORDER_LEGACY=1` | Old in-order video queue instead of the FEC-aware queue |
| `CHIAKI_EXP_CC_MS` | Congestion report interval, 10..1000 ms (default 200) |
| `CHIAKI_EXP_PACING=0` | Frame pacer off |
| `CHIAKI_EXP_PACER_HOLD_US` | Fixed pacer hold, 0..20000 us (default adaptive) |
| `CHIAKI_EXP_UPSCALER` | libplacebo filter name for the Balanced preset (default spline16) |
| `CHIAKI_EXP_CHROMA_LANCZOS=1` | Lanczos chroma instead of CfL in Balanced |
| `CHIAKI_EXP_DEBAND` | `1` on, other values off |
| `CHIAKI_EXP_UPSCALE_SHARPNESS` | RCAS sharpness 0..100 % |
| `CHIAKI_EXP_SDR_PASSTHROUGH=1` | Use a BT.1886 (identity) target for SDR streams (off by default) |
| `CHIAKI_EXP_AUDIO_LOWLAT=0` | Fixed audio queue as in upstream |
| `CHIAKI_EXP_BT_HAPTICS`, `CHIAKI_EXP_BT_HAPTICS_GAIN` | Bluetooth haptics on/off and gain (0.1..4.0) |
| `CHIAKI_EXP_HAPTIC_GATE`, `CHIAKI_EXP_RUMBLE_EVENTS` | Haptics gate and rumble events |
| `CHIAKI_EXP_DUMP_ES=1` | Dump the received video elementary stream to the temp directory |
| `CHIAKI_EXP_GPU_PASSES=1` | Log libplacebo GPU pass timings every 5 s |

The full list, with launch-spec switches and log tags, is in
[docs/fork/ARCHITECTURE.md](docs/fork/ARCHITECTURE.md).

## Credits

- Florian Märkl and contributors, for [Chiaki](https://git.sr.ht/~thestr4ng3r/chiaki).
- Street Pea and the [chiaki-ng](https://github.com/chiaki-ng/chiaki-ng) contributors.
- Third-party shaders, icons and references: see [THIRD-PARTY.md](THIRD-PARTY.md).

## Licence

GNU Affero General Public License v3.0 only, with the OpenSSL exception, as upstream. See
[COPYING](COPYING) and [LICENSES/](LICENSES/). Third-party parts under MIT and Apache-2.0 are listed in
[THIRD-PARTY.md](THIRD-PARTY.md).

## Disclaimer

This project is not affiliated with, sponsored or endorsed by Sony Interactive Entertainment.
PlayStation, PS4, PS5 and DualSense are trademarks of Sony Interactive Entertainment Inc.

It is also not an official chiaki-ng project and is not supported by the chiaki-ng team. Report issues
with this fork in this repository.
