#!/bin/sh
missing=
for tool in ffmpeg ffprobe xdotool xdpyinfo; do
	command -v "$tool" >/dev/null || missing="$missing $tool"
done
[ -z "$missing" ] || { echo "the recorder tests need:$missing" >&2; exit 1; }
src=$(cd "$(dirname "$0")" && pwd)
real=${RECORDER:-$src/build/recorder/gpu-screen-recorder}
[ -x "$real" ] || { echo "build the recorder first with: make" >&2; exit 1; }
[ -n "$DISPLAY" ] && xdpyinfo >/dev/null 2>&1 || { echo "the recorder tests need an X11 session" >&2; exit 1; }
tmp=$(mktemp -d)
pids=
trap 'kill $pids 2>/dev/null; wait 2>/dev/null; rm -rf "$tmp"' EXIT
trap 'exit 1' INT TERM
ZOOMIN=43
ZOOMOUT=44

check() {
	if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; echo "$1" >> "$tmp/failed"; fi
}
wait_for() {
	i=0
	while [ $i -lt 100 ]; do
		eval "$1" >/dev/null 2>&1 && return 0
		sleep 0.05
		i=$((i + 1))
	done
	return 1
}
probe() { ffprobe -v error -select_streams v "$@"; }
size() { probe -show_entries stream=width,height -of csv=p=0:s=x "$1"; }
length() { probe -show_entries format=duration -of csv=p=0 "$1"; }
before_end() { awk -v l="$(length "$1")" -v b="$2" 'BEGIN { print l - b }'; }
smooth() {
	n=$(probe -count_packets -show_entries stream=nb_read_packets -of csv=p=0 "$1")
	awk -v n="$n" -v l="$(length "$1")" 'BEGIN { exit !(l > 1 && n / l > 57 && n / l < 63) }'
}
pixels() {
	ffmpeg -v error -ss "$(before_end "$1" "$2")" -i "$1" -frames:v 1 -vf "$3" -f rawvideo -pix_fmt rgb24 - |
		od -An -v -tu1 -w3
}
corners() {
	pixels "$1" "$2" scale=4:4:flags=area | awk '
		function name(r, g, b) {
			r = r > 170 ? 1 : r < 85 ? 0 : 9
			g = g > 170 ? 1 : g < 85 ? 0 : 9
			b = b > 170 ? 1 : b < 85 ? 0 : 9
			if (r g b == "100") return "red"
			if (r g b == "010") return "green"
			if (r g b == "001") return "blue"
			if (r g b == "111") return "white"
			return "other"
		}
		NR == 1 || NR == 4 || NR == 13 || NR == 16 { printf "%s%s", s, name($1, $2, $3); s = " " }'
}
moves() {
	ffmpeg -v error -i "$1" -t 1 -vf "crop=20:20,scale=1:1:flags=area" -f rawvideo -pix_fmt rgb24 - |
		od -An -v -tu1 -w3 | awk '$1 > 170 { on = 1 } $1 < 85 { off = 1 } END { exit !(on && off) }'
}
keyshown() {
	pixels "$1" "$2" "crop=50:40:(iw-50)/2:ih-90" |
		awk '$1 < 60 && $2 < 60 && $3 < 80 { n++ } END { exit !(n > NR / 4) }'
}
all="red green blue white"

windows() {
	mkdir "$tmp/window"
	"$tmp/pattern" -3000 -3000 640 480 > "$tmp/window/id" &
	pattern=$!
	wait_for '[ -s "$tmp/window/id" ]'
	id=$(cat "$tmp/window/id")
	for codec in h264 hevc; do
		file=$tmp/window/$codec.mp4
		"$real" -w "$id" -f 60 -k $codec -cursor no -zoom 2 -zoom-time 300 -v no -o "$file" > "$tmp/window/$codec.log" 2>&1 &
		rp=$!
		sleep 2
		kill -$ZOOMIN $rp; sleep 1.2
		kill -$ZOOMOUT $rp; sleep 1.2
		kill -INT $rp; wait $rp; code=$?
		check "window $codec: saves and exits 0" '[ $code = 0 ] && [ -s "$file" ]'
		[ -s "$file" ] || continue
		check "window $codec: has the size of the window" '[ "$(size "$file")" = 640x480 ]'
		check "window $codec: 60 frames per second" 'smooth "$file"'
		check "window $codec: the picture moves" 'moves "$file"'
		check "window $codec: zooms into the corner near the pointer" '[ "$(corners "$file" 1.4)" = "white white white white" ]'
		check "window $codec: zooms back out to the right colors" '[ "$(corners "$file" 0.2)" = "$all" ]'
	done
	kill $pattern
	"$real" -w 1 -f 60 -o "$tmp/window/gone.mp4" > "$tmp/window/gone.log" 2>&1; code=$?
	check "window: a missing window is an error with a reason" '[ $code != 0 ] && grep "gsr error" "$tmp/window/gone.log" | tail -1 | grep -q "invalid window"'
}

hidden() {
	command -v nvidia-smi >/dev/null && bus=$(nvidia-smi --query-gpu=pci.bus_id --format=csv,noheader 2>/dev/null | head -1) && [ -n "$bus" ] ||
		{ echo "no NVIDIA card with the NVIDIA driver"; return 1; }
	card=$(echo "$bus" | sed 's/^0000//' | tr A-F a-f)
	grep -qx connected /sys/bus/pci/devices/"$card"/drm/card*/card*/status 2>/dev/null && { echo "a monitor is connected to the NVIDIA card"; return 1; }
	vt=$(cat /sys/class/tty/tty0/active)
	[ -O "/dev/$vt" ] || { echo "the current console belongs to another user"; return 1; }
	xorg=/usr/lib/Xorg
	[ -x $xorg ] || { echo "$xorg is missing"; return 1; }
	bus=$(echo "$card" | sed 's/^[^:]*:\(..\):\(..\)\.\(.\)$/0x\1 0x\2 \3/')
	bus=$(printf 'PCI:%d:%d:%d' $bus)
	sed "s/@BUS@/$bus/" "$src/testing/xorg.conf" > "$tmp/screen/xorg.conf"
	n=90
	while [ -e "/tmp/.X$n-lock" ] || [ -e "/tmp/.X11-unix/X$n" ]; do n=$((n + 1)); done
	$xorg ":$n" "vt${vt#tty}" -config "$tmp/screen/xorg.conf" -logfile "$tmp/screen/xorg.log" -sharevts -novtswitch -keeptty -nolisten tcp -noreset > "$tmp/screen/xorg.out" 2>&1 &
	xserver=$!
	DISPLAY=:$n
	export DISPLAY
	wait_for "xdpyinfo" && return 0
	kill $xserver 2>/dev/null
	echo "the hidden desktop did not start"
	return 1
}

screens() {
	mkdir "$tmp/screen" "$tmp/lib" "$tmp/run" "$tmp/home" "$tmp/bin" "$tmp/src"
	hidden > "$tmp/screen/why" || { echo "skip full screen, region, keys and replay: $(cat "$tmp/screen/why")"; return; }
	chmod 700 "$tmp/run"
	cp "$src/rec.c" "$src/keys.c" "$src/config.mk" "$src/Makefile" "$tmp/src"
	sed 's/^\(static const int startdelay *=\).*/\1 20;/; s/^\(static const char \*audio\[\] *=\).*/\1 { NULL };/; s/^\(static const char \*zoomtime *=\).*/\1 "300";/; s/^\(static const char \*outdir *=\).*/\1 "~\/videos";/' "$src/config.def.h" > "$tmp/src/config.h"
	make -s -C "$tmp/src" LIBDIR="$tmp/lib" rec rec-keys || { echo build >> "$tmp/failed"; kill $xserver; return; }
	cp "$tmp/src/rec-keys" "$tmp/lib"
	cp "$real" "$tmp/lib/gpu-screen-recorder"
	printf '#!/bin/sh\nprintf "%%s\\n" "$*" >> "%s/notes"\n' "$tmp/screen" > "$tmp/bin/notify-send"
	chmod +x "$tmp/bin/notify-send"
	bin=$tmp/src/rec
	HOME=$tmp/home XDG_RUNTIME_DIR=$tmp/run PATH=$tmp/bin:$PATH
	export HOME XDG_RUNTIME_DIR PATH
	"$tmp/pattern" 0 0 1920 1080 > "$tmp/screen/id" &
	pattern=$!
	wait_for '[ -s "$tmp/screen/id" ]'
	LD_PRELOAD=$tmp/monitor.so
	export LD_PRELOAD
	state=$tmp/run/rec.state
	"$bin" keys 2>/dev/null &

	xdotool mousemove 400 200
	"$bin" full 2>/dev/null & rp=$!
	screen "full screen" 1920x1080

	(sleep 0.4; xdotool mousemove 660 340 mousedown 1; sleep 0.1; xdotool mousemove 900 500; sleep 0.1; xdotool mousemove 1259 739; sleep 0.1; xdotool mouseup 1 mousemove 800 400) &
	"$bin" select 2>/dev/null & rp=$!
	screen "region" 600x400

	"$bin" replay 2>/dev/null & replay=$!
	wait_for '[ -e "$tmp/run/rec.replay.state" ]'
	sleep 1.5
	: > "$tmp/screen/notes"
	"$bin" full 2>/dev/null; code=$?
	check "full screen next to replay: refused with the reason" '[ $code = 1 ] && grep -q "recording failed.*only one screen capture" "$tmp/screen/notes"'
	rm -f "$HOME/videos/"*
	"$bin" save
	wait_for 'ls "$HOME"/videos/replay_*.mp4'
	sleep 0.3
	file=$(ls "$HOME"/videos/replay_*.mp4 2>/dev/null)
	check "replay: keeps running and saves the right picture" '[ "$(size "$file")" = 1920x1080 ] && [ "$(corners "$file" 0.5)" = "$all" ]'
	kill -INT $replay 2>/dev/null
	wait $replay
	"$bin" keys 2>/dev/null
	kill $pattern $xserver
}

screen() {
	want=$2
	rm -f "$HOME/videos/"*
	wait_for '[ -e "$state" ]'
	sleep 1.8
	xdotool key a key b key c keydown z
	"$bin" zoom & zp=$!
	sleep 1.2
	xdotool keyup z
	wait $zp
	sleep 1.2
	"$bin" stop
	wait $rp; code=$?
	file=$tmp/screen/$2.mp4
	mv "$HOME"/videos/rec_*.mp4 "$file" 2>/dev/null
	check "$1: saves and exits 0" '[ $code = 0 ] && [ -s "$file" ]'
	[ -s "$file" ] || return
	check "$1: has the right size" '[ "$(size "$file")" = "$want" ]'
	check "$1: 60 frames per second" 'smooth "$file"'
	check "$1: the picture moves" 'moves "$file"'
	check "$1: zooms in on the pointer" '[ "$(corners "$file" 1.4)" = "red red red red" ]'
	check "$1: pressed keys stay in place while zoomed" 'keyshown "$file" 1.4'
	check "$1: zooms back out to the right colors" '[ "$(corners "$file" 0.2)" = "$all" ]'
}

cc -O2 -o "$tmp/pattern" "$src/testing/pattern.c" -lX11 &&
	cc -O2 -shared -fPIC -o "$tmp/monitor.so" "$src/testing/monitor.c" -ldl || exit 1
: > "$tmp/failed"
(trap - EXIT; windows) > "$tmp/windows.out" 2>&1 & a=$!
(trap - EXIT; screens) > "$tmp/screens.out" 2>&1 & b=$!
pids="$a $b"
wait $a; cat "$tmp/windows.out"
wait $b; cat "$tmp/screens.out"
pids=
fails=$(wc -l < "$tmp/failed")
echo "$fails failed"
[ "$fails" = 0 ]
