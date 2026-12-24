#!/usr/bin/env bash
# Build bin/Win/WowClient64.exe on Linux: Microsoft's cl.exe under Wine, driven by the native CMake and Ninja.
#
#   MSVC_WINE   compiler folder made by https://github.com/mstorsjo/msvc-wine (required)
#   BUILD_DIR   default <repo>/build
#   JOBS        compilers at once, default 4
#   WINEPREFIX  default ~/.wine-msvc
set -Eeuo pipefail

src=$(cd "$(dirname "$0")/../.." && pwd)
build=${BUILD_DIR:-$src/build}
jobs=${JOBS:-4}
tools=${MSVC_WINE:?set MSVC_WINE to the msvc-wine compiler folder}/bin/x64
export WINEPREFIX=${WINEPREFIX:-$HOME/.wine-msvc}
export WINEDEBUG=${WINEDEBUG:--all}
[ -d /opt/wine-stable/bin ] && PATH=/opt/wine-stable/bin:$PATH
export PATH=$tools:$PATH

command -v wine64 >/dev/null || command -v wine >/dev/null || { echo "Wine is not installed" >&2; exit 1; }
[ -x "$tools/cl" ] || { echo "no compiler at $tools" >&2; exit 1; }

# One Wine server for the whole build: starting a new one for every file is slow.
wineboot -u >/dev/null 2>&1 || true
wineserver -p
trap 'wineserver -k || true' EXIT

cmake -G Ninja -S "$src" -B "$build" \
    -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_PROCESSOR=AMD64 -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="$tools/cl" -DCMAKE_CXX_COMPILER="$tools/cl" \
    -DCMAKE_RC_COMPILER="$tools/rc" -DCMAKE_MT="$tools/mt" \
    -DPython3_EXECUTABLE="$(command -v python3)" \
    -DMADOS_DEV_CLIENT_AUTOMATION=OFF -DWOWCLIENT_CRASH_LOG=OFF -DWOWDECOMP_DISABLE_SIGNATURE_CHECKS=OFF \
    -DWOWDECOMP_VULKAN=ON -DWOWDECOMP_LUMEN=ON -DWOWDECOMP_FSR=ON -DWOWDECOMP_DLSS=ON \
    -DWOWDECOMP_FAST_CLIP_SPANS=ON -DWOWDECOMP_FRAME_QUANTILES=ON -DWOWDECOMP_REUSE_SHADER_MEMO=ON \
    -DWOWDECOMP_LTCG=OFF -DWOWDECOMP_RELEASE_PDB=OFF

# These need several GB each, so they are compiled one at a time before the rest.
gx=Engine/Source/Gx/CMakeFiles/GxVulkan.dir/CGxDeviceVulkan
ninja -C "$build" -j 1 $gx/hd/fsr/HdFsrSkin.cpp.obj $gx/hd/fsr/HdFsrWind.cpp.obj $gx/wxl/src/vulkan/pipelines/State.cpp.obj
ninja -C "$build" -j "$jobs" WowClient

ls -l "$src/bin/Win/WowClient64.exe"
