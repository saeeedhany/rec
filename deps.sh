#!/bin/sh
missing=
for tool in "${CC:-cc}" make python3 nasm pkg-config cmp; do
	command -v "$tool" >/dev/null || missing="$missing $tool"
done
if command -v pkg-config >/dev/null; then
	for lib in x11 x11-xcb xcb xext xi xrandr xfixes xcomposite xdamage xscrnsaver \
		libva libva-drm libdrm libpulse libpipewire-0.3 libspa-0.2 egl gl libcap vulkan \
		pangocairo cairo-xlib xkbcommon; do
		pkg-config --exists "$lib" || missing="$missing $lib"
	done
fi
[ -n "$missing" ] || exit 0

system=
[ -r /etc/os-release ] && system=$(. /etc/os-release && echo "$ID $ID_LIKE")
echo "rec cannot be built yet, these are missing:$missing" >&2
case " $system " in
*" arch "*)
	cat >&2 <<-'LIST'

	Install them with:

	    sudo pacman -S --needed base-devel git python nasm libx11 libxext libxss libxi libxrandr libxcomposite libxfixes libxdamage libxcb libva libdrm libpulse libpipewire libglvnd libcap pango cairo libxkbcommon vulkan-headers vulkan-icd-loader libnotify
	LIST
	;;
*" debian "* | *" ubuntu "*)
	cat >&2 <<-'LIST'

	Install them with:

	    sudo apt install build-essential git python3 python3-venv nasm pkg-config libx11-dev libx11-xcb-dev libxext-dev libxss-dev libxi-dev libxrandr-dev libxcomposite-dev libxfixes-dev libxdamage-dev libxcb1-dev libva-dev libdrm-dev libpulse-dev libpipewire-0.3-dev libegl-dev libgl-dev libcap-dev libpango1.0-dev libcairo2-dev libxkbcommon-dev libvulkan-dev libnotify-bin libcap2-bin
	LIST
	;;
*" fedora "*)
	cat >&2 <<-'LIST'

	Install them with:

	    sudo dnf install gcc gcc-c++ make diffutils git python3 nasm pkgconf-pkg-config libX11-devel libXext-devel libXScrnSaver-devel libXi-devel libXrandr-devel libXcomposite-devel libXfixes-devel libXdamage-devel libxcb-devel libva-devel libdrm-devel pulseaudio-libs-devel pipewire-devel libglvnd-devel libcap-devel pango-devel cairo-devel libxkbcommon-devel vulkan-headers vulkan-loader-devel libnotify libcap
	LIST
	;;
*)
	echo "Install the development packages for them with your package manager." >&2
	;;
esac
exit 1
