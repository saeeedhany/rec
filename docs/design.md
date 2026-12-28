# rec: design

## Intent

Record the screen on dwm with one key press: pick a target, record, press again to stop. No menus and no overlay. Customize it by editing `config.h` and rebuilding.

## Approaches considered

1. **Small layer over the stock gpu-screen-recorder package.** This came first. It kept normal pacman updates, but could not fix window capture itself.
2. **Patched copy and plugin next to the package.** This came second. It worked, but had too many parts.
3. **Own fork of gpu-screen-recorder (chosen).** One project, with fixes in the source and FFmpeg linked in.
4. **Own recorder from scratch.** Too much work to reach what already exists.

## Commands

1. `rec select`: crosshair. Drag to record a region, click to record that window. Escape or right click cancels.
2. `rec area`: click a window to record the screen area it occupies. The area does not follow the window.
3. `rec full`: record the monitor under the pointer.
4. `rec last`: record the last target again. It is kept in `$XDG_RUNTIME_DIR/rec.last` until logout. A closed window is refused, even if its id now belongs to another program.
5. `rec mic`: turn the microphone on or off, also in the middle of a recording. `$XDG_RUNTIME_DIR/rec.mic` exists while it is on, so it is off after logout.
6. `rec pause`: pause or resume.
7. `rec stop`: stop and save.

Running `select`, `area`, `full` or `last` while a recording is active stops and saves it.

## Behavior

1. Files go to `~/videos/rec_DATE_TIME.mp4`.
2. A notification appears when a file is saved, and when a recording fails, with the reason.
3. Only one recording runs at a time. A lock in `$XDG_RUNTIME_DIR` holds the process id of the running `rec`, which passes signals on to the recorder. A stale lock is ignored.
4. Before recording, a notification says how to stop. Recording begins after it has closed, so it stays out of the video.
5. The saved notification offers actions from `config.h`. The lock is released first, so a new recording can start while it is open.
6. `rec` starts gpu-screen-recorder directly without a shell, waits for it, and stops it with SIGINT so the file is always finished properly.

## config.h

Output folder, file name format, frame rate, quality, container, audio sources, cursor on or off, selection border color and width, minimum drag size, notification command, and extra recorder arguments. Desktop audio is on and the microphone is off by default.

## Files

`rec.c`, `recorder/`, `recorder.sh`, `config.def.h`, `config.mk`, `Makefile`, `README.md`. C with Xlib and Xrandr, which are already installed. Selection is built in, so slop is not needed.

## Desktop integration

1. sxhkd: `super + shift + r` for select, `super + ctrl + r` for full, `super + ctrl + shift + r` for area, `super + ctrl + l` for last, `super + ctrl + m` for the microphone, `super + ctrl + p` for pause, `super + ctrl + s` for stop. `super + r` is already used by `remote` and stays as it is.
2. dwmblocks: add `gpu-screen-reco` (the process name as Linux shortens it) to the list in the existing `recording` script, so the current REC timer works.

## Non goals

Editing, GIF export, streaming, webcam, Wayland, and a graphical interface.

## Popups

A popup belongs to the recorded window when it is a dialog marked as transient for it, or an unmanaged window opened by the same program connection. The recorder draws its live contents over the window at the matching position and scale, with the mouse on top.

## Sound from one app

`rec app` asks the recorder for the running apps, shows them in `appmenu`, and keeps the choice in `$XDG_RUNTIME_DIR/rec.app` until logout. When a recording starts, `default_output` in `audio` becomes `app:NAME`.

The original recorder linked apps and devices into one shared stream, so it could not change the volume of one of them or switch the microphone in the same track. A track with `mic:` or `volume:` now gives each app its own stream, and mixes it like a device.

## Pressed keys

`keys.c` is a separate program, so `rec` itself does not need Pango. It reads raw key events with XInput 2.0. That version matters: from 2.1 on, raw events are also delivered while another program holds the keyboard, which would show a password typed into a screen locker. The text is drawn with Pango for joined and right to left scripts.

It draws an ordinary window over the recorded area, read from `rec.state` and `rec.last`. For a recorded window it marks itself as transient for it, so the recorder treats it as one of its popups.

`rec keys` holds `rec.keys.lock` and then becomes that program, so the lock is released when it ends for any reason.

## Mouse clicks

`rec clicks` runs the same program as `rec keys` with another argument and its own `rec.clicks.lock`. It asks for XInput 2.2, because older versions do not report clicks while a program holds the pointer, which every open menu does. The two run as separate processes, so the key display keeps version 2.0 and its protection for passwords.

The ring is a see through window that ignores input. Without a compositor it is cut to the shape of the ring instead. While a button is down it asks for the pointer position about 60 times a second, and otherwise it sleeps.

## Zoom

`rec zoom` takes `rec.zoom.lock`, so repeats of a held key do nothing. It finds the held key that is not a modifier, sends SIGRTMIN+9 to the recorder and to the replay, checks the key about 100 times a second, and sends SIGRTMIN+10 when it is released. It reads the process id again before the second signal, so it never signals a recorder that has ended.

The recorder moves and scales everything it draws in one place, `gsr_color_conversion_draw_graphics`, so the picture, popups and pointer stay together. `zoom.c` only computes the level and position, with a spring that does not overshoot. The pointer can move inside the middle 30 percent of the picture before the picture follows.

The key display must not zoom. In a recorded window it is a separate popup, so it is drawn without zoom. In a region or full screen it is already part of the screen picture. While zoomed, the recorder owns the X selection `_REC_ZOOM`, and `rec-keys` then moves its window down by one screen height. The recorder finds that window through the selection `_REC_KEYS` and draws it at its normal place. The X server drops a selection when its owner ends, so a crash brings the key display back.

NvFBC needs a GLX context, where the window of the key display cannot be bound as an EGL image. The recorder copies its pixels for each frame there instead, which is cheap because the window is small.

## Drawing

`rec draw` holds `rec.draw.lock` and becomes `rec-keys draw`. That program stays as long as there is a drawing. Running `rec draw` again only sends it SIGUSR1, and it ignores the signal unless a key is really held, so late key repeats cannot clear anything.

While the key is held it grabs the pointer, so clicks do not reach other programs. It owns the X selection `_REC_DRAW` meanwhile, which tells the click rings to stay away. Each stroke is kept as a list of points. Undo drops the last one and draws the rest again.

While a freehand line grows, only its new piece is drawn and added to the shape, at most once every 12 ms. Redrawing the whole line each time made long lines drop frames. The line is drawn once more in full when the button is released.

The layer is one window over the whole screen, cut to the shape of the strokes. Without the cut, a compositor with background blur blurs everything behind it. Pixels outside the cut are never repainted, but the recorder reads them in window recordings. So the window is shown whole and empty first, and old pixels are cleared before the shape shrinks. The click ring uses the same order.

It checks twice a second whether the recording it saw has ended, and then ends too.

## Disk space

`rec` checks the free space of the output folder every two seconds while recording. Below `diskwarn` it warns once, and below `diskstop` it sends the usual stop signal, so the file is finished normally.

## Trim and share

`share.sh` does the work with ffmpeg and is started from `actions`, so the menu stays plain shell commands. It works in a hidden temporary folder next to the recording and moves the finished file into place, so a failed or cancelled job leaves nothing behind. Trimming a video encodes it again, because cutting without that can only start at a keyframe, up to two seconds away. The smaller copy computes the bitrate from the size and length, encodes in two passes, and lowers the bitrate if the result is still too big. `trim.lua` adds the marking keys to mpv.

## Sound only and time limit

`rec sound` starts the recorder without a picture source and saves with the `soundtype` extension. The recorder accepts only mp3 for this. It does not keep the screen awake. `rec last` repeats it like any other target.

`rec -t` is handled by `rec`, which sends the usual stop signal when the time is used up. The clock stops while paused.

## Instant replay

`rec replay` runs a second recorder with a memory buffer, separate from normal recordings, with its own `rec.replay.lock`, `rec.replay.state` and `rec.replay.log`. `rec save` sends SIGUSR2 to it, which asks the recorder to save. The recorder prints the path of each saved file, and `rec` renames it with `replayformat` and offers the usual actions in a separate process, so another save can happen meanwhile.

Measured at 1920x1080 and 60 frames per second with a mostly still screen: about 10 percent of one core and 112 MB of memory.

On NVIDIA the X server picture is read with NvFBC. In tests on an RTX 4050 with driver 620.85.02 the driver refused a second NvFBC client while one was running, so the replay and a full screen or region recording exclude each other there. Windows are read with XComposite and are not affected. The recorder explains this in its last error line, which `rec` shows.

## Screen sleep

`rec` suspends the X screen saver, which also covers display power saving and the automatic lock that follows it, while recording. The X server drops the suspension when `rec` exits for any reason, so a crash cannot leave the screen awake. It is released while paused, so a forgotten pause does not keep the screen on.

## Pause state

`$XDG_RUNTIME_DIR/rec.state` holds `running PID START` or `paused PID SECONDS`. The status bar reads it to hold the timer while paused.

## Known limits

1. The part of a popup outside the window is cut off.
2. When a recorded window is resized, the video keeps its original size and the content is scaled to fit.

## Checks

Automated: argument building, file naming, lock handling, and stop behavior against a fake recorder. Real: record each mode with a moving test window and verify size, duration and content.

`make test-recorder` runs the built recorder on a real graphics card, because it refuses software rendering and so cannot run in Xvfb. A test window outside the visible screen shows four colors and a blinking square, so the videos can be checked by color. The second part starts an X server on an NVIDIA card in its headless mode, with no input devices. That mode has no monitor, so `testing/monitor.c` is preloaded to report one. The capture and the encoding are real. `RECORDER=path` tests another build. Full screen on AMD and Intel is not covered.

## Lessons

1. **Interrupts can be inherited as ignored.** A shell script that starts a program in the background makes it ignore SIGINT, and the recorder inherited that, so stop hung. `rec` resets SIGINT to its default at startup.
2. **Notification buttons need explicit names.** `notify-send` documents automatic numbering from 0, but here it started at 1, so "play" ran "copy file". `rec` names every action itself.
3. **Dunst needs a working `dmenu` setting.** Without one, the action menu never opens and nothing reports why.
4. **Client id masks vary.** The part of a window id that identifies its program depends on the X server settings, so the recorder asks the server for the mask instead of assuming one.

## Measurements

Taken on 2026-12-27 with gpu-screen-recorder 6.2.4, dwm on Xorg, a Radeon 680M and a 1920x1080 display at 60 fps. The machine was busy, with a load average near 15 when checked. These are single short runs, not benchmarks.

1. **Sound sync:** sound came 36 to 47 ms after the picture over 6 seconds, with no drift. This includes any delay in the test player.
2. **Frame timing:** in 12 second fullscreen runs, 2 or 3 frames arrived 26 to 30 ms after the previous one instead of 17 ms. Some other runs had one longer gap near the start, 206 ms at most.
3. **Processor use:** 12 percent of one core while recording a 640x360 window with popups, averaged over a few seconds with a pause in between.
4. **Hidden windows:** a window moved off screen kept recording normally.
5. **Resizing:** popups stayed aligned when the window grew and shrank during a recording.
6. **Smallest size:** a 32x28 region was padded to 192x128.

## Fork

`recorder/` holds the source of gpu-screen-recorder 6.2.4, imported with `git subtree` so later releases can be merged with `git subtree pull --squash`. It is GPL 3 and stays under that license with its credits.

`make recorder` builds it into `build/recorder` with FFmpeg linked in, so a system FFmpeg update cannot break it. FFmpeg 9.0 needed one small patch to build with Vulkan headers 1.4.370, which no longer define the portability subset name.

Steps:

1. Import the source and match the packaged recorder. Done.
2. Build in the resize fix and popups. Done, see below.
3. Install it as the only recorder, with its own permission helper for screen capture. Done.
4. Remove what is not used here. Done: webcam, the desktop portal, Wayland and live streaming, along with the dependencies on Wayland, D-Bus, mbedTLS and SRT. NVIDIA capture stays for now.
5. Add features. Done: volume, live microphone, instant replay, sound only, time limit, sharing and pressed keys.

The microphone is opened when it is turned on and closed when it is turned off, with silence in between. Keeping it open would show it as in use and switch Bluetooth headsets to call quality. Turning it on or off fades over one audio frame to avoid clicks. `rec mic` signals the running `rec`, which sends SIGRTMIN+7 (on) or SIGRTMIN+8 (off) to the recorder. The two signals carry the wanted state, so a repeated one does no harm.

The helper is a separate root owned file in `/usr/local/bin`, because a file with that permission should not sit in a folder the user can write to. Without it, the recorder uses `gsr-kms-server` from the package if that is installed.

Changes to window capture in the fork:

1. The picture follows a resize on the next frame instead of after one second.
2. Popups are part of the capture in `recorder/src/capture/popups.c`, on by default and turned off with `-popups no`. See through popups are blended correctly.
3. The window border is no longer squeezed into the picture. With a 1 pixel border, a test pattern of 1 pixel lines was badly smeared before and is now within 3 of 255 levels of the original.
4. Clipping uses half positions for the half size colour plane. Before, cursors and popups could lose their colour or leave some outside the picture. This applies to every capture type.
