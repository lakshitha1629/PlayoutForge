<p align="center">
  <img src="docs/media/logo.png" alt="PlayoutForge logo" width="140"><br>
  <b>PlayoutForge</b><br>
  Plan. Automate. Broadcast.<br><br>
  <a href="#install">Install</a> •
  <a href="#first-broadcast-in-five-steps">Quick start</a> •
  <a href="docs/USER_GUIDE.md">User guide</a> •
  <a href="docs/BUILDING.md">Build</a> •
  <a href="CHANGELOG.md">Changelog</a> •
  <a href="https://lakshitha1629.github.io/PlayoutForge/">Website</a>
</p>

<p align="center">
  <a href="https://github.com/lakshitha1629/PlayoutForge/actions/workflows/build.yml"><img src="https://github.com/lakshitha1629/PlayoutForge/actions/workflows/build.yml/badge.svg" alt="Build status"></a>
  <a href="https://github.com/lakshitha1629/PlayoutForge/releases"><img src="https://img.shields.io/github/v/release/lakshitha1629/PlayoutForge?include_prereleases&label=release" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--2.0--or--later-blue" alt="Licence: GPL-2.0-or-later"></a>
</p>

PlayoutForge is a free, open-source plugin that runs a TV-style channel from OBS Studio. Load your videos, music and images into a playlist, set the times they should play, and let OBS run the broadcast. If the stream drops, PlayoutForge can start it again.

Everything runs on your own computer, with no account, subscription or tracking.

> [!NOTE]
> PlayoutForge is at an early stage (0.1). Rehearse your whole broadcast before you rely on it.

## See it in action

[Watch the full demo](https://lakshitha1629.github.io/PlayoutForge/#demos) (under two minutes, no sound)

### Play a playlist

Items follow each other without a black gap, because the next one is opened ahead of time.

![The dock plays a station ident, an image and a news clip one after another, then a trimmed music clip and the weather](docs/media/playout.gif)

### Trim clips and build the playlist

Preview off air, mark where a clip starts and ends, then drag it into the playlist. Your files are never changed.

![A music clip is previewed and trimmed in the Manager, then dragged into the playlist](docs/media/manager.gif)

### Put it on a schedule

Start the playlist at a set time, once, every day or on chosen weekdays.

![A daily event is added, and the playlist starts by itself when the time comes](docs/media/schedule.gif)

## Features

| | |
|---|---|
| **Playlist** | Video, audio and images, repeat, shuffle, drag and drop, M3U/M3U8 import and export. Missing files are skipped. |
| **Manager** | Media library, off-air preview, Mark In and Mark Out, image durations, undo and redo |
| **Schedule** | Start or stop the playlist, start or stop streaming, or switch scenes: once, daily or weekly |
| **Stream Guardian** | Restarts a stream that failed, with growing delays between attempts |
| **Recovery** | Fallback scene when nothing can be played, and resume from the same position after a restart or crash |

## Install

You need **Windows 10 or 11 (64-bit)** and **OBS Studio**. PlayoutForge is tested with OBS Studio 32.2.2.

1. Download `playoutforge-<version>-windows-x64.zip` from [Releases](https://github.com/lakshitha1629/PlayoutForge/releases). If there is no release yet, [build it yourself](docs/BUILDING.md).
2. Close OBS Studio.
3. Extract the ZIP into `C:\ProgramData\obs-studio\plugins`. Create the folder if it does not exist.
4. Start OBS Studio and turn on **Docks → PlayoutForge**.

[docs/INSTALL.md](docs/INSTALL.md) covers checking the download, portable OBS, updating, removing and troubleshooting.

## First broadcast in five steps

1. Select the scene that should show your programme.
2. In the PlayoutForge dock, click **Add…** and choose your files.
3. Press play. OBS adds a source named **PlayoutForge Player** to the scene.
4. Open the **Schedule** tab, click **Add…** and choose when the playlist should start.
5. Set up your streaming service in **Settings → Stream** as usual. Then start streaming yourself, or schedule that too.

To stay on air around the clock, follow [how to run a 24/7 stream](docs/24_7_STREAM.md). For timetables, see [how to schedule videos](docs/SCHEDULE_VIDEOS.md).

## How it works with OBS

PlayoutForge is an ordinary OBS plugin, so it fits into the setup you already have.

- **Scenes:** PlayoutForge Player is a normal source. Move, crop, resize or filter it, and place logos and text above it.
- **Audio:** the player has its own channel in the OBS audio mixer.
- **Streaming and recording:** OBS does both, with your own settings. PlayoutForge never sees your stream key.
- **Preview:** previewing in the Manager does not put anything on air.

## Known limitations

- Only Windows x64 is supported.
- OBS must be running for schedules to work.
- The Stream Guardian watches the main stream, not recordings or the virtual camera.
- Items are cut together; fades between items are not available yet.
- A trimmed video that follows a very short item may need longer to open. The last picture stays on air until it is ready.

The [user guide](docs/USER_GUIDE.md#known-limitations) has the full list.

## Contributing

Bug reports, ideas and pull requests are welcome. Start with [CONTRIBUTING.md](CONTRIBUTING.md), and report security problems as described in [SECURITY.md](SECURITY.md).

## Licence

PlayoutForge is licensed under the GNU General Public License, version 2 or (at your option) any later version. See [LICENSE](LICENSE).

The build system is derived from the official [OBS plugin template](https://github.com/obsproject/obs-plugintemplate) at commit `3e7d7ac3b5342cd7d9b88890b9c70b472d1520fc`, licensed under GPL-2.0.

PlayoutForge is an independent project. It is not affiliated with or endorsed by the OBS Project.
