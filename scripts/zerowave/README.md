# ZeroWave-43: fitting and measuring

ZeroWave-43 (`gui/res/shaders/ZeroWave43.glsl`) is the default detail filter. Its header explains how it works. The numbers
in its two weight tables and its small network come from the scripts here:

- `fit.py` makes them: a least squares fit on game video that was made smaller and coded. `samples.py` takes the samples from
  the video, `model.py` is the kernel and its fit, and `solution.json` is the result that is in the shader.
- `compare.py` measures shaders: distance to the original, grey outlines on black, GPU time, and enlarged crops to look at.
- `common.py` holds the clips and ffmpeg calls that both use.

## Run it

Needs Python with `numpy` and `scipy`, and an ffmpeg with libplacebo, libvmaf and hevc_nvenc (an NVIDIA GPU). The one from
MSYS2 UCRT64 works. Set `FFMPEG` if it is not in `PATH`. Everything large goes to `build/zerowave`, or to `ZEROWAVE_WORK`.

```sh
python scripts/zerowave/fit.py samples             # about 1.6 GB download, then samples from 474 picture sets
python scripts/zerowave/fit.py fit                 # writes solution.json, two to three minutes
python scripts/zerowave/fit.py shader new.glsl     # the shader with the numbers from solution.json
python scripts/zerowave/compare.py quality old=gui/res/shaders/ZeroWave43.glsl new=new.glsl     # 1.2 GB download
python scripts/zerowave/compare.py quality new=new.glsl --sharpness 100 --mbps 20 raw --clips training
python scripts/zerowave/compare.py halo new=new.glsl --sources bicubic blur
python scripts/zerowave/compare.py gpu new=new.glsl --size 3840x2160
python scripts/zerowave/compare.py crops new=new.glsl --sources area --at BBB,622,474 --at GTAV,900,500
```

## PS5 gameplay profile & faster Intel Arc architectures

For PS5 games in motion (GTA, Ace Combat, 30/60 fps TAA) running on Intel Arc laptops, `fit.py` supports:

- **`--profile ps5_gameplay`**: lowers `softref` weight (so motion blur / TAA softness is still sharpened), boosts 3D action games and `motion_taa`, adds a 4x penalty for grey halos around bright HUD text on dark backgrounds, and fixes the dark-pixel anti-ringing gate (`lo` instead of `hi`).
- **`--arch fast4x4` / `balanced4x4` / `full6x6`**: `fast4x4` uses 16 LUT fetches + 4 gathers instead of 52 + 9 (~2.5-3x lighter on Intel Arc 140T), while `balanced4x4` uses 32 + 4.
- **Custom PS5 clips**: drop any 1080p or 4K gameplay captures (`.mp4`/`.mkv`/`.mov`/`.y4m`) into `build/zerowave/custom_clips/` and pass `--gameplay` to train directly on them with 2x weight.
- **Windows readiness check (no download, no training):**
  ```powershell
  powershell -ExecutionPolicy Bypass -File scripts/zerowave/train.ps1
  ```

`samples`, `fit` and `quality` go on where they were stopped. `fit.py shader` writes the shader in the repository byte for byte,
and the fit repeated on the same samples gave the same `solution.json`. `samples` was not repeated in full: 5 of the 474 sets
were made again and were identical. The strength rule, the colours and the HDR10 part of the shader are written by hand.

## How it is measured

- The original is 1080p. It is made smaller to 810p, the ratio of 1080p to 1440p, coded with HEVC at 50 Mbps (scaled down with
  the number of pixels), enlarged again and compared with the original. We have no PS5 stream together with
  the same picture in 1440p.
- Nobody knows how sharp a game's own 1080p picture is, so there are six kinds of small pictures, from sharp to soft: bicubic,
  Lanczos, area, bilinear, blurred before it was made smaller, and `softref`, where the original itself is soft.
- A filter has to hold up on **all** of them. A kernel fitted on bicubic pictures alone won there, but lost 0.3 dB and 3 points
  on bilinear and blurred ones.
- The fit uses `--clips training`, 40 frames of ten games, and three grainy camera films. `--clips fresh` are later scenes from
  the same games and two films that were never used. Some choices were made while looking at them.
- `--clips final` are other scenes again. They were measured once, when the filter was finished, and the results below come
  from them. The fresh Hearthstone clip shows nearly the same picture as the one for the fit, and the final
  one may do too, so that clip says little.
- One of about a thousand measurements went wrong, probably because memory was short: 7.6 dB, and 32.8 dB when repeated.
  Look at single clips when a mean looks too good.

## Results

Final clips, sharpness 50 %, 50 Mbps. PSNR of the luma in dB / VMAF NEG, higher is closer to the original. "Before" is the
version with 12 passes:

| Small picture | No filter (Lanczos) | Classic (RCAS) | ZeroWave-43 before | ZeroWave-43 now |
|---|---|---|---|---|
| bicubic | 39.94 / 91.15 | 40.28 / 92.39 | 40.04 / 92.63 | **40.60 / 94.33** |
| Lanczos | 40.22 / 91.77 | **40.46** / 92.73 | 39.57 / 92.01 | 40.03 / **93.73** |
| area | 39.30 / 87.07 | 39.74 / 89.05 | 40.04 / 91.78 | **40.82 / 94.26** |
| bilinear | 38.54 / 84.66 | 39.01 / 86.80 | 40.23 / 90.90 | **41.05 / 93.61** |
| blurred | 38.18 / 84.04 | 38.62 / 86.15 | 39.84 / 90.16 | **40.65 / 93.04** |
| softref | 42.70 / 90.20 | 43.26 / 92.10 | 43.55 / 94.16 | **44.33 / 96.20** |

At 100 % sharpness it is ahead of the version before by 0.9 dB, 2.7 points and 0.5 dB in the colours (mean of bicubic, area and
softref). On a noisy camera film it is level with it on bicubic and 0.25 to 0.4 dB better on area and softref.

Added GPU time on an RTX 3070, with other programs using the PC as well: 1.5 ms at 1440p and 3.0 ms at 4K (before: 2.0 and
3.1 ms in the same run). It varies from run to run.

HDR10, five game clips and a picture with coloured text, SDR remapped to PQ with white at 1000 nits, against no filter: +1.1 dB in
the luma and +0.2 dB in the colours. The version before was 3.1 and 1.2 dB below no filter. (These are from a version whose
colours in HDR10 differ a little. On four of the pictures the two were within 0.02 dB on average.)

Black pixels near something bright that turned grey (`halo`, fresh clips, bicubic, before / now): CSGO 0.0 / 0.0 %, DOTA2
0.2 / 0.3 %, MINECRAFT 0.8 / 3.5 %, STARCRAFT 0.4 / 0.8 %. On blurred pictures: MINECRAFT 1.5 / 7.8 %, STARCRAFT 0.7 / 2.6 %.
Most of them are off by only a few steps, and no outline is seen at 4 times enlargement.

## Limits

- On the sharpest pictures (Lanczos) no filter and Classic have the better PSNR, by 0.2 and 0.4 dB.
- Above 50 % sharpness the picture looks crisper, but moves away from the original again. At 100 % single bright pixels and
  very fine noise come out stronger than at 50 %.
- Coloured text on a light background has more colour error in HDR10 than without the filter's HDR10 part. On black it has less.
- The HDR10 clips are not real PS5 HDR: no real highlights or wide colours.
- Real PS5 streams, other GPUs than the RTX 3070 and moving pictures judged by eye have not been tested.
