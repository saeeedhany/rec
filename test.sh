#!/bin/sh
missing=
for tool in Xvfb xdotool xterm xwininfo xprop xset python3; do
	command -v "$tool" >/dev/null || missing="$missing $tool"
done
[ -z "$missing" ] || { echo "the tests need:$missing" >&2; exit 1; }
src=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
fails=0
mkdir "$tmp/src"
cp "$src/rec.c" "$src/keys.c" "$src/config.mk" "$src/Makefile" "$tmp/src"
sed 's/^\(static const int startdelay *=\).*/\1 20;/; s/^\(static const int fadedelay *=\).*/\1 20;/' "$src/config.def.h" > "$tmp/src/config.h"
make -s -C "$tmp/src" LIBDIR="$tmp/lib" rec || exit 1
bin="$tmp/src/rec"
mkdir "$tmp/bin" "$tmp/lib" "$tmp/run" "$tmp/home"

cat > "$tmp/lib/gpu-screen-recorder" <<'FAKE'
#!/bin/bash
if [ -z "$UNBLOCKED" ]; then
	export UNBLOCKED=1
	exec python3 -c 'import os, signal, sys
signal.pthread_sigmask(signal.SIG_UNBLOCK, {signal.SIGUSR1, signal.SIGUSR2, signal.SIGRTMIN + 7, signal.SIGRTMIN + 8, signal.SIGRTMIN + 9, signal.SIGRTMIN + 10})
os.execv(sys.argv[1], sys.argv[1:])' "$0" "$@"
fi
[ "$1" = --list-application-audio ] && { printf "Firefox\nMy Game\n"; exit; }
for last; do :; done
case "$*" in *" -r "*)
	printf '%s\n' "$*" > "$T/rargs"
	trap 'exit 0' INT
	trap 'echo data > "$last/Replay_x.mp4"; echo "$last/Replay_x.mp4"' USR1
	trap 'echo on >> "$T/rmic"' RTMIN+7
	trap 'echo off >> "$T/rmic"' RTMIN+8
	trap 'echo in >> "$T/rzoom"' RTMIN+9
	trap 'echo out >> "$T/rzoom"' RTMIN+10
	echo ready > "$T/rready"
	while [ ! -e "$T/rfail" ]; do sleep 0.02; done
	echo "gsr error: fake replay failure" >&2
	exit 1 ;;
esac
printf '%s\n' "$*" > "$T/args"
case "$(cat "$T/behave" 2>/dev/null)" in
fail) echo "gsr error: fake failure" >&2; exit 1 ;;
early) echo data > "$last"; echo "gsr error: window closed" >&2; exit 3 ;;
esac
trap 'echo data > "$last"; exit 0' INT
trap 'echo paused >> "$T/pause"' USR2
trap 'echo on >> "$T/mic"' RTMIN+7
trap 'echo off >> "$T/mic"' RTMIN+8
trap 'echo in >> "$T/zoom"' RTMIN+9
trap 'echo out >> "$T/zoom"' RTMIN+10
echo ready > "$T/ready"
while :; do sleep 0.02; done
FAKE
cat > "$tmp/bin/notify-send" <<'FAKE'
#!/bin/sh
printf '%s\n' "$*" >> "$T/notes"
case "$*" in *"-A 0=play"*)
	[ -e "$T/hold" ] && sleep 2
	cat "$T/pick" 2>/dev/null ;;
esac
exit 0
FAKE
cat > "$tmp/bin/mpv" <<'FAKE'
#!/bin/sh
for last; do :; done
printf '%s\n' "$last" > "$T/played"
FAKE
cat > "$tmp/bin/dmenu" <<'FAKE'
#!/bin/sh
cat > "$T/menu"
cat "$T/choice"
FAKE
chmod +x "$tmp/bin/"* "$tmp/lib/"*

n=90
while [ -e "/tmp/.X$n-lock" ]; do n=$((n + 1)); done
Xvfb ":$n" -screen 0 1280x720x24 >/dev/null 2>&1 &
xvfb=$!
trap 'kill $xvfb $xt 2>/dev/null; rm -rf "$tmp"' EXIT
export T="$tmp" DISPLAY=":$n" HOME="$tmp/home" XDG_RUNTIME_DIR="$tmp/run" PATH="$tmp/bin:$PATH"

wait_for() {
	i=0
	while [ $i -lt 100 ]; do
		eval "$1" >/dev/null 2>&1 && return 0
		sleep 0.03
		i=$((i + 1))
	done
	return 1
}
check() {
	if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi
}
reset() {
	rm -rf "$T/args" "$T/ready" "$T/notes" "$T/pause" "$T/behave" "$T/pick" "$T/hold" "$T/played" "$HOME/videos"
	touch "$T/notes"
}
begin() { "$bin" "$1" 2>/dev/null & pid=$!; }
finish() { wait_for "test -e $T/ready"; "$bin" "${1:-stop}"; wait $pid; code=$?; }
drag() {
	sleep 0.2
	xdotool mousemove "$1" "$2" mousedown 1
	sleep 0.05
	xdotool mousemove "$3" "$4"
	sleep 0.05
	xdotool mouseup 1
}

wait_for "xdotool getmouselocation" || { echo "no test display"; exit 1; }
xterm -bw 0 -fn fixed -geometry 40x10+300+200 -e sleep 100 2>/dev/null &
xt=$!
wait_for "xdotool search --class xterm"
win=$(xdotool search --class xterm | tail -1)
sleep 0.2
eval "$(xwininfo -id "$win" | awk '/Absolute upper-left X/{print "X="$NF} /Absolute upper-left Y/{print "Y="$NF} /Width:/{print "WIDTH="$NF} /Height:/{print "HEIGHT="$NF}')"

reset; begin full; finish
check "full names a monitor" 'grep -q -- "-w screen" "$T/args"'
check "full saves one mp4" '[ "$(ls "$HOME/videos" | grep -c "^rec_.*mp4$")" = 1 ]'
check "full exits 0 and notifies" '[ $code = 0 ] && grep -q "recording saved" "$T/notes"'
check "start message comes first with a timeout" 'head -1 "$T/notes" | grep -q -- "-t 20 -- recording starts now super + ctrl + s to stop"'
check "audio passed" 'grep -q -- "-a volume:100:default_output" "$T/args"'

reset; begin select; drag 100 100 300 251; finish
check "drag gives region with even size" 'grep -q -- "-w 200x152+100+100" "$T/args"'
reset; begin select; drag 300 251 100 100; finish
check "reverse drag gives same region" 'grep -q -- "-w 200x152+100+100" "$T/args"'
reset; begin select; drag $((X + 20)) $((Y + 20)) $((X + 20)) $((Y + 20)); finish
check "click gives a window id" 'grep -qE -- "-w [0-9]+ -f" "$T/args"'
reset; begin area; drag $((X + 20)) $((Y + 20)) $((X + 20)) $((Y + 20)); finish
check "area gives window geometry" 'grep -q -- "-w $((WIDTH / 2 * 2))x$((HEIGHT / 2 * 2))+$X+$Y" "$T/args"'
reset; begin select; sleep 0.2; xdotool key Escape; wait $pid; code=$?
check "escape cancels" '[ $code = 0 ] && [ ! -e "$T/args" ]'
reset; begin select; sleep 0.2; xdotool click 3; wait $pid
check "right click cancels" '[ ! -e "$T/args" ]'
reset; begin select; drag 900 600 900 600; wait $pid; code=$?
check "click on empty root reports it" '[ $code = 1 ] && grep -q "no window" "$T/notes"'

reset; begin full; finish full
check "same mode again stops" '[ $code = 0 ] && [ "$(ls "$HOME/videos" | wc -l)" = 1 ]'
reset; begin full; wait_for "test -e $T/ready"; "$bin" pause; wait_for "test -e $T/pause"; finish
check "pause reaches recorder and it still saves" '[ -e "$T/pause" ] && [ $code = 0 ]'
reset; "$bin" stop 2>/dev/null; code=$?
check "stop when idle fails" '[ $code = 1 ]'
reset; echo 999999 > "$XDG_RUNTIME_DIR/rec.lock"; begin full; finish
check "stale lock ignored" '[ $code = 0 ]'
reset; echo fail > "$T/behave"; begin full; wait $pid; code=$?
check "failure reports the reason" '[ $code = 1 ] && grep -q "fake failure" "$T/notes"'
reset; echo early > "$T/behave"; begin full; wait $pid
check "early end keeps the file" 'grep -q "ended early" "$T/notes" && grep -q "recording saved" "$T/notes"'
reset; begin full; wait_for "test -e $T/ready"; kill -9 $pid; wait_for "ls $HOME/videos/*.mp4"
check "killing rec still finishes the file" 'ls "$HOME"/videos/*.mp4 >/dev/null 2>&1'

reset; echo 0 > "$T/pick"; begin full; finish
check "choosing play opens the saved file" '[ "$(cat "$T/played")" = "$(ls "$HOME"/videos/*.mp4)" ]'
reset; echo 99 > "$T/pick"; begin full; finish
check "unknown choice does nothing" '[ $code = 0 ] && [ ! -e "$T/played" ]'
reset; touch "$T/hold"; begin full; first=$pid; wait_for "test -e $T/ready"; "$bin" stop
wait_for "grep -q 'recording saved' $T/notes"; rm "$T/ready"; begin full; wait_for "test -e $T/ready"
check "a new recording can start while the menu is open" '[ -e "$T/ready" ] && kill -0 $first'
rm "$T/hold"; finish; wait $first

reset; begin full; wait_for "test -e $T/ready"; "$bin" pause; wait_for "grep -q ^paused $T/run/rec.state"
check "state file says paused" 'grep -qE "^paused [0-9]+ [0-9]+$" "$T/run/rec.state"'
"$bin" pause; wait_for "grep -q ^running $T/run/rec.state"
check "state file says running again" 'grep -qE "^running [0-9]+ [0-9]{10}$" "$T/run/rec.state"'
finish
check "state file is removed at the end" '[ ! -e "$T/run/rec.state" ]'
reset; "$bin" mic 2>/dev/null
check "mic turns on and says so" 'grep -q "microphone on" "$T/notes"'
begin full; finish
check "mic is recorded and announced" 'grep -q -- "-mic yes -a .*mic:default_input" "$T/args" && grep -q "to stop, microphone on" "$T/notes"'
reset; rm -f "$T/mic"; begin full; wait_for "test -e $T/ready"; "$bin" mic 2>/dev/null; wait_for "grep -q off $T/mic"; "$bin" mic 2>/dev/null; wait_for "grep -q on $T/mic"; "$bin" mic 2>/dev/null; wait_for "test \$(wc -l < $T/mic) = 3"; finish
check "mic switches while recording" '[ "$(tr "\n" " " < "$T/mic")" = "off on off " ] && grep -q "microphone on in this recording" "$T/notes" && [ $code = 0 ]'
reset; begin full; finish
check "mic is off again" 'grep -q -- "-mic no -a" "$T/args" && ! grep -q microphone "$T/notes"'
reset; echo "My Game" > "$T/choice"; "$bin" app 2>/dev/null; code=$?
check "app lists all sound and the running apps" '[ $code = 0 ] && [ "$(tr "\n" "," < "$T/menu")" = "all sound,Firefox,My Game," ]'
check "app says what was chosen" 'grep -q "sound from My Game" "$T/notes"'
begin full; finish
check "only the chosen app is recorded" 'grep -q -- "-a volume:100:app:My Game|volume:100:mic:default_input" "$T/args" && grep -q "sound only from My Game" "$T/notes"'
reset; : > "$T/choice"; "$bin" app 2>/dev/null; code=$?
check "closing the app menu keeps the choice" '[ $code = 0 ] && [ "$(cat "$T/run/rec.app")" = "My Game" ] && [ ! -s "$T/notes" ]'
echo "a|b" > "$T/choice"; "$bin" app 2>/dev/null; code=$?
check "an app name that cannot work is refused" '[ $code = 1 ] && [ "$(cat "$T/run/rec.app")" = "My Game" ]'
reset; echo "all sound" > "$T/choice"; begin full; wait_for "test -e $T/run/rec.state"; "$bin" app 2>/dev/null; finish
check "a change while recording counts for the next one" 'grep -q "sound from all apps from the next recording" "$T/notes"'
reset; begin full; finish
check "all sound is recorded again" 'grep -q -- "-a volume:100:default_output|" "$T/args" && ! grep -q "sound only" "$T/notes"'
reset; "$bin" zoom 2>/dev/null; code=$?
check "zoom when idle fails" '[ $code = 1 ]'
begin full; wait_for "test -e $T/ready"; wait_for "test -e $T/run/rec.state"
check "zoom settings reach the recorder" 'grep -q -- "-zoom 2 -zoom-time 500" "$T/args"'
xdotool keydown super keydown z; "$bin" zoom & zp=$!; wait_for "grep -q in $T/zoom"; "$bin" zoom; sleep 0.3
check "zoom stays while the key is held" '[ "$(cat "$T/zoom")" = in ] && kill -0 $zp'
xdotool keyup z; wait $zp; code=$?; xdotool keyup super; wait_for "grep -q out $T/zoom"
check "zoom ends when the key is released" '[ $code = 0 ] && [ "$(tr "\n" " " < "$T/zoom")" = "in out " ]'
rm "$T/zoom"; xdotool keydown z; "$bin" zoom & zp=$!; wait_for "grep -q in $T/zoom"; kill $zp; wait $zp; xdotool keyup z; wait_for "grep -q out $T/zoom"
check "stopping the zoom command zooms out" '[ "$(tr "\n" " " < "$T/zoom")" = "in out " ]'
finish
reset; "$bin" save 2>/dev/null
check "save says when replay is off" 'grep -q "replay is off" "$T/notes"'
"$bin" replay 2>/dev/null & rp=$!
wait_for "test -e $T/rready"; wait_for "grep -q 'replay on' $T/notes"
check "replay keeps the last seconds of the full screen" 'grep -q -- "-w screen .*-r 30 -o $T/home/videos" "$T/rargs"'
"$bin" save; wait_for "ls $T/home/videos/replay_*.mp4"; wait_for "grep -q 'replay saved' $T/notes"
check "saved replay is renamed and offered" '[ "$(ls "$T/home/videos" | grep -c "^replay_.*mp4$")" = 1 ] && grep -q "A 0=play.*replay saved" "$T/notes"'
"$bin" mic 2>/dev/null; wait_for "grep -q on $T/rmic"; "$bin" mic 2>/dev/null; wait_for "grep -q off $T/rmic"
check "mic switches in the replay" 'grep -q "microphone on in the replay" "$T/notes" && grep -q off "$T/rmic"'
xdotool keydown z; "$bin" zoom & zp=$!; wait_for "grep -q in $T/rzoom"; xdotool keyup z; wait $zp; wait_for "grep -q out $T/rzoom"
check "zoom works in the replay" '[ "$(tr "\n" " " < "$T/rzoom")" = "in out " ]'
begin full; finish
check "recording works while replay is on" '[ $code = 0 ] && kill -0 $rp && [ -e "$T/run/rec.replay.state" ]'
"$bin" replay; wait $rp; code=$?
check "replay turns off" '[ $code = 0 ] && grep -q "replay off" "$T/notes" && [ ! -e "$T/run/rec.replay.state" ]'
reset; "$bin" replay 2>/dev/null & rp=$!
wait_for "test -e $T/run/rec.replay.state"; touch "$T/rfail"; wait $rp; code=$?; rm "$T/rfail"
check "a broken replay says why" '[ $code = 1 ] && grep -q "replay stopped.*fake replay failure" "$T/notes"'
reset; begin sound; wait_for "test -e $T/ready"; "$bin" pause; wait_for "grep -q ^paused $T/run/rec.state"; "$bin" pause; finish
check "sound only saves one mp3 without a picture" '[ $code = 0 ] && [ "$(ls "$T/home/videos" | grep -c "mp3$")" = 1 ] && ! grep -qE -- "-w |-f " "$T/args" && grep -q -- "-c mp3" "$T/args"'
reset; begin last; finish
check "last repeats sound only" '! grep -q -- "-w " "$T/args" && grep -q -- "-c mp3" "$T/args"'
reset; "$bin" -t 2 full 2>/dev/null & lp=$!
wait_for "test -e $T/run/rec.state"; t0=$(date +%s%N); wait $lp; code=$?; ms=$((($(date +%s%N) - t0) / 1000000))
check "time limit stops and saves" '[ $code = 0 ] && [ $ms -ge 1800 ] && [ $ms -lt 3000 ] && grep -q "stops after 2" "$T/notes" && grep -q "recording saved" "$T/notes"'
reset; "$bin" -t 2s full 2>/dev/null & lp=$!
wait_for "test -e $T/run/rec.state"; t0=$(date +%s%N); sleep 0.5; "$bin" pause; sleep 2; "$bin" pause; wait $lp; code=$?; ms=$((($(date +%s%N) - t0) / 1000000))
check "paused time does not count" '[ $code = 0 ] && [ $ms -ge 3800 ] && [ $ms -lt 5000 ]'
for bad in 0 -5 10x m 1h30; do "$bin" -t "$bad" full 2>/dev/null; [ $? = 2 ] || echo "$bad" >> "$T/accepted"; done
check "wrong time limits are refused" '[ ! -e "$T/accepted" ]'
make -s -C "$T/src" LIBDIR="$T/lib" rec-keys && cp "$T/src/rec-keys" "$T/lib/"
shown() { xwininfo -name rec-keys 2>/dev/null | grep -q IsViewable; }
reset; "$bin" keys 2>/dev/null & kp=$!; wait_for "xwininfo -name rec-keys >/dev/null 2>&1"; sleep 0.2
xdotool key a; wait_for shown
check "keys are shown when pressed" 'shown && grep -q "passwords you type" "$T/notes"'
sleep 2.4; check "keys hide after a moment" '! shown'
keysy() { xwininfo -name rec-keys | awk '/Absolute upper-left Y/{print $NF}'; }
cat > "$T/claim.py" <<'FAKE'
import ctypes, time
x = ctypes.CDLL("libX11.so.6")
x.XOpenDisplay.restype = ctypes.c_void_p
x.XInternAtom.restype = x.XDefaultRootWindow.restype = x.XCreateSimpleWindow.restype = ctypes.c_ulong
x.XInternAtom.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
x.XDefaultRootWindow.argtypes = x.XFlush.argtypes = [ctypes.c_void_p]
x.XCreateSimpleWindow.argtypes = [ctypes.c_void_p, ctypes.c_ulong] + [ctypes.c_int] * 5 + [ctypes.c_ulong] * 2
x.XSetSelectionOwner.argtypes = [ctypes.c_void_p] + [ctypes.c_ulong] * 3
d = x.XOpenDisplay(None)
w = x.XCreateSimpleWindow(d, x.XDefaultRootWindow(d), 0, 0, 1, 1, 0, 0, 0)
x.XSetSelectionOwner(d, x.XInternAtom(d, b"_REC_ZOOM", 0), w, 0)
x.XFlush(d)
time.sleep(30)
FAKE
xdotool key a; wait_for shown; y=$(keysy); python3 "$T/claim.py" & claim=$!
wait_for '[ "$(keysy)" -ge 720 ]'
check "the key display leaves the screen while zoomed" '[ "$(keysy)" = $((y + 720)) ]'
xdotool key b; sleep 0.2
check "new keys stay off the screen while zoomed" '[ "$(keysy)" = $((y + 720)) ]'
kill -9 $claim; wait $claim 2>/dev/null; wait_for '[ "$(keysy)" -lt 720 ]'
check "the key display comes back, even after a crash" '[ "$(keysy)" = $y ]'
printf 'running %s 1\n' $$ > "$T/run/rec.state"; W=$win
printf 'x\n%d\nx\n' "${W:-0}" > "$T/run/rec.last"; xdotool key a; wait_for shown
check "keys belong to the recorded window" '[ -n "$W" ] && [ "$(($(xprop -name rec-keys WM_TRANSIENT_FOR | awk "{print \$NF}")))" = "$((W))" ]'
rm "$T/run/rec.state" "$T/run/rec.last"; "$bin" keys 2>/dev/null; wait $kp
check "keys turn off" '! xwininfo -name rec-keys >/dev/null 2>&1 && grep -q "keys hidden" "$T/notes"'
ringed() { xwininfo -name rec-clicks 2>/dev/null | grep -q IsViewable; }
reset; "$bin" clicks 2>/dev/null & cp=$!; wait_for "xwininfo -name rec-clicks >/dev/null 2>&1"; sleep 0.2
xdotool mousemove 600 500 click 1; wait_for ringed
check "a click shows a ring around the pointer" 'ringed && xwininfo -name rec-clicks | grep -q "Absolute upper-left X:  576" && xwininfo -name rec-clicks | grep -q "Absolute upper-left Y:  476"'
sleep 0.8; check "the ring hides after a moment" '! ringed'
xdotool click 4; sleep 0.15; check "scrolling shows nothing" '! ringed'
xdotool mousedown 1; sleep 0.8; xdotool mousemove 700 550; sleep 0.1
check "the ring follows a drag" 'ringed && xwininfo -name rec-clicks | grep -q "Absolute upper-left X:  676"'
xdotool mouseup 1; sleep 0.8; check "the ring hides after a drag" '! ringed'
begin select; sleep 0.2; xdotool click 3; wait_for ringed
check "clicks show while a program holds the pointer" ringed
wait $pid
printf 'running %s 1\n' $$ > "$T/run/rec.state"
printf 'x\n%d\nx\n' "${W:-0}" > "$T/run/rec.last"; xdotool click 1; wait_for ringed
check "the ring belongs to the recorded window" '[ "$(($(xprop -name rec-clicks WM_TRANSIENT_FOR | awk "{print \$NF}")))" = "$((W))" ]'
rm "$T/run/rec.state" "$T/run/rec.last"; "$bin" clicks 2>/dev/null; wait $cp
check "clicks turn off" '! xwininfo -name rec-clicks >/dev/null 2>&1 && grep -q "clicks hidden" "$T/notes"'
drawn() { xwininfo -shape -name rec-draw 2>/dev/null | awk '/shape extents/{print $NF; exit}'; }
hold() { xdotool keydown d; "$bin" draw & }
line() { xdotool mousemove "$2" "$3" mousedown "$1"; sleep 0.05; xdotool mousemove "$4" "$5"; sleep 0.05; xdotool mouseup "$1"; sleep 0.1; }
reset; hold; dp=$!; wait_for "xwininfo -name rec-draw | grep -q IsViewable"; sleep 0.1
check "nothing is drawn at first" '[ "$(xwininfo -shape -name rec-draw | grep -c "0x0\|No window shape")" -ge 1 ] || [ -z "$(drawn)" ]'
line 1 100 100 200 150; one=$(drawn)
check "dragging draws a line" 'echo "$one" | grep -qE "^1[01][0-9]x[56][0-9]\+9[0-9]\+9[0-9]$"'
line 3 300 300 500 400; two=$(drawn)
check "a right drag adds an arrow" 'echo "$two" | grep -qE "^4[01][0-9]x3[01][0-9]\+9[0-9]\+9[0-9]$"'
line 3 600 600 602 601; sleep 0.1
check "a right click removes the last one" '[ "$(drawn)" = "$one" ]'
line 3 600 600 600 600
check "another right click removes the one before" '[ "$(drawn)" != "$one" ]'
xdotool keydown alt; line 1 100 100 200 150; xdotool keyup alt
check "alt and a left drag draws an arrow too" '[ -n "$(drawn)" ] && [ "$(drawn)" != "$one" ]'
"$bin" clicks 2>/dev/null & cp=$!; wait_for "xwininfo -name rec-clicks >/dev/null 2>&1"; sleep 0.2
xdotool click 1; sleep 0.2; check "drawing shows no click ring" '! ringed'
xdotool keyup d; sleep 0.2; xdotool click 1; wait_for ringed
check "the drawing stays and clicks work again" 'kill -0 $dp && ringed'
"$bin" clicks 2>/dev/null; wait $cp
hold; sleep 0.1; xdotool keyup d; wait_for "! kill -0 $dp"
check "a quick tap clears the drawing" '! kill -0 $dp 2>/dev/null && ! xwininfo -name rec-draw >/dev/null 2>&1'
"$bin" select 2>/dev/null & sp=$!; sleep 0.4; hold; dp=$!; sleep 0.3; xdotool key Escape; wait $sp
wait_for "xwininfo -name rec-draw 2>/dev/null | grep -q IsViewable"; line 1 100 100 200 150
check "drawing waits until the pointer is free" '[ -n "$(drawn)" ]'
xdotool keyup d; hold; sleep 0.1; xdotool keyup d; wait_for "! kill -0 $dp 2>/dev/null"
begin full; wait_for "test -e $T/run/rec.state"; hold; dp=$!; wait_for "xwininfo -name rec-draw | grep -q IsViewable"; line 1 100 100 200 150; xdotool keyup d; sleep 0.7
check "the drawing stays while recording" 'kill -0 $dp'
finish; wait_for "! kill -0 $dp"
check "the drawing clears when the recording stops" '! kill -0 $dp 2>/dev/null'
cat > "$T/disk.c" <<'FAKE'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statvfs.h>
int
statvfs(const char *path, struct statvfs *st)
{
	FILE *f = fopen(getenv("DISK"), "r");
	long mb = 0;

	(void)path;
	memset(st, 0, sizeof(*st));
	if (f && fscanf(f, "%ld", &mb) == 1)
		st->f_bavail = mb;
	if (f)
		fclose(f);
	st->f_bsize = st->f_frsize = 1000000;
	return 0;
}
FAKE
cc -shared -fPIC -o "$T/disk.so" "$T/disk.c"
export DISK="$T/disk"
disk() { echo "$1" > "$DISK.new"; mv "$DISK.new" "$DISK"; }
lowdisk() { LD_PRELOAD="$T/disk.so" "$bin" "$@" 2>/dev/null & pid=$!; }
reset; disk 400; lowdisk full; wait $pid; code=$?
check "a full disk refuses to start" '[ $code = 1 ] && [ ! -e "$T/args" ] && grep -q "only 400 MB left" "$T/notes"'
reset; disk 1500; lowdisk full; finish
check "a low disk is mentioned at the start" '[ $code = 0 ] && grep -q "only 1500 MB of disk left" "$T/notes" && ! grep -q "disk almost full" "$T/notes"'
reset; disk 9000; lowdisk full; wait_for "test -e $T/ready"; disk 1500; sleep 4.5
check "a disk getting low warns once" '[ "$(grep -c "disk almost full 1500 MB left" "$T/notes")" = 1 ] && kill -0 $pid'
disk 400; wait $pid; code=$?
check "a disk almost full stops and saves" '[ $code = 0 ] && grep -q "recording stopped the disk" "$T/notes" && grep -q "recording saved" "$T/notes" && ls "$HOME"/videos/*.mp4 >/dev/null'
saver() {
	python3 -c 'import ctypes
x = ctypes.CDLL("libX11.so.6"); s = ctypes.CDLL("libXss.so.1")
class Info(ctypes.Structure):
    _fields_ = [("w", ctypes.c_ulong), ("state", ctypes.c_int), ("kind", ctypes.c_int), ("til", ctypes.c_ulong), ("idle", ctypes.c_ulong), ("mask", ctypes.c_ulong)]
x.XOpenDisplay.restype = ctypes.c_void_p; x.XDefaultRootWindow.restype = ctypes.c_ulong; x.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
s.XScreenSaverQueryInfo.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.POINTER(Info)]
d = x.XOpenDisplay(None); i = Info(); s.XScreenSaverQueryInfo(d, x.XDefaultRootWindow(d), ctypes.byref(i)); print(i.state)'
}
reset; begin full; wait_for "test -e $T/run/rec.state"; xset s 1; sleep 2.5
check "screen stays awake while recording" '[ "$(saver)" = 0 ]'
"$bin" pause; wait_for "grep -q ^paused $T/run/rec.state"; sleep 2.5
check "screen can sleep while paused" '[ "$(saver)" = 1 ]'
"$bin" pause; wait_for "grep -q ^running $T/run/rec.state"; xset s reset; finish; sleep 2.5
check "screen can sleep after recording" '[ "$(saver)" = 1 ]'
xset s off; xset s reset
sed -i 's/popups *=.*/popups = 0;/' "$T/src/config.h"; make -s -C "$T/src" LIBDIR="$T/lib" rec
reset; begin select; drag $((X + 20)) $((Y + 20)) $((X + 20)) $((Y + 20)); finish
check "popups can be turned off for a window" 'grep -q -- "-popups no" "$T/args"'
again() {
	grep -oE -- '-w [^ ]+' "$T/args" > "$T/want"
	rm -f "$T/ready" "$T/args"
	begin last; finish
	grep -oE -- '-w [^ ]+' "$T/args" 2>/dev/null | cmp -s - "$T/want"
}
rm -f "$T/run/rec.last"; reset; begin last; wait $pid; code=$?
check "last with no history says so" '[ $code = 1 ] && grep -q "nothing to repeat" "$T/notes"'
reset; begin select; drag 100 100 300 251; finish
check "last repeats a region" again
reset; begin full; finish
check "last repeats the full screen" again
xterm -bw 0 -fn fixed -geometry 20x5+700+400 -e sleep 100 2>/dev/null &
xt2=$!
wait_for '[ "$(xdotool search --onlyvisible --class xterm | wc -l)" -gt '"$(xdotool search --onlyvisible --class xterm | wc -l)"' ]'
sleep 0.2
reset; begin select; drag 720 420 720 420; finish
check "last repeats a window" again
sed -i '3s/.*/1 Other/' "$T/run/rec.last"
reset; begin last; wait $pid; code=$?
check "last refuses a window id reused by another program" '[ $code = 1 ] && [ ! -e "$T/args" ]'
reset; begin select; drag 720 420 720 420; finish
kill $xt2; wait $xt2 2>/dev/null; sleep 0.2
reset; begin last; wait $pid; code=$?
check "last refuses a closed window" '[ $code = 1 ] && grep -q "window is closed" "$T/notes" && [ ! -e "$T/args" ]'
sed -i 's/startdelay *=.*/startdelay = 1500;/' "$T/src/config.h"; make -s -C "$T/src" LIBDIR="$T/lib" rec
reset; begin full; wait_for "grep -q 'starts now' $T/notes"; "$bin" stop; wait $pid; code=$?
check "stop during the countdown cancels and says so" '[ $code = 0 ] && [ ! -e "$T/args" ] && grep -q "recording cancelled" "$T/notes"'

echo "$fails failed"
[ $fails = 0 ]
