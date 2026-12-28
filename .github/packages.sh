#!/bin/sh
set -e
cd "$(dirname "$0")/.."
. /etc/os-release
wanted() { sh deps.sh 2>&1 | sed -n 's/^ *sudo //p'; }
case $ID in
arch)
	pacman -Syu --noconfirm
	$(wanted | sed 's/ -S / -S --noconfirm /')
	pacman -S --noconfirm --needed xorg-server-xvfb xdotool xterm \
		xorg-xwininfo xorg-xprop xorg-xset ffmpeg python
	;;
debian | ubuntu)
	export DEBIAN_FRONTEND=noninteractive
	apt-get update
	$(wanted | sed 's/^apt install /apt-get install -y /')
	apt-get install -y xvfb xdotool xterm x11-utils x11-xserver-utils ffmpeg
	;;
fedora)
	$(wanted | sed 's/ install / install -y /')
	dnf install -y "https://mirrors.rpmfusion.org/free/fedora/rpmfusion-free-release-$VERSION_ID.noarch.rpm"
	dnf install -y --allowerasing xorg-x11-server-Xvfb xdotool xterm xwininfo xprop xset ffmpeg
	;;
*)
	echo "unknown system: $ID" >&2
	exit 1
	;;
esac
sh deps.sh
