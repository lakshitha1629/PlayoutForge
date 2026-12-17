# Installing PlayoutForge

## Requirements

- Windows 10 or 11, 64-bit
- OBS Studio. Version 32.2.2 is tested. The plugin is built against OBS Studio 31.1.1, so older versions are not expected to work.

## Install

1. Download `playoutforge-<version>-windows-x64.zip` from [Releases](https://github.com/lakshitha1629/PlayoutForge/releases).
2. Close OBS Studio.
3. Open `C:\ProgramData\obs-studio\plugins` in File Explorer by pasting the path into the address bar. `ProgramData` is a hidden folder. Create `obs-studio\plugins` if it is missing.
4. Extract the ZIP there. You should now have:

   ```text
   C:\ProgramData\obs-studio\plugins\playoutforge\
   ├── bin\64bit\playoutforge.dll
   ├── data\manifest.json
   ├── data\locale\en-US.ini
   └── LICENSE
   ```

5. Start OBS Studio and turn on **Docks → PlayoutForge**. The Manager is under **Tools → PlayoutForge Manager**.

### Check the download (optional)

Compare the output of this command with the `.sha256` file next to the ZIP:

```powershell
Get-FileHash .\playoutforge-0.1.0-windows-x64.zip -Algorithm SHA256
```

### Portable OBS

A portable copy of OBS uses its own folders. From the ZIP, copy:

- `playoutforge\bin\64bit\playoutforge.dll` to `<OBS folder>\obs-plugins\64bit\`
- the contents of `playoutforge\data` to `<OBS folder>\data\obs-plugins\playoutforge\`

## Update

1. In OBS, export your scenes with **Scene Collection → Export**.
2. Close OBS Studio.
3. Extract the new ZIP over the old folder and replace the files.

Your playlist, schedule and settings are stored elsewhere and are kept.

## Remove

Close OBS Studio and delete `C:\ProgramData\obs-studio\plugins\playoutforge`. To delete your playlist, schedule and settings as well, delete `%APPDATA%\obs-studio\plugin_config\playoutforge`.

Remove the **PlayoutForge Player** source from your scenes, because OBS cannot show it without the plugin.

## Troubleshooting

**PlayoutForge is not in the Docks menu.**
Check that `playoutforge.dll` is in exactly the folder shown above. A common mistake is an extra folder from extracting the ZIP. Then open **Help → Log Files → View Current Log** in OBS and search for `playoutforge`.

**An item has a ⚠ mark.**
The file was moved, renamed or deleted. PlayoutForge skips it during playback. Put the file back or add it again.

**The playlist plays, but the picture does not change.**
PlayoutForge Player is added to the scene that was selected when you first pressed play. Switch to that scene, or add the existing source to your current scene.

**A scheduled event did not run.**
OBS must be running. If it was closed, an event still runs when OBS starts within 5 minutes of its time. After that it is skipped. The history is under **Guardian → Incidents**.

**Something else is wrong.**
Open an [issue](https://github.com/lakshitha1629/PlayoutForge/issues/new/choose) and attach the OBS log. Remove private links from it first.
