# User guide

Day-to-day control is in the **PlayoutForge** dock (**Docks → PlayoutForge**). Media preparation and playlist editing are in the **PlayoutForge Manager** (**Tools → PlayoutForge Manager**, or **Manager…** in the dock).

The top of the dock shows whether the playlist is playing, whether the stream is live, the item on air with elapsed and remaining time, what plays next, and a countdown to the next scheduled event.

## Playlist

- Add video, audio and image files with **Add…**, or drop them from File Explorer at any position.
- Drag to reorder, or use the up and down buttons. Delete removes items. Enter or a double-click plays one.
- Right-click an item for **Play now**, **Open containing folder** and **Remove**.
- Repeat can be off, all or one. Shuffle is next to it.
- Missing files are marked ⚠ and skipped during playback.
- Editing the playlist never interrupts the item on air.
- **More** has M3U/M3U8 import and export, undo and redo, and **Clear**, which asks for confirmation.

Playback goes through a source named **PlayoutForge Player**. It is created and added to the current scene the first time you play something. Move, crop or filter it like any other source.

## Manager

![Trimming a clip and adding it to the playlist](media/manager.gif)

- **Media Library:** import files or folders, check their format and length, and set Mark In and Mark Out.
- **Playlist:** shows the library, the playlist and the properties of the selected item side by side. Drag media in, reorder, duplicate and remove items, rename them, and set trim marks or an image duration for each one. The table shows start offsets, play lengths and the total.

Selecting or previewing an item never puts it on air. Trim marks do not change your files. If you change the item on air, the change takes effect the next time it plays.

## Schedule

![A daily event starting the playlist](media/schedule.gif)

- Events run once, every day, or weekly on the weekdays you choose. Times are local, and daylight-saving changes are handled.
- An event can start or stop the playlist, start or stop streaming, or switch scenes.
- Right-click an event to run it now, or to enable or disable it.
- If OBS was closed when an event was due, the event still runs when OBS starts within 5 minutes. After that it is skipped. Restarting OBS never runs an event twice.

## Guardian

- **Restart the stream automatically if it fails:** OBS first tries to reconnect by itself. When OBS gives up, the Guardian starts the stream again. Each retry waits twice as long as the one before, up to 2 minutes. You choose the first delay and the maximum number of attempts. A stream you stop yourself is never restarted.
- **Fallback scene:** the scene to show when no playlist item can be played.
- **Resume the playlist where it left off when OBS starts:** if the playlist was on air when OBS closed or crashed, it continues from the same item and position.
- **Incidents:** a history of stream failures, restarts, scheduled actions and resumes. Every entry also goes to the OBS log.

## Where your data is stored

The playlist, schedule, settings and playout state are JSON files in `%APPDATA%\obs-studio\plugin_config\playoutforge`. If a file cannot be read, PlayoutForge renames it to `*.corrupt` instead of overwriting it.

## Known limitations

- Schedules only run while OBS is running.
- The Stream Guardian watches the main stream only, not recordings or the virtual camera.
- An item follows without a gap only if it could be opened in time. A trimmed video has to be played from the keyframe before Mark In, so it may need longer than a very short item before it lasts. Until it is ready, the last picture stays on air. The same happens when you jump to an item that is not next, and after a file that cannot be opened.
- Network streams are opened only when they are due.
- Items are cut together; fades between items are not available yet.
- The playlist waits at the end of an item while you hold something in mid-drag without moving the mouse.
- Only Windows x64 is built and tested.

## Manual test checklist

Run these checks before a release, or before you rely on a new setup.

1. Add a few files, then rename one so that it is missing. Press play. The missing file is skipped, and the dock shows elapsed and remaining time.
2. Drag items to reorder them while playing. The item on air keeps playing.
3. Schedule a **Start playlist** event two minutes ahead. The dock counts down, playback starts on time, and the event appears under **Guardian → Incidents**.
4. Turn on resume, press play, close OBS in the middle of an item and start it again. Playback continues from the same position.
5. Turn on automatic restart, stream to a test server, then block the connection. After OBS stops reconnecting, the Guardian shows "Restarting the stream in…" and retries.
