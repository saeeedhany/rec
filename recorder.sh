#!/bin/sh
set -e
cd "$(dirname "$0")"
mkdir -p build
if ! command -v meson >/dev/null || ! command -v ninja >/dev/null; then
	[ -x build/tools/bin/ninja ] || {
		python3 -m venv build/tools
		build/tools/bin/pip -q --disable-pip-version-check install meson ninja
	}
	PATH=$PWD/build/tools/bin:$PATH
fi
if [ ! -f build/recorder/build.ninja ]; then
	echo "building FFmpeg and its libraries, this takes several minutes the first time"
	meson setup --buildtype=release -Dffmpeg_static=true -Dstrip=true build/recorder recorder
fi
ninja -C build/recorder
