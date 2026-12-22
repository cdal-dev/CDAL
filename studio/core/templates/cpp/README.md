# {{NAME}}

A Crimson Desert mod built on [CDAL](https://github.com/cdal-dev/CDAL).

**Requires CDAL 0.2 or later.** Install CDAL once from its releases page; this mod doesn't include `cdal.dll`.

## Build

1. Install Visual Studio 2022 with "Desktop development with C++", and CMake.
2. Unzip `CDAL-SDK-<version>.zip` (CDAL releases page) somewhere, for example `C:\CDAL-SDK`.
3. In this folder:
   ```
   cmake -S . -B build -A x64 -DCDAL_SDK="C:\CDAL-SDK"
   cmake --build build --config Release
   ```
4. Copy `build\Release\{{TARGET}}.asi` into the game's `bin64` folder.

## Test

Start the game and load a save. `{{TARGET}}.log` (next to `{{TARGET}}.asi`) says which features are on, and
`bin64\CDAL\hooks.log` lists every hook the mod placed through CDAL. CDAL Companion's **Live log** shows both while you play.
