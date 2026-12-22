# Chiaki-Zero Roadmap & GitHub Workflow

## 1. GitHub-First Development Loop
1. Edit code in this repository (`main` branch).
2. Run an independent code review against `REVIEW.md`.
3. Push to `origin/main` -> GitHub Actions (`CI`) verifies QML lint, `qrc` consistency, Windows/macOS/Linux builds, and `chiaki-unit`.
4. Tag a release (`git tag vX.Y.Z && git push origin vX.Y.Z`; a tag with any other form starts nothing) -> GitHub Actions (`Release Windows`) builds, tests and publishes `Chiaki-Zero-Setup.exe` (installer) and `Chiaki-Zero-Windows-x64.zip` (complete portable app), and nothing else. Keep both: 2.0.0 to 2.2.0 update with the installer, later versions with the zip.
5. Weekly `sync-upstream.yaml` checks `chiaki-ng/chiaki-ng` and turns red when upstream has new commits; its summary lists them for a merge by hand.

## 2. Plug-and-Play UI Goals
- Keep default settings optimal out of the box (Picture filters on = `Lanczos` + `CfL` + `Deband` + ZeroWave-43 at 50 %, 120 Hz refresh match, zero-copy Vulkan, 2 ms controller poll, touchpad clicks-only).
- Hide technical/tuning options inside "Show advanced settings" (`ExpertSection`) and F1 "More" folds so normal players only see 3-4 clear choices per page.
- Never require hand-editing config files for any user-facing feature.

## 3. Research Tracks (Next Experiments)
1. **ZeroWave-43 on real streams:** The kernel (directional, fitted on game video) replaced the back-projection passes. Still open: its GPU time on an integrated GPU, a comparison on pictures captured from a PS5, and HDR10 on a real HDR screen (`scripts/zerowave/README.md`).
2. **4K screens:** The filter is fitted for 1080p to 1440p and for 1080p to 4K together. It has not been judged by eye on a 4K screen.
3. **Direct transport (Tailscale / WireGuard / DDNS):** Measure real connect times (1-3 s vs ~26 s PSN), MTU probing (~1280 over Tailscale), and whether PSN's 1-minute RTT spikes and 20 s audio gaps disappear.
4. **Controller polling on a dedicated thread:** Eliminate 73-565 ms GUI-thread stalls from controller input (requires live DualSense verification on Windows with `sdl2-compat`).
5. **H.264 vs HEVC 30 fps clarity A/B:** Resolve the H.264 d3d11va zoom issue so 73 Mbit/s H.264 can be compared directly against 48 Mbit/s HEVC.
