# PlayoutForge

**Plan. Automate. Broadcast.**

PlayoutForge is a free, open-source broadcast automation project for OBS Studio. Its goal is playlist management, broadcast scheduling, automated 24/7 streaming, scene switching, stream monitoring and failure recovery.

## Project status

PlayoutForge is in early development and has no release yet. The current code is a minimal OBS plugin that loads into OBS Studio and writes a log entry. No user-facing features are implemented yet.

## Compatibility

| | |
|---|---|
| Operating system | Windows x64 (Linux and macOS are not yet supported) |
| Built against | OBS Studio 31.1.1 sources |

## Building on Windows

Requirements:

- Visual Studio 2022 (or Build Tools 2022) with the **Desktop development with C++** workload and the **Windows 11 SDK 10.0.22621**
- CMake 3.28 or newer (3.30.5 recommended)
- Git

The first configure step downloads the OBS Studio sources and OBS pre-built dependencies listed in `buildspec.json`.

```powershell
cmake --preset windows-x64
cmake --build --preset windows-x64
```

The plugin is written to `build_x64\RelWithDebInfo\playoutforge.dll`.

### Installing a development build

Close OBS Studio, then install the build into the OBS per-machine plugin folder:

```powershell
cmake --install build_x64 --config RelWithDebInfo --prefix C:\ProgramData\obs-studio\plugins
```

This creates `C:\ProgramData\obs-studio\plugins\playoutforge\` containing `bin\64bit\playoutforge.dll` and the `data\` folder (`manifest.json` and `locale\`).

To uninstall, delete `C:\ProgramData\obs-studio\plugins\playoutforge`.

## Licence

PlayoutForge is licensed under the GNU General Public License, version 2 or (at your option) any later version. See [LICENSE](LICENSE).

The build system is derived from the official [OBS plugin template](https://github.com/obsproject/obs-plugintemplate) at commit `3e7d7ac3b5342cd7d9b88890b9c70b472d1520fc`, licensed under GPL-2.0.

## Disclaimer

PlayoutForge is an independent project. It is not affiliated with or endorsed by the OBS Project.
