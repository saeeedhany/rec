# recorder

The screen recorder that `rec` runs. It is a fork of [GPU Screen Recorder](https://git.dec05eba.com/gpu-screen-recorder) 6.2.4 by dec05eba, cut down to what `rec` needs on X11.

It records a window, a region, a monitor or only sound, keeps an instant replay, and encodes on the graphics card. Webcam capture, the desktop portal, Wayland and live streaming have been removed.

What the fork adds is described in `../docs/design.md`, and every option is described in `gpu-screen-recorder.1`.

## Build

Use `make recorder` in the parent directory. It downloads FFmpeg and the libraries it needs, builds them with only the parts used here, and links them in. The first build takes several minutes.

## Reading the screen

Recording a window needs no special permission. Recording a region or a monitor on AMD and Intel reads the screen from the kernel, which needs a permission that only the small separate program `gsr-kms-server` holds. `make helper` in the parent directory installs it.

## License

This software is licensed under GPL-3.0-only, see the LICENSE file for more information.

`external/NvFBC.h` is licensed under `MIT`, see `external_licenses/LICENSE-NvFBC`.

`external/nvEncodeAPI.h` is licensed under `MIT`, see `external_licenses/LICENSE-nvEncodeAPI`.

`external/stb_image_write.h` is licensed under `MIT` or public domain, see `external_licenses/LICENSE-stb_image_write`.

`external/sj.h` is public domain, see `external_licenses/LICENSE-sj`.

The licenses of FFmpeg and the libraries it is built with are installed to `share/licenses/gpu-screen-recorder`.
