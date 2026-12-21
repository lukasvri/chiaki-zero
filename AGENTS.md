# Working on Chiaki-Zero

PS5/PS4 Remote Play client for Windows, a fork of chiaki-ng. C library in `lib/`, Qt 6/QML app in `gui/`,
munit tests in `test/`.

## Build and check

```powershell
powershell -ExecutionPolicy Bypass -File scripts/dev.ps1 check
```

This builds the app and runs all checks CI runs, except packaging. `build`, `test` and `run` do one part each.
Logs are in `build/dev-logs`. Run one unit test with `build/test/chiaki-unit.exe /chiaki/<suite>/<test>`
(`C:\msys64\ucrt64\bin` must be on `PATH`; in Git Bash also set `MSYS_NO_PATHCONV=1`, or the name is
rewritten to a file path and no test runs).

- Write the test that shows a bug before fixing it. If a test fails later, fix the code, not the test.
- The checks need no console. Say in the pull request what was not tried on a real PS4/PS5.
- `run` uses the settings and consoles of the person at the PC. For the renderer alone, use the dummy stream
  in `docs/fork/ARCHITECTURE.md`, section 10.

## Where to look

- `docs/fork/ARCHITECTURE.md`: how the fork works, log tags, self-tests, and ideas that were measured and
  rejected (section 13). Update it when behaviour it describes changes.
- `REVIEW.md`: what counts as a failure in review.

## Easy to get wrong

- Callbacks from `lib/` run on the session, Takion or ctrl thread, not the GUI thread. Never block on the GUI
  thread from them; use a queued call.
- A field added to `ChiakiSession`, `ChiakiCtrl` or `ChiakiStreamConnection` may need resetting between two
  connection attempts.
- `gui/src/qml/ui/StreamProfiles.js` and `stream_profile_table` in `gui/src/settings.cpp` must match.
- New `.qml` and `.js` files must be listed in `gui/src/qml/qml.qrc`.
- Never log or commit PSN tokens, regist keys, account IDs or IP addresses. Session logs and exported settings
  contain them.

## Git

- One branch per task from `main`, and one agent per branch. Use `git worktree` when several work at once.
- This is a fork, so name the repository: `gh pr create --repo lukasvri/chiaki-zero --base main`. Otherwise the
  pull request can end up at chiaki-ng.
- Pushing a `v*` tag publishes a release to users. Only the maintainer does that, and also merges.
