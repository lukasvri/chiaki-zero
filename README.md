<p align="center">
  <img src="docs/assets/chiaki-zero-banner.jpg" alt="Chiaki-Zero — Low-Latency PS5 Remote Play" width="100%" />
</p>

<p align="center">
  <a href="https://github.com/lukasvri/chiaki-zero/releases"><img src="https://img.shields.io/github/v/release/lukasvri/chiaki-zero?style=flat-square&color=0070D1&label=Release" alt="Latest Release" /></a>
  <a href="https://github.com/lukasvri/chiaki-zero/actions/workflows/release-windows.yaml"><img src="https://img.shields.io/github/actions/workflow/status/lukasvri/chiaki-zero/release-windows.yaml?style=flat-square&label=Windows%20Build" alt="Windows Build" /></a>
  <a href="COPYING"><img src="https://img.shields.io/badge/License-AGPL--3.0-blue?style=flat-square" alt="AGPL-3.0" /></a>
  <a href="https://github.com/streetpea/chiaki-ng"><img src="https://img.shields.io/badge/Fork%20of-chiaki--ng-38BDF8?style=flat-square" alt="Fork of chiaki-ng" /></a>
</p>

**Chiaki-Zero** is a low-latency, modern fork of [chiaki-ng](https://github.com/streetpea/chiaki-ng) built for crisp **1080p to 1440p** PS5 Remote Play on **any modern GPU** (Intel, AMD, or NVIDIA) — with zero-copy Vulkan video decoding, custom detail-preserving shaders, Bluetooth DualSense haptics, Tailscale-friendly networking, and built-in GitHub auto-updates.

---

## Why Chiaki-Zero?

| Area | Standard `chiaki-ng` | **Chiaki-Zero** |
|---|---|---|
| **Single lost packet** | Stalls video 12-14 ms | **FEC-aware reorder queue** — no stall |
| **Periodic quality drops** | 16-bit sequence wrap reports ~74 % loss every ~10 min | **Fixed** (`lib/src/packetstats.c`) |
| **1080p -> 1440p clarity** | Standard scaling | **Spline16 / EWA + CfL chroma + Deband + RCAS / Clarity1440** (~2 ms GPU) |
| **Decode pipeline** | Copy/readback on many setups | **Zero-copy Vulkan Video** (0.25-0.5 ms) + D3D11-to-Vulkan bridge fallback |
| **Frame pacing & display** | Fixed refresh, uneven 30/60 fps cadence on 144 Hz | **Adaptive frame pacer** + automatic **144 -> 120 Hz** refresh match |
| **Audio** | 30-40 ms behind video, drops on PSN bursts | **Low-latency adaptive queue** with gap-aware floor + smooth 1-2 % catch-up |
| **Controller & haptics** | 4 ms poll, basic rumble over BT | **2 ms poll**, **DualSense Bluetooth haptics** (HID 0x32), touchpad clicks-only |
| **Remote play (Away)** | ~37 s PSN connect, manual bitrate tweaks | **~25 s PSN** (or **1-3 s over Tailscale**), smart Home/Away profiles & ABR |
| **UI & Updates** | Classic dialogs, manual downloads | **Modern Qt6/QML UI**, F1 in-game panel, F2 live stats, **1-click GitHub updater** |

---

## Video & Render Pipeline

```mermaid
flowchart LR
    PS5["PS5 / PS5 Pro<br/>1080p HEVC"] --> NET["Takion UDP<br/>FEC-Aware Reorder"]
    NET --> DEC["Zero-Copy Decode<br/>Vulkan Video / D3D11 Bridge"]
    DEC --> PACE["Adaptive Frame Pacer<br/>30 / 60 fps Grid"]
    PACE --> PL["libplacebo GPU Chain<br/>Deband + CfL + Upscaler + Clarity1440 / RCAS"]
    PL --> DISP["Display Output<br/>Auto 120 Hz Refresh Match"]
```

---

## Quickstart (Windows)

1. **Download** the latest `chiaki.exe` from [**Releases**](https://github.com/lukasvri/chiaki-zero/releases) and place it in your Chiaki/RemotePlay folder (with the Qt/FFmpeg DLLs).
2. **Sign in & add your PS5** using the built-in onboarding wizard.
3. **Stay up to date automatically:** Open **Settings -> About -> Updates** and click **Check for updates** -> **Install & restart**. Chiaki-Zero backs up your previous `.exe` automatically before restarting.

### In-Game Shortcuts
- **`F1`** — Quick in-game settings panel (Picture, Sound, Controls, Session)
- **`F2`** — Live pipeline & latency statistics overlay
- **`Ctrl+R`** — Instant A/B picture mode toggle (*Normal* / *No filter* / *Original 1:1*)
- **`F11`** — Toggle fullscreen

---

## Ultra-Fast Remote Play with Tailscale (1-3 s connect)

Instead of waiting ~25 seconds for PSN hole punching, you can connect directly to your PS5's local IP over **Tailscale**:

1. Run [`del-ps5-via-tailscale.ps1`](del-ps5-via-tailscale.ps1) on an always-on PC in the same home network as your PS5 (it discovers the PS5 passively without waking it, advertises a `/32` route, and checks for direct UDP vs DERP relay).
2. Approve the `/32` route in your Tailscale admin console.
3. Add your PS5's LAN IP as a manual console in **Chiaki-Zero**.
4. Chiaki-Zero automatically detects Tailscale addresses (`100.64.0.0/10`, `fd7a:115c:a1e0::/48`) and warns if a private IP has remote RTT (>= 10 ms) so your Away profile and Adaptive Bitrate stay active.

---

## Experimental Picture Tuning (`chiaki_exp.txt`)

Optional overrides in `%APPDATA%\Chiaki\Chiaki\chiaki_exp.txt`:

```ini
# Try the new 1080p -> 1440p dual-radius adaptive clarity shader (controlled by the F1 slider)
CHIAKI_EXP_SHARPEN_MODE=clarity

# Try circular EWA Lanczos Sharp scaling instead of spline16
CHIAKI_EXP_UPSCALER=ewa_lanczossharp

# Load any external mpv/libplacebo .glsl shader from %APPDATA%\Chiaki\Chiaki\shaders\
# CHIAKI_EXP_EXTRA_HOOK=SSimSuperRes.glsl
```

---

## Staying in Sync with `chiaki-ng`

Chiaki-Zero is a direct fork of [`streetpea/chiaki-ng`](https://github.com/streetpea/chiaki-ng) and includes an automated weekly GitHub Action (`.github/workflows/sync-upstream.yaml`) that checks upstream `chiaki-ng` and opens a Pull Request whenever new upstream commits are available.

---

## Licence & Attribution

Chiaki-Zero is free software distributed under the **GNU Affero General Public License v3.0 only**, with the OpenSSL exception (see [`COPYING`](COPYING), [`CHANGES-FORK.md`](CHANGES-FORK.md), and [`THIRD-PARTY.md`](THIRD-PARTY.md)).

Based on [chiaki-ng](https://github.com/streetpea/chiaki-ng) by Street Pea and [Chiaki](https://git.sr.ht/~thestr4ng3r/chiaki) by Florian Märkl. Not affiliated with or endorsed by Sony Interactive Entertainment.
