#!/usr/bin/env bash
# Build bin/Win/WowClient64.exe on Linux: Microsoft's cl.exe under Wine, driven by the native CMake and Ninja.
#
#   MSVC_WINE   compiler folder made by https://github.com/mstorsjo/msvc-wine (required)
#   BUILD_DIR   default <repo>/build
#   JOBS        compilers at once, default 4
#   WINEPREFIX  default ~/.wine-msvc
#   MAX_CL_MB   a compiler using more memory than this is stopped, default 4096
#   MIN_FREE_MB the largest compiler is stopped when less memory than this is left, default 3000
set -Eeuo pipefail

src=$(cd "$(dirname "$0")/../.." && pwd)
build=${BUILD_DIR:-$src/build}
jobs=${JOBS:-4}
tools=${MSVC_WINE:?set MSVC_WINE to the msvc-wine compiler folder}/bin/x64
export WINEPREFIX=${WINEPREFIX:-$HOME/.wine-msvc}
export WINEDEBUG=${WINEDEBUG:--all}
if [ -d /opt/wine-stable/bin ]; then PATH=/opt/wine-stable/bin:$PATH; fi
export PATH=$tools:$PATH

command -v wine64 >/dev/null || command -v wine >/dev/null || { echo "Wine is not installed" >&2; exit 1; }
[ -x "$tools/cl" ] || { echo "no compiler at $tools" >&2; exit 1; }

# One Wine server for the whole build, with Wine's services already running and detached. Started by a compile instead,
# they would hold that compile's output open and the build would wait for ever.
mkdir -p "$WINEPREFIX"
wineserver -k 2>/dev/null || true
wineserver -p </dev/null >/dev/null 2>&1 || { echo "the Wine server did not start in $WINEPREFIX" >&2; exit 1; }
trap 'wineserver -k || true' EXIT
wineboot </dev/null >/dev/null 2>&1 || { echo "Wine did not start in $WINEPREFIX" >&2; exit 1; }

cmake -G Ninja -S "$src" -B "$build" \
    -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=AMD64 -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="$tools/cl" -DCMAKE_CXX_COMPILER="$tools/cl" \
    -DCMAKE_RC_COMPILER="$tools/rc" -DCMAKE_MT="$tools/mt" \
    -DPython3_EXECUTABLE="$(command -v python3)" \
    -DMADOS_DEV_CLIENT_AUTOMATION=OFF -DWOWCLIENT_CRASH_LOG=OFF -DWOWDECOMP_DISABLE_SIGNATURE_CHECKS=OFF \
    -DWOWDECOMP_VULKAN=ON -DWOWDECOMP_LUMEN=ON -DWOWDECOMP_FSR=ON -DWOWDECOMP_DLSS=ON \
    -DWOWDECOMP_FAST_CLIP_SPANS=ON -DWOWDECOMP_FRAME_QUANTILES=ON -DWOWDECOMP_REUSE_SHADER_MEMO=ON \
    -DWOWDECOMP_LTCG=OFF -DWOWDECOMP_RELEASE_PDB=OFF

# One runaway cl.exe can take all of a machine's memory in seconds. The build then fails; the machine does not.
memory_guard() {
    local rss pid free
    while sleep 0.5; do
        read -r rss pid < <(ps -u "$(id -u)" -o rss=,pid=,comm= --sort=-rss | awk '$3 == "cl.exe" { print $1, $2; exit }') || continue
        free=$(awk '/^MemAvailable/ { print int($2 / 1024) }' /proc/meminfo)
        if (( rss / 1024 > ${MAX_CL_MB:-4096} || free < ${MIN_FREE_MB:-3000} )); then
            echo "memory guard: stopping cl.exe $pid at $((rss / 1024)) MB, $free MB free" >&2
            kill -9 "$pid" 2>/dev/null || true
        fi
    done
}
memory_guard &
guard=$!
trap 'kill $guard 2>/dev/null; wineserver -k || true' EXIT

ninja -C "$build" -j "$jobs" WowClient

ls -l "$src/bin/Win/WowClient64.exe"
