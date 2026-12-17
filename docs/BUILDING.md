# Building on Windows

## Requirements

- Visual Studio 2022 (or Build Tools 2022) with the **Desktop development with C++** workload and the **Windows 11 SDK 10.0.22621**
- CMake 3.28 or newer
- Git

## Build and test

```powershell
git clone https://github.com/lakshitha1629/PlayoutForge.git
cd PlayoutForge
cmake --preset windows-x64
cmake --build --preset windows-x64
ctest --preset windows-x64
```

The first configure step downloads the OBS Studio sources and dependencies listed in `buildspec.json`, and GoogleTest. The plugin is written to `build_x64\RelWithDebInfo\playoutforge.dll`.

The `windows-ci-x64` preset is the one used on GitHub. It treats compiler warnings as errors.

## Install your build

Close OBS Studio, then run:

```powershell
cmake --install build_x64 --config RelWithDebInfo --prefix C:\ProgramData\obs-studio\plugins
```

## Create a package

```powershell
.\scripts\package.ps1
```

This writes the ZIP, its checksum and the debug symbols to `release\`.
