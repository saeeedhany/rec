# rec: design

## Intent

Record the screen on dwm with one key press: pick a target, record, press again to stop. No menus and no overlay. Customize it by editing `config.h` and rebuilding.

## Approaches considered

1. **Small layer over the stock gpu-screen-recorder package (chosen).** Keeps normal pacman updates and leaves capture, encoding and audio to a tool that already works.
2. **Patched gpu-screen-recorder.** Reaches deeper problems, but must be rebuilt and patches can break on each release. Only for a bug the layer cannot solve.

## Commands

1. `rec select`: crosshair. Drag to record a region, click to record that window. Escape or right click cancels.
2. `rec area`: click a window to record the screen area it occupies. The area does not follow the window.
3. `rec full`: record the monitor under the pointer.
4. `rec last`: record the last target again. It is kept in `$XDG_RUNTIME_DIR/rec.last` until logout. A closed window is refused, even if its id now belongs to another program.
5. `rec mic`: turn the microphone on or off for the next recordings. `$XDG_RUNTIME_DIR/rec.mic` exists while it is on, so it is off after logout.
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

`rec.c`, `popups.c`, `config.def.h`, `config.mk`, `Makefile`, `README.md`. C with Xlib and Xrandr, which are already installed. Selection is built in, so slop is not needed.

## Desktop integration

1. sxhkd: `super + shift + r` for select, `super + ctrl + r` for full, `super + ctrl + shift + r` for area, `super + ctrl + l` for last, `super + ctrl + m` for the microphone, `super + ctrl + p` for pause, `super + ctrl + s` for stop. `super + r` is already used by `remote` and stays as it is.
2. dwmblocks: add `gpu-screen-reco` (the process name as Linux shortens it) to the list in the existing `recording` script, so the current REC timer works.

## Non goals

Editing, GIF export, streaming, webcam, Wayland, and a graphical interface.

## Popups

`popups.c` is a gpu-screen-recorder plugin loaded in window mode. A popup belongs to the recorded window when it is a dialog marked as transient for it, or an unmanaged window opened by the same program connection. Its live contents are drawn over the frame at the matching position and scale, with the mouse on top.

## Patched recorder

The packaged recorder refreshes a window only after its size has been still for one second, so the picture freezes. `patches/` holds a fix that refreshes on the next frame. Two recorders on the same window showed freezes of 1 second with the original and none with the fix. It has been tried on AMD only.

`patched.sh` builds it from the upstream release. `rec` runs it with `--version` before each window recording and falls back to the packaged recorder if that fails. Regions and full screen always use the packaged one, which has the permissions for screen capture. Remove the patch once a release includes the fix.

## Pause state

`$XDG_RUNTIME_DIR/rec.state` holds `running PID START` or `paused PID SECONDS`. The status bar reads it to hold the timer while paused.

## Known limits

1. The part of a popup outside the window is cut off.
2. When a recorded window is resized, the video keeps its original size and the content is scaled to fit.
3. The plugin interface is at version 0.1 upstream, so a recorder update may require a rebuild.

## Checks

Automated: argument building, file naming, lock handling, and stop behavior against a fake recorder. Real: record each mode with a moving test window and verify size, duration and content.

## Lessons

1. **Interrupts can be inherited as ignored.** A shell script that starts a program in the background makes it ignore SIGINT, and the recorder inherited that, so stop hung. `rec` resets SIGINT to its default at startup.
2. **Notification buttons need explicit names.** `notify-send` documents automatic numbering from 0, but here it started at 1, so "play" ran "copy file". `rec` names every action itself.
3. **Dunst needs a working `dmenu` setting.** Without one, the action menu never opens and nothing reports why.
4. **Client id masks vary.** The part of a window id that identifies its program depends on the X server settings, so the plugin asks the server for the mask instead of assuming one.

## Measurements

Taken on 2026-12-27 with gpu-screen-recorder 6.2.4, dwm on Xorg, a Radeon 680M and a 1920x1080 display at 60 fps. The machine was busy, with a load average near 15 when checked. These are single short runs, not benchmarks.

1. **Sound sync:** sound came 36 to 47 ms after the picture over 6 seconds, with no drift. This includes any delay in the test player.
2. **Frame timing:** in 12 second fullscreen runs, 2 or 3 frames arrived 26 to 30 ms after the previous one instead of 17 ms. Some other runs had one longer gap near the start, 206 ms at most.
3. **Processor use:** 12 percent of one core while recording a 640x360 window with popups, averaged over a few seconds with a pause in between.
4. **Hidden windows:** a window moved off screen kept recording normally.
5. **Resizing:** popups stayed aligned when the window grew and shrank during a recording.
6. **Smallest size:** a 32x28 region was padded to 192x128.

## Fork

The `fork` branch holds the source of gpu-screen-recorder 6.2.4 in `recorder/`, imported with `git subtree` so later releases can be merged with `git subtree pull --squash`. It is GPL 3 and stays under that license with its credits.

`make recorder` builds it into `build/recorder` with FFmpeg linked in, so a system FFmpeg update cannot break it. FFmpeg 9.0 needed one small patch to build with Vulkan headers 1.4.370, which no longer define the portability subset name.

Steps:

1. Import the source and match the packaged recorder. Done: window, region, full screen, sound, pause and the popup plugin gave equivalent results side by side.
2. Build in the resize fix and popups. Done, see below.
3. Remove what is not used here, such as Wayland, NVIDIA capture, webcam and streaming.
4. Install it as the only recorder, with its own permission helper for screen capture.
5. Add features, such as microphone volume and switching the microphone while recording.

Changes to window capture in the fork:

1. The picture follows a resize on the next frame instead of after one second.
2. Popups are part of the capture in `recorder/src/capture/popups.c`, on by default and turned off with `-popups no`. See through popups are blended correctly.
3. The window border is no longer squeezed into the picture. With a 1 pixel border, a test pattern of 1 pixel lines was badly smeared before and is now within 3 of 255 levels of the original.
4. Clipping uses half positions for the half size colour plane. Before, cursors and popups could lose their colour or leave some outside the picture. This applies to every capture type.
