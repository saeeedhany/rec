#!/bin/sh
set -e
version=6.2.4
url=https://repo.dec05eba.com/gpu-screen-recorder
src=$(cd "$(dirname "$0")" && pwd)
dest=${1:?usage: patched.sh DIRECTORY}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

git clone -q --depth 1 --branch "$version" "$url" "$tmp/src"
git -C "$tmp/src" apply "$src/patches/gpu-screen-recorder-$version-resize.patch"
if ! command -v meson >/dev/null || ! command -v ninja >/dev/null; then
	python3 -m venv "$tmp/tools"
	"$tmp/tools/bin/pip" -q --disable-pip-version-check install meson ninja
	PATH=$tmp/tools/bin:$PATH
fi
meson setup --buildtype=release "$tmp/build" "$tmp/src" >"$tmp/log" 2>&1 || { tail -20 "$tmp/log"; exit 1; }
ninja -C "$tmp/build" gpu-screen-recorder >"$tmp/log" 2>&1 || { tail -20 "$tmp/log"; exit 1; }
"$tmp/build/gpu-screen-recorder" --version >/dev/null
mkdir -p "$dest"
install -m 755 "$tmp/build/gpu-screen-recorder" "$dest/gpu-screen-recorder"
echo "installed $dest/gpu-screen-recorder"
