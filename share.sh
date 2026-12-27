#!/bin/sh
set -u

usage() {
	echo "usage: share trim FILE | small MB FILE | gif FPS WIDTH FILE" >&2
	exit 2
}

say() {
	notify-send -a rec -u low -- "$1" "$2"
}

fail() {
	say "$1" "$2"
	exit 1
}

probe() {
	ffprobe -v error "$@" -of csv=p=0 "$file" 2>/dev/null | head -n 1
}

pickname() {
	out=$1.$2
	n=2
	while [ -e "$out" ]; do
		out=$1_$n.$2
		n=$((n + 1))
	done
}

convert() {
	nice -n 10 ffmpeg -nostdin -v error -y "$@" 2>> "$tmp/log"
}

reason() {
	tail -n 1 "$tmp/log" 2>/dev/null
}

finish() {
	mv -- "$part" "$out" || fail "$1 failed" "cannot write $out"
	rm -rf "$tmp"
	trap - EXIT
	exec "${REC:-rec}" menu "$out"
}

[ $# -ge 2 ] || usage
job=$1
for file; do :; done
[ -f "$file" ] || fail "$job failed" "the file is gone: $file"
type=${file##*.}
base=${file%.*}
length=$(probe -show_entries format=duration)
case $length in
''|N/A) fail "$job failed" "cannot read $file" ;;
esac
picture=$(probe -select_streams v:0 -show_entries stream=codec_name)
sound=$(probe -select_streams a:0 -show_entries stream=codec_name)
tmp=$(mktemp -d "${file%/*}/.share.XXXXXX") || fail "$job failed" "cannot write next to $file"
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM

case $job in
trim)
	[ $# -eq 2 ] || usage
	MARKS=$tmp/marks mpv --force-window --keep-open=yes --script="$(dirname "$0")/trim.lua" "$file" >/dev/null 2>&1
	[ -s "$tmp/marks" ] || exit 0
	read -r from to < "$tmp/marks"
	pickname "${base}_trim" "$type"
	part=$tmp/part.$type
	if [ -n "$picture" ]; then
		say "trimming" "${file##*/}"
		set -- -c:v libx264 -preset veryfast -crf 18 -pix_fmt yuv420p -c:a aac -b:a 192k -movflags +faststart
	else
		set -- -c copy
	fi
	convert -ss "$from" -to "$to" -i "$file" "$@" "$part" || fail "trim failed" "$(reason)"
	finish trim
	;;
small)
	[ $# -eq 3 ] || usage
	limit=$(($2 * 1000000))
	[ -n "$picture" ] || fail "no smaller copy" "this file has no picture"
	[ "$(stat -c %s -- "$file")" -gt "$limit" ] || fail "no smaller copy needed" "it is already under $2 MB"
	voice=0
	[ -n "$sound" ] && voice=96
	rate=$(awk -v l="$limit" -v d="$length" -v v="$voice" 'BEGIN { printf "%d", l * 8 * 0.94 / d / 1000 - v }')
	[ "$rate" -ge 100 ] || fail "no smaller copy" "it is too long for $2 MB, trim it first"
	height=1080
	[ "$rate" -lt 1500 ] && height=720
	[ "$rate" -lt 500 ] && height=480
	pickname "${base}_small" mp4
	part=$tmp/part.mp4
	say "making a smaller copy" "this can take a while"
	view="fps=30,scale=-2:'trunc(min($height,ih)/2)*2'"
	convert -i "$file" -vf "$view" -c:v libx264 -preset medium -b:v "${rate}k" -pix_fmt yuv420p -maxrate "$((rate * 2))k" -bufsize "$((rate * 2))k" -pass 1 -passlogfile "$tmp/pass" -an -f null - ||
		fail "smaller copy failed" "$(reason)"
	for try in 1 2 3 4; do
		convert -i "$file" -vf "$view" -c:v libx264 -preset medium -b:v "${rate}k" -maxrate "$((rate * 2))k" -bufsize "$((rate * 2))k" -pix_fmt yuv420p -pass 2 -passlogfile "$tmp/pass" -c:a aac -b:a 96k -ac 2 -movflags +faststart "$part" ||
			fail "smaller copy failed" "$(reason)"
		size=$(stat -c %s -- "$part")
		[ "$size" -le "$limit" ] && break
		[ "$try" -lt 4 ] || fail "smaller copy failed" "it did not fit in $2 MB"
		rate=$(awk -v r="$rate" -v l="$limit" -v s="$size" 'BEGIN { printf "%d", r * l / s * 0.93 }')
	done
	finish "smaller copy"
	;;
gif)
	[ $# -eq 4 ] || usage
	[ -n "$picture" ] || fail "no gif" "this file has no picture"
	[ "${length%.*}" -le 60 ] || fail "no gif" "it is longer than a minute, trim it first"
	pickname "$base" gif
	part=$tmp/part.gif
	say "making a gif" "${file##*/}"
	convert -i "$file" -vf "fps=$2,scale='min($3,iw)':-1:flags=lanczos,split[a][b];[a]palettegen=stats_mode=diff[p];[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle" "$part" ||
		fail "gif failed" "$(reason)"
	finish gif
	;;
*)
	usage
	;;
esac
