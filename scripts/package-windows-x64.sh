#!/usr/bin/env bash

set -euo pipefail
STAGE="Chiaki-Zero-Windows-x64"
rm -rf "$STAGE" "${STAGE}.zip"
mkdir -p "$STAGE"
cp build/gui/chiaki.exe "$STAGE/"
# This shared library is built in-tree, outside the UCRT64 dependency search path.
cp build/third-party/cpp-steam-tools/libcpp-steam-tools.dll "$STAGE/"
cp README.md COPYING CHANGES-FORK.md THIRD-PARTY.md del-ps5-via-tailscale.ps1 "$STAGE/"
cp -r LICENSES "$STAGE/"

# Deploy Qt6 + QML runtime plugins
windeployqt6 --release --no-translations --no-compiler-runtime --qmldir gui/src/qml "$STAGE/chiaki.exe"

# Copy all required UCRT64 / FFmpeg / libplacebo / SDL2 / OpenSSL DLLs recursively
copy_deps() {
  local target="$1"
  ldd "$target" 2>/dev/null | awk '/\/ucrt64\/bin\// {print $3}' | while IFS= read -r dll; do
    if [ -f "$dll" ] && [ ! -f "$STAGE/$(basename "$dll")" ]; then
      cp "$dll" "$STAGE/"
      copy_deps "$dll"
    fi
  done
}
copy_deps "$STAGE/chiaki.exe"
find "$STAGE" -name '*.dll' | while IFS= read -r d; do
  copy_deps "$d"
done

# Ensure SDL3 (used by sdl2-compat) and libplacebo/FFmpeg DLLs are present
for extra in /ucrt64/bin/SDL3.dll /ucrt64/bin/SDL2.dll /ucrt64/bin/libplacebo-*.dll /ucrt64/bin/avcodec-*.dll /ucrt64/bin/avutil-*.dll /ucrt64/bin/avformat-*.dll /ucrt64/bin/swscale-*.dll /ucrt64/bin/swresample-*.dll; do
  if [ -f "$extra" ] && [ ! -f "$STAGE/$(basename "$extra")" ]; then
    cp "$extra" "$STAGE/"
    copy_deps "$extra"
  fi
done

# The package's own files. The updater, the installer and the uninstaller read it, so that they can tell them from files
# the player put in the folder.
list=$(cd "$STAGE" && { find . -type f | sed 's|^\./||'; echo package-files.txt; } | LC_ALL=C sort)
if grep -n '[^ -~]' <<< "$list"; then echo "File names in the package have to be ASCII" >&2; exit 1; fi
printf '%s\n' "$list" > "$STAGE/package-files.txt"

zip -r -9 "${STAGE}.zip" "$STAGE"
# Check the actual archive, including placement next to the executable. unzip -t alone succeeds for a file that is
# not there. The licences require their texts to come with the program.
unzip -tq "${STAGE}.zip"
contents=$(unzip -Z1 "${STAGE}.zip")
for file in chiaki.exe libcpp-steam-tools.dll COPYING THIRD-PARTY.md LICENSES/AGPL-3.0-only-OpenSSL.txt \
  LICENSES/Apache-2.0.txt LICENSES/MIT.txt package-files.txt Qt6Core.dll CHANGES-FORK.md; do
  grep -Fxq "$STAGE/$file" <<< "$contents" || { echo "Missing in the package: $file" >&2; exit 1; }
done
ls -lh "${STAGE}.zip" build/gui/chiaki.exe
