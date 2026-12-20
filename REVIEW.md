# Code Review Guidelines (RemotePlay-Intel)

## What failure means here
1. **Build or link regressions:** Missing headers, Qt6 module symbols not linked in `gui/CMakeLists.txt` (e.g. `Qt::Network` is not linked), or libplacebo/SDL2-compat API mismatches.
2. **Thread-safety and GPU stability:** Calling `SDL_PollEvent` / `SDL_PumpEvents` off the main thread without verified SDL3/sdl2-compat testing, Vulkan H.264 decode on Intel, or D3D11/Vulkan interop stress.
3. **Silent telemetry lies:** Reporting filters/hooks (CfL, RCAS) or Home/Away location state in logs or F2 stats that do not match what actually ran.
4. **Privacy leaks:** Committing or printing PSN tokens, regist keys, account IDs, console serials, or personal IP addresses.
5. **Regressions in audio, controller, or pacing:** Breaking low-latency audio catch-up, DualSense BT haptics, touchpad clicks-only, or 30/60 fps frame pacing.

## Review rules
- Cite exact file and line as evidence for every finding.
- Distinguish real defects (correctness, safety, compile/link errors, regressions) from style nits.
- At most five nits per review.
