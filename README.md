<p align="center">
  <img src="docs/assets/chiaki-zero-banner.jpg" alt="Chiaki-Zero: Low-Latency PS5 Remote Play with ZeroWave-43 1440p" width="100%" />
</p>

<p align="center">
  <a href="https://github.com/lukasvri/chiaki-zero/releases"><img src="https://img.shields.io/github/v/release/lukasvri/chiaki-zero?style=flat-square&color=0070D1&label=Release" alt="Latest Release" /></a>
  <a href="https://github.com/lukasvri/chiaki-zero/actions/workflows/release-windows.yaml"><img src="https://img.shields.io/github/actions/workflow/status/lukasvri/chiaki-zero/release-windows.yaml?style=flat-square&label=Windows%20Build" alt="Windows Build" /></a>
  <a href="COPYING"><img src="https://img.shields.io/badge/License-AGPL--3.0-blue?style=flat-square" alt="AGPL-3.0" /></a>
  <a href="https://github.com/streetpea/chiaki-ng"><img src="https://img.shields.io/badge/Fork%20of-chiaki--ng-38BDF8?style=flat-square" alt="Fork of chiaki-ng" /></a>
</p>

**Chiaki-Zero** is a fast, low-latency, plug-and-play Windows fork of [chiaki-ng](https://github.com/streetpea/chiaki-ng) built for razor-sharp **1080p to 1440p** PS5 Remote Play on **any modern GPU** (Intel, AMD, or NVIDIA). It ships with our custom real-time **ZeroWave-43** super-resolution shader, zero-copy Vulkan rendering (including a stable D3D11-to-Vulkan bridge on Intel), Bluetooth DualSense haptics, 50 Mbps Tailscale fiber support, per-PC hardware recommendations, and 1-click GitHub auto-updates.

No manual config files required: every setting is built directly into the app UI and the live in-game `F1` panel.

---

## Why Chiaki-Zero? (vs `chiaki-ng` & PXPlay)

| Area | Standard `chiaki-ng` | PXPlay (PC) | **Chiaki-Zero** |
|---|---|---|---|
| **Price & license** | Free, open source (AGPL-3.0) | Paid (€12.99 one-time, closed source) | **Free, open source (AGPL-3.0)** |
| **1080p -> 1440p clarity** | Standard scaling / legacy FSR | Built-in FSR 1.0 + sharpening | **ZeroWave-43 AA-Safe** exact 4:3 back-projection + CfL v2 + Deband (~0.9 ms GPU) |
| **Picture controls** | Technical shader names | Post-processing sliders | **2 clean detail filters** (`ZeroWave` / `Classic`) + plain scaling styles (`Smooth` / `Crisp` / `Soft`) |
| **Decode & render** | Copy/readback or Intel Vulkan decode crashes | Vulkan / D3D11 / D3D12 hardware decode | **Zero-copy Vulkan** + automatic **D3D11-to-Vulkan bridge** on Intel GPUs (zero `DEVICE_LOST`) |
| **Frame pacing & display** | Fixed refresh, extra GUI queue hops | Frame pacing options | **Direct present dispatch**, **0.6 ms** calm-LAN FramePacer, automatic **144 -> 120 Hz** refresh match |
| **Packet loss & jitter** | Single lost packet stalls 12-14 ms; 16-bit wrap bug | Standard UDP recovery | **FEC-aware reorder queue** with zero stall + 16-bit sequence wrap fix |
| **Audio** | 30-40 ms behind video, drops on PSN bursts | Standard audio queue | **Low-latency adaptive queue** (12-24 ms target) + smooth 1-2 % catch-up |
| **DualSense haptics** | Full haptics over USB, basic rumble over BT | Full haptics over USB, basic rumble over BT | **DualSense Bluetooth haptics** (HID 0x32), 2 ms poll, touchpad clicks-only |
| **Remote play (Away)** | ~37 s PSN connect, manual bitrate/MTU | Port forwarding or PSN relay | **1-3 s over Tailscale**, **50 Mbps** fiber cap with ABR, automatic **MTU 1280** negotiation |
| **Setup & updates** | Manual tuning & manual downloads | Multi-platform (Win/Linux/macOS) | **"This PC" hardware advisor**, `F1` live panel, `F2` latency stats, **1-click GitHub updater** |

---

## ZeroWave-43 Super-Resolution (1080p -> 1440p)

**ZeroWave-43 AA-Safe** is a pure-math real-time GLSL super-resolution shader built specifically for PS5 1080p streams on 1440p displays. Instead of naive edge sharpening, it compares the upscaled frame directly against the original 1080p linear-light source using exact 4:3 area-overlap back-projection and 2-pixel edge-width gating, restoring real texture detail while keeping anti-aliased PS5 HUDs clean and dark skies noise-free.

| Test Scene (1080p -> 1440p) | Lanczos AR 0.65 | **ZeroWave-43 AA-Safe** | Gain |
|---|---:|---:|---:|
| **Realistic 4x-MSAA PS5 Stream (50 Mbps HEVC)** | 28.70 dB | **33.13 dB** | **+4.43 dB** |
| **Open-World 3D Game** | 46.48 dB | **50.24 dB** | **+3.76 dB** |
| **Architecture + HUD** | 30.82 dB | **36.18 dB** | **+5.36 dB** |
| **Real Artwork / Detailed Graphics** | 33.54 dB | **36.63 dB** | **+3.09 dB** |
| **Dark Sky Noise (8-bit RMSE, lower = cleaner)** | 0.298 | **0.298** | **0.000 (clean)** |

<p align="center">
  <img src="docs/assets/zerowave43-comparison.png" alt="4x zoomed pixel comparison: Native 1440p vs Lanczos AR 0.65 vs ZeroWave-43" width="100%" />
</p>

---

## Video & Render Pipeline

```mermaid
flowchart LR
    PS5["PS5 / PS5 Pro<br/>1080p HEVC"] --> NET["Takion UDP<br/>FEC-Aware Reorder + MTU 1280"]
    NET --> DEC["Zero-Copy Decode<br/>D3D11-to-Vulkan / Vulkan Video"]
    DEC --> PACE["Adaptive Frame Pacer<br/>0.6 ms Floor · Direct Present"]
    PACE --> PL["libplacebo GPU Chain<br/>Deband + CfL v2 + ZeroWave-43"]
    PL --> DISP["Display Output<br/>Auto 120 Hz Refresh Match"]
```

---

## Quickstart (Windows)

1. **Download `Chiaki-Zero-Windows-x64.zip`** from [**Releases**](https://github.com/lukasvri/chiaki-zero/releases), unzip it anywhere, and launch **`chiaki.exe`**. All required DLLs are bundled.
2. **Sign in & add your PS5** using the built-in onboarding wizard.
3. **Apply "This PC" recommendations** (optional): open **Settings -> Stream** to see settings tailored to your GPU, monitor, and network.
4. **Tune picture live while playing:** Press **`F1`** -> **Picture** to switch between **ZeroWave** and **Classic**, pick a scaling style (**Smooth / Crisp / Soft**), and adjust sharpness live.
5. **Stay up to date with 1 click:** Open **Settings -> About -> Updates** and click **Check for updates** -> **Install & restart**. Chiaki-Zero backs up your previous `.exe` automatically before restarting.

### In-Game Shortcuts
- **`F1`**: Quick in-game settings panel (Picture, Sound, Controls, Session)
- **`F2`**: Live pipeline & latency statistics overlay
- **`Ctrl+R`**: Instant A/B picture mode toggle (*Normal* / *No filter* / *Original 1:1*)
- **`F11`**: Toggle fullscreen

---

## Ultra-Fast Remote Play with Tailscale (1-3 s connect)

Instead of waiting ~25 seconds for PSN hole punching, you can connect directly to your PS5's local IP over **Tailscale** at up to **50 Mbps**:

1. Run [`del-ps5-via-tailscale.ps1`](del-ps5-via-tailscale.ps1) on an always-on PC in the same home network as your PS5 (it discovers the PS5 passively without waking it, advertises a `/32` route, and checks direct UDP vs DERP relay).
2. Approve the `/32` route in your Tailscale admin console.
3. Add your PS5's LAN IP as a manual console in **Chiaki-Zero**.
4. Chiaki-Zero automatically detects Tailscale routes, requests tunnel-safe **MTU 1280** from the PS5, and keeps your Away profile (up to **50 Mbps** with Adaptive Bitrate) active.

---

## Staying in Sync with `chiaki-ng`

Chiaki-Zero is a direct fork of [`streetpea/chiaki-ng`](https://github.com/streetpea/chiaki-ng) and includes an automated weekly GitHub Action (`.github/workflows/sync-upstream.yaml`) that checks upstream `chiaki-ng` and opens a Pull Request whenever new upstream commits are available.

---

## Licence & Attribution

Chiaki-Zero is free software distributed under the **GNU Affero General Public License v3.0 only**, with the OpenSSL exception (see [`COPYING`](COPYING), [`CHANGES-FORK.md`](CHANGES-FORK.md), and [`THIRD-PARTY.md`](THIRD-PARTY.md)).

Based on [chiaki-ng](https://github.com/streetpea/chiaki-ng) by Street Pea and [Chiaki](https://git.sr.ht/~thestr4ng3r/chiaki) by Florian Märkl. Not affiliated with or endorsed by Sony Interactive Entertainment.
