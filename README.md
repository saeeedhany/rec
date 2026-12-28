# rec

A small screen recorder for Linux on X11. Press a key, drag a region or click a window, and it records. Press another key and it is saved.

![A snake game is selected with a red frame, recorded, and played back next to the original](docs/demo.webp)

## Shortcuts

![A keyboard with every shortcut marked. Super, shift and r starts. Super, ctrl and s stops. The rest are super and ctrl with one key.](docs/shortcuts.svg)

These are the shortcuts used here. `rec` does not set them itself, so copy them from [Shortcuts for sxhkd](#shortcuts-for-sxhkd) and change any you like.

See how these work: [draw](#drawing), [zoom](#zoom), [keys and clicks](#pressed-keys-and-mouse-clicks), [sound from one app](#sound-from-one-app), [trim](#trim-and-share).

## What it does

1. Record a region, a window, the part of the screen a window covers, a monitor, or only sound.
2. A recorded window can move or be covered, and the video still shows only the window.
3. Show pressed keys and mouse clicks for tutorials and bug reports.
4. Hold a key to zoom in on the pointer while recording.
5. Draw lines, arrows and circles on the screen, and undo them.
6. Switch the microphone on and off in the middle of a recording.
7. Record the sound of one app and leave everything else out.
8. Keep the last 30 seconds in memory and save them after something happened.
9. Play, trim, shrink or turn a recording into a gif from its notification.
10. Everything is set in one `config.h`.

It runs on X11 only, not Wayland. It is used and tested on an AMD laptop. NVIDIA and Intel are not tested yet.

## Commands

    rec select   drag to record a region, click to record a window
    rec area     click a window to record the screen area it covers
    rec full     record the monitor under the pointer
    rec last     record the last target again
    rec sound    record only sound to an mp3 file
    rec mic      turn the microphone on or off
    rec app      choose one app to record sound from, or all sound
    rec replay   turn instant replay on or off
    rec save     save the last seconds of the replay
    rec keys     show or hide the keys you press
    rec clicks   show or hide a ring around mouse clicks
    rec zoom     zoom in on the pointer while its key is held
    rec draw     draw on the screen while its key is held
    rec pause    pause or resume
    rec stop     stop and save

Running `select`, `area`, `full` or `last` while recording stops and saves. Escape or right click cancels a selection.

## Install

    make install
    make helper

`make install` builds everything and puts it in `~/.local`. Change `PREFIX` in `config.mk` to put it elsewhere. The first build takes several minutes because it includes FFmpeg.

`make helper` asks for your password. It installs `gsr-kms-server` in `/usr/local/bin` with the permission to read the screen, which recording a region or the full screen needs. Run it again when `recorder/kms` changes. Windows can be recorded without it.

On Arch, this installs what the build needs:

    sudo pacman -S --needed base-devel git python nasm libx11 libxss libxi libxrandr libxcomposite libxfixes libxdamage libxcb libva libdrm libpulse libpipewire libglvnd libcap pango cairo libxkbcommon vulkan-headers vulkan-icd-loader libnotify

The buttons on a saved recording and the `rec app` list use these, and each one can be changed in `config.h`:

    sudo pacman -S --needed dmenu mpv ffmpeg xclip nnn

SoX also installs a command called `rec`. If you have both, the first one in your `PATH` runs.

Building needs a C compiler, make, git, python, nasm and the development files of X11, Xss, XCB, libva, libdrm, libpulse, PipeWire, XInput, Xfixes, Pango, Cairo, xkbcommon, libcap and Vulkan. Running also needs notify-send.

## Customize

Edit `config.h` and run `make install` again. The first build creates it from `config.def.h`.

A short message says how to stop, and recording waits until it is gone. If you change the stop shortcut, change `starttext` too. Set `startdelay` to 0 to start at once.

When a recording is saved, the notification offers play, copy file, trim, fit in 10 MB, gif, open folder and trash. With dunst, middle click it to open the menu. Dunst needs a working `dmenu` setting for that. Change the choices in `actions`: each one is a label and a shell command, and `$1` is the saved file. The defaults use mpv, ffmpeg, xclip, st, nnn and gio.

The microphone is off until you run `rec mic`, and it is off again after you log out. The start message says when it is on. You can switch it in the middle of a recording, and the microphone is only open while it is on.

`audio` lists what is recorded. Sources joined with `|` are mixed into one track, and `mic:` marks the one that `rec mic` switches. `volume:100:` is the volume in percent. Lower the numbers if a loud mix sounds distorted, or raise the microphone if your voice is too quiet.

To add a mode, write a pick function in `rec.c` and add it to the `modes` list.

## Shortcuts for sxhkd

    super + shift + r
        rec select

    super + ctrl + r
        rec full

    super + ctrl + shift + r
        rec area

    super + ctrl + l
        rec last

    super + ctrl + shift + a
        rec sound

    super + ctrl + m
        rec mic

    super + ctrl + o
        rec app

    super + ctrl + k
        rec keys

    super + ctrl + c
        rec clicks

    super + ctrl + z
        rec zoom

    super + ctrl + d
        rec draw

    super + ctrl + b
        rec replay

    super + ctrl + v
        rec save

    super + ctrl + p
        rec pause

    super + ctrl + s
        rec stop

## Drawing

![A line of code is circled, an arrow points at it, a wavy line is drawn and undone, then everything is cleared](docs/draw.webp)

Hold the key that runs `rec draw` and use the mouse:

    drag left            draw freehand
    shift and drag left  circle
    drag right           arrow
    alt and drag left    arrow too
    click right          undo, again for the one before

Let go and the drawing stays while the mouse works normally again. Hold the key again to add more. Tap it quickly to clear everything. When the recording stops, the drawing clears by itself.

Drawings zoom with the picture, and click rings are hidden while you draw. It also works without recording. Run it from a shortcut, because without a held key it ends at once. Set `drawcolor` and `drawwidth` in `config.h`.

In a recorded window, drawings need `popups` set to 1. They stay where they are on the screen if the window moves.

## Zoom

![The recording zooms in on the code and follows the pointer, then zooms out](docs/zoom.webp)

`rec zoom` zooms the recording in on the pointer while the key that started it is held, and back out when you let go. Only the video zooms, your screen does not change. Run it from a shortcut, because without a held key it ends at once.

The picture stays still for small movements and follows larger ones. Clicks zoom with the picture. The keys from `rec keys` keep their place and size in the video, and while you record a region or the full screen they leave your own screen until the zoom ends.

Set how close it gets with `zoomlevel`, from 1 to 10, and how long the movement takes in milliseconds with `zoomtime`, from 50 to 5000. Text gets softer at higher levels, because the video cannot show more detail than the screen has.

It works in every mode with a picture and in instant replay.

## Pressed keys and mouse clicks

![Typed keys appear at the bottom and a ring follows a mouse drag](docs/keys.webp)

`rec keys` shows the keys you press at the bottom of what is being recorded, and running it again hides them. It works in every mode, including a single window when `popups` is 1. It is off after you log in.

Everything you type is visible while it is on, passwords included. Keys pressed while a program has locked the keyboard, such as a screen locker, are not shown.

Change the font, colors, position and time with the `key` settings in `config.h`.

`rec clicks` draws a ring around the pointer when you click, and running it again turns it off. The ring is thick while the button is down and follows a drag. Left, middle and right clicks have their own colors, set in `clickcolors`. Change the size, line width and time with `clicksize`, `clickwidth` and `clicktime`.

It works in every mode, including a single window when `popups` is 1, and together with `rec keys`. It is off after you log in.

## Sound from one app

![An app is picked from a list, the microphone is turned on, and the start message shows both](docs/sound.webp)

`rec app` lists the apps that are playing sound. Pick one, and the next recordings contain only its sound, plus your microphone if that is on. Pick `all sound` to go back. The choice is forgotten when you log out, and the start message shows it while it is set.

An app is remembered by name, so it can be closed and opened again, even in the middle of a recording. You can also type the name of an app that is not playing yet. If it never plays, the recording has no sound from it.

The choice replaces `default_output` in `audio`. It works in every mode. Instant replay uses the choice from when it was turned on. It needs PipeWire. The list is shown with dmenu, and `appmenu` in `config.h` changes that to any program that reads lines and prints the chosen one.

## Trim and share

![Trim is picked from the menu of a saved recording, the start and end are marked, and a new file is saved](docs/trim.webp)

These are in the menu of a saved recording. Each one makes a new file next to the original, never changes the original, and then offers the same menu for the new file.

Trim opens the video in mpv. Go to the first moment and press `i`, go to the last one and press `o`, then press enter to save or `q` to cancel.

Fit in 10 MB makes a smaller mp4 for chat apps. Change the size by editing `share small 10` in `actions`.

Gif is limited to one minute. `share gif 12 640` means 12 frames per second and up to 640 pixels wide.

Run `rec menu FILE` to get the menu for any older recording.

## Low disk space

You get a warning when less than `diskwarn` MB is free. At `diskstop` MB the recording stops and is saved, and a new one does not start. Set both to 0 to turn this off. Instant replay does not check.

## Time limit

    rec -t 10m full

stops and saves by itself after 10 minutes. It works with select, area, full, last and sound. The time is in seconds, or ends in `s`, `m` or `h`. Paused time does not count.

## Instant replay

`rec replay` keeps the last 30 seconds of the full screen in memory, and `rec save` writes them to a video without stopping. Nothing is written to disk until you save. Run `rec replay` again to turn it off. It is off after you log in.

Set the length in seconds with `replaytime`, and change `replaytext` to match. `rec mic` also switches the microphone in the replay. Normal recordings work while replay is on.

Replay records all the time, so it uses some battery. It does not keep the screen awake.

## Popups

Menus and dialogs of a recorded window are part of the video. Set `popups` to 0 in `config.h` to leave them out.

## Screen sleep

The screen does not turn off or lock by itself while recording. Pausing or stopping gives the normal timer back. You can still lock it yourself. Set `keepawake` to 0 in `config.h` to turn this off.

## Limits

The part of a popup that hangs outside the window is cut off. Use `rec area` or `rec select` to include it.

If a recorded window is resized, the video keeps its size and the content is scaled to fit.

Very small targets are padded to the smallest size the encoder accepts.

## Test

    make test

The tests need more programs. On Arch:

    sudo pacman -S --needed xorg-server-xvfb xdotool xterm xorg-xwininfo xorg-xprop xorg-xset ffmpeg python

## Credits and license

The recording itself is done by a fork of [gpu-screen-recorder](https://git.dec05eba.com/gpu-screen-recorder/about/) by dec05eba, in `recorder/`. rec would not exist without it.

Everything here is licensed under GPL 3. See `LICENSE`, and `recorder/external_licenses` for the libraries it includes.
