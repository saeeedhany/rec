# rec

A small screen recorder for X11. It picks a target and hands the recording to [gpu-screen-recorder](https://git.dec05eba.com/gpu-screen-recorder/about/).

## Commands

    rec select   drag to record a region, click to record a window
    rec area     click a window to record the screen area it covers
    rec full     record the monitor under the pointer
    rec last     record the last target again
    rec mic      turn the microphone on or off
    rec pause    pause or resume
    rec stop     stop and save

Running `select`, `area`, `full` or `last` while recording stops and saves. Escape or right click cancels a selection.

## Install

Needs gpu-screen-recorder, libX11, libXrandr, libXcomposite, libXfixes, libglvnd and notify-send.

    make install

It installs to `~/.local/bin`. Change `PREFIX` in `config.mk` to put it elsewhere.

## Customize

Edit `config.h` and run `make install` again. The first build creates it from `config.def.h`.

A short message says how to stop, and recording waits until it is gone. If you change the stop shortcut, change `starttext` too. Set `startdelay` to 0 to start at once.

When a recording is saved, the notification offers play, copy file, open folder and trash. With dunst, middle click it to open the menu. Dunst needs a working `dmenu` setting for that. Change the choices in `actions`: each one is a label and a shell command, and `$1` is the saved file. The defaults use mpv, xclip, st, nnn and gio.

The microphone is off until you run `rec mic`, and it is off again after you log out. The start message says when it is on. A change during a recording applies to the next one. `audio` lists what is recorded with the microphone off, and `micaudio` with it on. Sources joined with `|` are mixed into one track.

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

    super + ctrl + m
        rec mic

    super + ctrl + p
        rec pause

    super + ctrl + s
        rec stop

## Popups

The recorder captures only the window itself, so menus and dialogs would be missing. `popups.so` is a small plugin that finds the popups of the recorded window and draws them into the video. Set `popups` to 0 in `config.h` to turn it off.

## Resizing

gpu-screen-recorder 6.2.4 freezes the picture for a second after a recorded window changes size. `make patched` builds a copy with that fixed and puts it in `~/.local/lib/rec`, away from the packaged one. It needs git, a C compiler and python, or meson and ninja.

`rec` uses the copy only for windows. If it is missing or no longer starts, `rec` uses the packaged recorder. Run `make patched` again if that happens after a system update.

## Limits

The part of a popup that hangs outside the window is cut off. Use `rec area` or `rec select` to include it.

If a recorded window is resized, the video keeps its size and the content is scaled to fit.

Very small targets are padded to the smallest size the encoder accepts.

## Test

    make test

The tests need Xvfb, xdotool, xterm and xwininfo.
