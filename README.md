# rec

A small screen recorder for Linux on X11. Press a key, drag a region or click a window, and it records. Press another key and it is saved.

![A film on a desktop is selected with a red frame, recorded, and played back next to the original](docs/demo.webp)

It can also draw on the screen, zoom in while you hold a key, show pressed keys and clicks, record the sound of one app, save the last 30 seconds, and trim or shrink the result.

## Install

On Arch, from the AUR:

    yay -S rec

It uses the default settings. To change them, or on any other system, build it from source:

    git clone https://github.com/saeeedhany/rec
    cd rec
    make install
    make helper

If something is missing, the build names it and prints the command that installs it. The first build takes several minutes. `make helper` asks for your password and allows recording regions and full screens.

## Use

    rec select   drag to record a region, click to record a window
    rec stop     stop and save to ~/videos

Every action is one command, made to be bound to a key. These are the suggested shortcuts, ready to copy for sxhkd, i3 and dwm from the [install page](https://rec.saeed.cool/install.html#set-up-the-shortcuts):

![A keyboard with every shortcut marked. Super, shift and r starts. Super, ctrl and s stops. The rest are super and ctrl with one key.](docs/shortcuts.svg)

Settings are in `config.h`. Edit it and run `make install` again.

## Documentation

    man rec
    man rec-config

The same pages, with a guide, clips and help for problems, are at [rec.saeed.cool](https://rec.saeed.cool).

It is used on an AMD laptop. It is also tested on an NVIDIA RTX 4050, so far only without a real monitor on that card. Intel is not tested yet.

On NVIDIA, a full screen or region recording cannot run while the replay is on. Recording a window can.

## Credits and license

The recording itself is done by a fork of [gpu-screen-recorder](https://git.dec05eba.com/gpu-screen-recorder/about/) by dec05eba, in `recorder/`. rec would not exist without it.

Everything here is licensed under GPL 3. See `LICENSE`, and `recorder/external_licenses` for the libraries it includes.

The film in the clips is [Big Buck Bunny](https://peach.blender.org), (c) Blender Foundation, [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/).
