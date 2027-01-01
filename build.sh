#!/usr/bin/env bash
# Builds the playable game from your own cartridge image on macOS or Linux:
#
#     bash build.sh '/path/to/River City Ransom (USA).nes'
#
# The result is in build-public. It contains the game's code: keep it to yourself.
set -euo pipefail
root="$(cd -- "$(dirname -- "$0")" && pwd)"
rom="${1:?Usage: bash build.sh /path/to/your-cartridge.nes}"
rom="$(cd -- "$(dirname -- "$rom")" && pwd)/$(basename -- "$rom")"
for tool in git cmake ninja cc c++; do
    command -v "$tool" >/dev/null || { echo "Missing build tool: $tool (see README.md)" >&2; exit 1; }
done
exec cmake "-DROM=$rom" ${RCR_TEST_ROM:+-DTEST_ROM=ON} -P "$root/build.cmake"
