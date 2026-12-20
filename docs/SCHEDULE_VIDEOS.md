# How to schedule videos in OBS Studio

OBS Studio can play a video file, but it has no timetable. To start videos at a set time you need a plugin. With PlayoutForge, which is free, you put the videos in a playlist and add an event that starts it once, every day or on chosen weekdays.

![A daily event is added, and the playlist starts by itself when the time comes](media/schedule.gif)

## Schedule a playlist

1. [Install PlayoutForge](INSTALL.md) and turn on **Docks → PlayoutForge**.
2. Select the scene that should show the videos.
3. On the **Playlist** tab, click **Add…** and choose your files. Drag them into order.
4. On the **Schedule** tab, click **Add…** and give the event a name.
5. Leave **Action** on **Start playlist**. Set **Repeat** to once, every day or weekly, choose the time, and click **OK**.

The top of the dock now counts down to the event. Keep OBS open: events only run while it is running.

## What an event can do

| Action | Example |
|---|---|
| Start playlist | The evening programme begins at 19:00 |
| Stop playlist | The programme ends at 23:00 |
| Start streaming | Go live five minutes before the show |
| Stop streaming | End the broadcast after the show |
| Switch scene | Show a "Starting soon" card |

For a full evening, combine them:

1. 18:50, switch to the "Starting soon" scene.
2. 18:55, start streaming.
3. 18:59, switch to the scene for your programme.
4. 19:00, start the playlist.

Switch to the programme scene before the playlist starts. If **PlayoutForge Player** isn't in the scene on air when an item begins, it is added to that scene. For the same reason, stop the playlist before you switch to a scene that shouldn't show it.

## If OBS was closed

An event that was missed by less than 5 minutes runs as soon as OBS opens. After that it is skipped, so an old programme never starts in the middle of the next one. Restarting OBS doesn't run the same event twice.

Times follow the computer's clock and time zone, including daylight-saving changes.

## Without a plugin

OBS has a **VLC Video Source** if VLC is installed. It plays a list of files in a loop, which is enough if the videos only need to repeat. It can't start at a set time. For that you would have to start it by hand, or control OBS from a script.

## If an event didn't run

Look under **Guardian → Incidents**. It lists every event that ran, and why one failed. Most often OBS wasn't running, the event was disabled, or the playlist was empty.

To keep a channel on air around the clock, see [how to run a 24/7 stream](24_7_STREAM.md).
