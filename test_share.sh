#!/bin/sh
cd "$(dirname "$0")"
for tool in ffmpeg ffprobe; do
	command -v "$tool" >/dev/null || { echo "the tests need: $tool" >&2; exit 1; }
done
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir "$T/bin" "$T/v"
cat > "$T/bin/notify-send" <<'FAKE'
#!/bin/sh
printf '%s\n' "$*" >> "$T/notes"
FAKE
cat > "$T/bin/mpv" <<'FAKE'
#!/bin/sh
[ -e "$T/cancel" ] || echo "1.000 2.500" > "$MARKS"
FAKE
cat > "$T/bin/rec" <<'FAKE'
#!/bin/sh
printf '%s\n' "$*" > "$T/menu"
FAKE
chmod +x "$T/bin/"*
export T PATH="$T/bin:$PATH" REC="$T/bin/rec"
failed=0
check() {
	if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; failed=$((failed + 1)); fi
}
len() { ffprobe -v error -show_entries format=duration -of csv=p=0 "$1"; }
wide() { ffprobe -v error -select_streams v -show_entries stream=width,height -of csv=p=0 "$1"; }
near() { awk -v a="$1" -v b="$2" 'BEGIN { d = a - b; exit !(d < 0.1 && d > -0.1) }'; }

V="$T/v/my clip.mp4"
ffmpeg -v error -f lavfi -i testsrc2=s=1280x720:r=60 -f lavfi -i sine=440 -vf noise=alls=60:allf=t -t 4 -c:v libx264 -preset ultrafast -crf 18 -c:a aac "$V"
ffmpeg -v error -f lavfi -i sine=440 -t 4 "$T/v/s.mp3"
sum=$(cksum < "$V")

sh share.sh trim "$V"
check "trim keeps the marked part" 'near "$(len "$T/v/my clip_trim.mp4")" 1.5 && grep -q "^menu .*my clip_trim.mp4$" "$T/menu"'
sh share.sh trim "$V"
check "a second trim gets its own name" '[ -e "$T/v/my clip_trim_2.mp4" ]'
sh share.sh trim "$T/v/s.mp3"
check "trim works on sound" 'near "$(len "$T/v/s_trim.mp3")" 1.5'
touch "$T/cancel"; rm "$T/menu"; n=$(ls "$T/v" | wc -l); sh share.sh trim "$V"; code=$?; rm "$T/cancel"
check "cancelling trim changes nothing" '[ $code = 0 ] && [ "$(ls "$T/v" | wc -l)" = $n ] && [ ! -e "$T/menu" ]'
sh share.sh small 2 "$V"
check "smaller copy fits the size" '[ "$(stat -c %s "$T/v/my clip_small.mp4")" -le 2000000 ] && near "$(len "$T/v/my clip_small.mp4")" 4'
sh share.sh small 900 "$V"; code=$?
check "a file that already fits is left alone" '[ $code = 1 ] && grep -q "already under 900 MB" "$T/notes"'
sh share.sh small 1 "$T/v/s.mp3"; check "no smaller copy of sound" 'grep -q "no picture" "$T/notes"'
sh share.sh gif 12 640 "$V"
check "gif is scaled down" '[ "$(wide "$T/v/my clip.gif")" = 640,360 ] && grep -q "my clip.gif" "$T/menu"'
ffmpeg -v error -f lavfi -i color=s=64x64:r=1 -t 70 -c:v libx264 "$T/v/long.mp4"
sh share.sh gif 12 640 "$T/v/long.mp4"; check "a long gif is refused" 'grep -q "longer than a minute" "$T/notes" && [ ! -e "$T/v/long.gif" ]'
echo junk > "$T/v/bad.mp4"; sh share.sh trim "$T/v/bad.mp4"; code=$?
check "a broken file says so" '[ $code = 1 ] && grep -q "cannot read" "$T/notes"'
check "the original is untouched and nothing is left behind" '[ "$(cksum < "$V")" = "$sum" ] && [ -z "$(find "$T/v" -name ".share*")" ]'
echo "$failed failed"
[ "$failed" = 0 ]
