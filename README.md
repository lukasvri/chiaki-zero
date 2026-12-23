<p align="center">
  <img src="docs/assets/chiaki-zero-banner.jpg" alt="Chiaki-Zero: Low-Latency PS5 Remote Play" width="100%" />
</p>

<p align="center">
  <a href="https://github.com/lukasvri/chiaki-zero/releases/latest"><img src="https://img.shields.io/github/v/release/lukasvri/chiaki-zero?style=flat-square&color=0070D1&label=Download" alt="Latest Release" /></a>
  <a href="https://github.com/lukasvri/chiaki-zero/actions/workflows/ci.yaml"><img src="https://img.shields.io/github/actions/workflow/status/lukasvri/chiaki-zero/ci.yaml?branch=main&style=flat-square&label=Windows%20Build" alt="Windows Build" /></a>
  <a href="https://github.com/lukasvri/chiaki-zero/releases/latest"><img src="https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011-38BDF8?style=flat-square" alt="Windows 10 / 11" /></a>
  <a href="COPYING"><img src="https://img.shields.io/badge/Price-Free%20%26%20Open%20Source-16A34A?style=flat-square" alt="Free and Open Source" /></a>
</p>

### Play your PS5 on Windows with a sharper picture, lower lag, and zero setup headaches.

**Chiaki-Zero** is a free, plug-and-play PS5 Remote Play app for Windows laptops and desktops (works on **Intel, AMD, and NVIDIA**). Just download, install, sign in to your PlayStation, and start playing. Every setting lives inside the app and the in-game `F1` menu, with smart recommendations tailored to your PC.

---

## How Chiaki-Zero Compares

| What matters when playing | **Chiaki-Zero** | Standard `chiaki-ng` | **PXPlay (PC)** |
|---|---|---|---|
| **Price** | **Free** (open source) | Free (open source) | Paid (€12.99 one-time) |
| **Picture sharpness on 1440p / 4K screens** | **ZeroWave-43**, an upscaling filter made from real game video | Basic scaling | FSR 1.0 |
| **Ease of use** | **Plug & play** with simple choices + automatic "This PC" tips | Technical menus and jargon | Clean, manual tweaks |
| **Input lag & smoothness** | **Ultra-low delay**, smooth 60 fps pacing, auto 120 Hz screen match | Occasional micro-stutter on 144 Hz screens | Smooth pacing |
| **Sound sync** | **Tightly synced** with video, smooths over brief network hiccups | Can lag slightly behind video | Good |
| **Intel laptops & GPUs** | **Works smoothly out of the box** (no driver crashes) | Can crash with Intel Vulkan decode | Works well |
| **Wireless DualSense haptics** | **Full Bluetooth haptics** + clean touchpad clicks | Basic rumble over Bluetooth (USB for full) | Basic rumble over Bluetooth (USB for full) |
| **Playing away from home** | Over **PlayStation Network** (~30-40 sec connect), you only sign in. Up to **50 Mbps**, auto-reconnects on drops, learns a bitrate that fits your internet | PSN connect (~35 sec), manual tuning | Manual port forwarding or PSN relay |
| **Updates** | **1-click update** inside the app | Manual download each time | Built-in updater |

---

## See the Difference: ZeroWave-43

PS5 Remote Play streams at 1080p, which often looks soft on 1440p and 4K monitors. **ZeroWave-43** enlarges the picture in real time with a filter made from real game video. In our test with clips from ten games and two films, the result was closer to the full-size original than with standard scaling: about 2 to 9 points higher on VMAF NEG, a measure of picture quality from 0 to 100 ([how we tested](scripts/zerowave/README.md)). It cannot bring back detail that is not in the 1080p stream.

<p align="center">
  <img src="docs/assets/zerowave43-comparison.png" alt="4x zoomed comparison: original, standard scaling, ZeroWave-43" width="100%" />
</p>

*Left: original · Middle: standard scaling · Right: **ZeroWave-43**, both from a picture made smaller by as much as 1080p is smaller than 1440p, and compressed like a 50 Mbps stream. Zoomed in 4 times. Picture: [Big Buck Bunny](https://peach.blender.org), © Blender Foundation, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/).*

---

## Get Started in 60 Seconds

1. **Download [`Chiaki-Zero-Setup.exe`](https://github.com/lukasvri/chiaki-zero/releases/latest)** from Releases and run it. You choose whether you want a Start menu shortcut, a desktop shortcut, both or none. It installs for your Windows user only and never asks for an administrator.
2. **Sign in & pick your PS5** with the guided setup.
3. **Optional:** Open **Settings -> Stream** to apply the automatic **"This PC"** recommendations for your laptop or desktop.

**Windows may warn you** that it does not know the file ("Windows protected your PC"), because the file is not signed. Only go on if you got it from the Releases page above: click **More info -> Run anyway**.

**Prefer a portable version?** Download `Chiaki-Zero-Windows-x64.zip` from the same page, unzip it to a folder of its own and double-click **`chiaki.exe`**. Everything needed is included, and it updates itself in the same way.

**Uninstall:** Windows **Settings -> Apps -> Installed apps -> Chiaki-Zero**. Your settings, consoles and sign-in are kept, and so are files you put in its folder yourself. To change the shortcuts later, run the installer again.

### Handy In-Game Shortcuts
- **`F1`**: Open quick settings while playing (picture filters, sharpness, sound and controls, all live)
- **`F2`**: Show live connection speed, delay, and smoothness
- **`Ctrl + R`**: Turn the **picture filters** on or off while playing, to compare
- **`F11`**: Toggle fullscreen

### Easy Updates
Open **Settings -> About -> Updates** and click **Check for updates -> Install & restart**. Chiaki-Zero downloads the complete new version, checks it, replaces its own files and restarts. If the new version does not start, the old one comes back by itself. If the button says **Open download** instead, get `Chiaki-Zero-Setup.exe` there and run it. A portable copy is updated by hand with the zip: close Chiaki-Zero and unzip it over its folder.

**Updating from version 2.2.0 or older:** the update button opens the installer. It installs the new version in a place of its own and keeps your settings. Your old copy stays where it is until you delete it.

Chiaki-Zero also looks for a new version when you start it, at most once a day, and tells you when there is one. For that it asks GitHub, which sees your IP address. Nothing is downloaded until you choose it. Turn it off with **Check for updates at start** in the same place.

**Want your previous version back?** Close Chiaki-Zero, copy everything from the `previous-version` folder into the Chiaki-Zero folder and let Windows replace the files.

**The PC was switched off during an update?** Just start Chiaki-Zero again: it puts the old version back. If it does not start, copy everything from the `previous-version.new` folder into the Chiaki-Zero folder and let Windows replace the files. If that does not help either, run the latest `Chiaki-Zero-Setup.exe`, or unzip the latest zip over the folder of a portable copy. Your settings are not stored there, so you keep them.

---

## Play Away From Home

Sign in to **PlayStation Network** in Chiaki-Zero and press **Play**. There is nothing else to set up: at home the stream goes straight over your own network, and away from home it goes over PlayStation Network, up to **50 Mbps**. Connecting over PSN takes about 30 to 40 seconds. If the connection drops, Chiaki-Zero automatically reconnects (both at home and over PSN). If a stream lost packets, the next one starts at a lower bitrate.

<details>
<summary><b>Advanced: use Tailscale instead</b></summary>

[Tailscale](https://tailscale.com) is a VPN of your own. It connects in a few seconds, but the whole stream takes a detour through a PC at home. If that PC is on Wi-Fi, the picture may stutter. On the one evening we compared the two, with the home PC on Wi-Fi, 23 % of the frames came late over Tailscale and 0.5 % over PlayStation Network. With a cable to that PC it may look different; we have not measured that. So Chiaki-Zero uses it only if you ask for it:

1. Run [`del-ps5-via-tailscale.ps1`](del-ps5-via-tailscale.ps1) on a PC at home on the same network as your PS5, best with a cable.
2. Approve the route in your Tailscale dashboard.
3. Add your PS5's home IP in **Chiaki-Zero** once.
4. Turn on **Settings -> Advanced -> Use Tailscale when away**. Play then uses Tailscale, and the menu of your PS5 on the home screen lets you pick the way yourself.

With the switch off, Tailscale only shows up if PlayStation Network fails and your PS5 answers over Tailscale: then you can play that way instead. Without a PlayStation sign-in, Play still uses it when it leads to your PS5.

</details>

---

## Credits & Open Source

Chiaki-Zero is built on top of [`streetpea/chiaki-ng`](https://github.com/streetpea/chiaki-ng) (automatically checked for upstream updates every week) and the original [Chiaki](https://git.sr.ht/~thestr4ng3r/chiaki) by Florian Märkl. Distributed free under the **AGPL-3.0** license (see [`COPYING`](COPYING) and [`THIRD-PARTY.md`](THIRD-PARTY.md)). Not affiliated with or endorsed by Sony Interactive Entertainment.
