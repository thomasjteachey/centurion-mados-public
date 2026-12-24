# Centurion client (Mados)

The native x64 game client of the Centurion realms: Mado's Azeroth Remastered (an HD Vulkan renderer on the
wowdecomp decompilation of the 3.3.5a client) plus Centurion's own changes, such as gamepad support, Edit Mode,
the combined backpack, the swing timer, ragdoll deaths, held lights and the Centurion options pages.

It is source code only. To run it you need a complete World of Warcraft 3.3.5a (12340) client; no game data is here.

## Left out on purpose

| What | Why | Where to get it |
|---|---|---|
| `ThirdParty/DLSS/include`, `ThirdParty/DLSS/lib` | NVIDIA's licence does not allow passing the SDK on | `Tools/linux/fetch-dlss.sh` downloads the exact version (v310.9.16) from NVIDIA; or build with `-DWOWDECOMP_DLSS=OFF` |
| `WoW/Source/Ui/Centurion/Media` | Interface art, which the build does not read | It reaches players in Centurion's patches |

## Build on Windows

Visual Studio 2022 with *Desktop development with C++*, CMake, Ninja and Python 3. From an x64 Native Tools prompt:

```
cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release -DWOWDECOMP_VULKAN=ON -DWOWDECOMP_LUMEN=ON -DWOWDECOMP_FSR=ON -DWOWDECOMP_DLSS=ON -DWOWDECOMP_LTCG=OFF -DWOWCLIENT_CRASH_LOG=OFF
cmake --build build --target WowClient --parallel 3
```

The client is written to `bin/Win/WowClient64.exe`.

## Build on Linux

The same Microsoft compiler runs under Wine; CMake, Ninja and Python are the native ones.

1. Install Wine, Ninja, CMake and Python 3.
2. Make a compiler folder with [msvc-wine](https://github.com/mstorsjo/msvc-wine).
3. Run `Tools/linux/fetch-dlss.sh`, then `MSVC_WINE=/path/to/that/folder Tools/linux/build-client.sh`.

## Credits

- **Madominator (Mado)**: Mado's Azeroth Remastered, the HD renderer this client is built on
- **Saty (SatyPardus)**: the wowdecomp x64 decompilation
- **Shotboom12**: the [public source copy](https://github.com/Shotboom12/Mados-Azeroth-Remastered) this repository started from
- binana, thunderbrew, whoa, TOMRUS and the WoW modding community

The original README is kept in [docs/upstream-remastered-README.md](docs/upstream-remastered-README.md). Where each part
came from, and the licences of the bundled third-party code, are in [NOTICE.md](NOTICE.md).
