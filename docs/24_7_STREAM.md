# How to run a 24/7 stream with OBS Studio

To keep a channel on air all day, OBS needs three things it doesn't do by itself: play a long list of files in order, start programmes at set times, and start the stream again after a failure. PlayoutForge is a free plugin that adds them. The rest is setting up the computer so that nothing interrupts it.

You need a 64-bit Windows 10 or 11 computer that can stay on, OBS Studio, and an upload connection that is comfortably faster than your stream's bitrate.

## 1. Build a playlist that repeats

1. [Install PlayoutForge](INSTALL.md) and turn on **Docks → PlayoutForge**.
2. Select the scene that should show your programme.
3. In the dock, click **Add…** and choose your videos, music and images.
4. Set **Repeat** to **All**, so the list starts again after the last item.
5. Press play.

The next item is opened before the current one ends, so there is normally no black gap between them. If a file is missing, it is skipped. Logos, clocks and text go above **PlayoutForge Player** in the scene, like above any other source.

## 2. Prepare for failures

Open the **Guardian** tab:

- Turn on **Restart the stream automatically if it fails**. OBS tries to reconnect first. When it gives up, the Guardian starts the stream again, and waits longer between attempts each time.
- Choose a **Fallback scene**, such as a "We'll be right back" card. It appears if nothing in the playlist can be played.
- Turn on **Resume the playlist where it left off when OBS starts**. After a crash or a restart, the programme continues from the same item and position.

In OBS, check that **Settings → Advanced → Automatically Reconnect** is on too.

## 3. Keep the computer awake

- In the Windows power settings, set sleep to **Never**.
- Set **Active hours** in Windows Update, and install updates yourself at a quiet time.
- To open OBS when you sign in, press Windows+R, enter `shell:startup`, and put a shortcut to OBS there. Add `--startstreaming` to the end of the shortcut's target if OBS should also go live.

OBS may ask a question when it opens after a crash. Until someone answers it, nothing plays, so check on an unattended computer now and then.

## 4. Choose what is on when

A single loop gets repetitive. Use the **Schedule** tab to start the playlist, switch scenes, or stop and start the stream at set times. [How to schedule videos in OBS](SCHEDULE_VIDEOS.md) explains it.

## 5. Rehearse

Stream to a private or unlisted broadcast for at least a day before you announce anything. While it runs, unplug the network for a few minutes and see that the stream comes back. Everything that happened is listed under **Guardian → Incidents**.

PlayoutForge is an early version, and its automatic restart hasn't been proven on every streaming service. This test tells you whether it works with yours.

## Before you go live

**Rights.** Use only video and music you may broadcast. Owning a file or paying for a streaming subscription doesn't cover it.

**Your service's rules.** Some services limit how long one broadcast can be, or how much of it they keep as a recording. Check before you plan a channel around one endless stream.

**Where to send it.** OBS can stream to any service in **Settings → Stream**. To run the streaming server yourself and show the channel on your own website, see [Castnody](https://lakshitha1629.github.io/Castnody/), a free streaming server by the same author.
