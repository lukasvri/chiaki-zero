# Third-party material

This fork is licensed as a whole under the GNU Affero General Public License v3.0 only, with the
OpenSSL exception (see `COPYING` and `LICENSES/AGPL-3.0-only-OpenSSL.txt`). The files listed below
contain or are based on third-party work under other licences that are compatible with it. Their
licence texts are in `LICENSES/`, except for the upstream FSRCNNX shaders, which carry their LGPL-3.0
notice in the files themselves (full text: <https://www.gnu.org/licenses/lgpl-3.0.txt>).

Dependencies that are built or linked separately (Qt, FFmpeg, libplacebo, SDL, OpenSSL, Opus, curl,
the submodules under `third-party/`, and so on) keep their own licences, as in upstream chiaki-ng.

## Icons

**Material Icons** by Google, Apache License 2.0 (`LICENSES/Apache-2.0.txt`),
<https://github.com/google/material-design-icons>. The path data is used unchanged; some icons are
recoloured.

Added by this fork (`gui/res/`):

`about.svg`, `account.svg`, `advanced.svg`, `consoles.svg`, `controller.svg`, `disconnect.svg`,
`error.svg`, `fullscreen.svg`, `info.svg`, `keyboard.svg`, `mic.svg`, `mic-off.svg`, `mouse.svg`,
`network.svg`, `picture.svg`, `power-rest.svg`, `search.svg`, `sound.svg`, `stats.svg`, `stream.svg`,
`success.svg`, `warning.svg`

Already in upstream chiaki-ng (`gui/res/`):

`add-24px.svg`, `discover-24px.svg`, `discover-off-24px.svg`, `settings-20px.svg`

Original work of this fork, under the project licence: `gui/res/dualsense-outline.svg`, the simple
single-colour UI icons (`chevron-*`, `close`, `check`, `reset`, `more-horiz`, `play`, `plus`, `refresh`)
and the generated background images `gui/src/qml/ui/bg_dither*.png`.

`docs/assets/zerowave43-comparison.png` (README only) shows parts of a frame of Big Buck Bunny, © 2008 Blender
Foundation, <https://peach.blender.org>, CC BY 3.0; scaled, compressed and enlarged for the comparison.

## Shaders

| File | Source | Licence |
|---|---|---|
| `gui/res/shaders/RCAS.glsl` | RCAS pass of AMD FidelityFX FSR v1.0.2 (`FsrRcasF`), Copyright (c) 2021 Advanced Micro Devices, Inc.; modified for this fork (edge gate, overshoot clamp) | MIT (`LICENSES/MIT.txt`, full notice in the file) |
| `gui/res/shaders/CfL.glsl` | Based on `CfL_Prediction.glsl` by Artoriuz, Copyright (c) 2023 João Chrisóstomo, <https://github.com/Artoriuz/glsl-chroma-from-luma-prediction>; simplified for this fork | MIT (`LICENSES/MIT.txt`, full notice in the file) |
| `gui/res/shaders/ZeroWave43.glsl` | Original work of this fork. Its numbers are fitted on public game and camera clips from <https://media.xiph.org/video/derf/>, which are not included | MIT (`LICENSES/MIT.txt`) |
| `gui/res/shaders/FSR.glsl` (upstream) | AMD FidelityFX FSR v1.0.2, mpv port by agyild | MIT (notice in the file) |
| `gui/res/shaders/FSRCNNX_x2_*.glsl` (upstream) | FSRCNNX by igv | LGPL-3.0-or-later (notice in the files) |

`FSR.glsl` and `FSRCNNX_*.glsl` come from upstream chiaki-ng; they are used only by the Custom preset, and `FSR.glsl` also as a
fallback if the RCAS hook fails to load.

## Protocol references

**SAxense** by Sdore, <https://github.com/egormanga/SAxense>, Mozilla Public License 2.0. Used only as a
reference for the DualSense Bluetooth haptics report layout and CRC (HID report 0x32). The
implementation in `gui/src/dualsensebthaptics.cpp` is separate code; no SAxense source file is
included.

## Trademarks

PlayStation, PS4, PS5, PS Remote Play and DualSense are trademarks or registered trademarks of Sony
Interactive Entertainment Inc. They are used here only to describe compatibility. This project is not
affiliated with, sponsored or endorsed by Sony Interactive Entertainment.
