#!/bin/sh
# Run against an installed build on a private Xvfb display.
set -eu
work=$(mktemp -d)
pid=
cleanup() {
    if [ -n "$pid" ]; then kill "$pid" 2>/dev/null || true; fi
    if [ -f "$work/gui.log" ]; then cat "$work/gui.log"; fi
    rm -rf "$work"
}
trap cleanup EXIT
export LC_ALL=C XDG_CONFIG_HOME="$work" GTK_A11Y=none GSK_RENDERER=cairo
export GDK_BACKEND=x11 G_DEBUG=fatal-criticals

hardinfo2 -v | grep -i 'hardinfo2 version'
for format in text html shell; do
    timeout 60 hardinfo2 -q -r -s -f "$format" >"$work/$format"
    grep -q 'Computer' "$work/$format"
done
grep -q '</html>' "$work/html"
hardinfo2 -u ignored -v 2>"$work/legacy" >/dev/null
grep -q 'uploads have been removed' "$work/legacy"
if grep -E 'generate_contents_for_upload|"POST"|[?&](CPU|MT|BUN)=' shell/syncmanager.c modules/benchmark.c; then
    exit 1
fi

hardinfo2 >"$work/gui.log" 2>&1 &
pid=$!
window=$(timeout 10 xdotool search --sync --onlyvisible --pid "$pid" | head -1)
xdotool windowfocus "$window"
sleep 2
page() {
    xdotool key ctrl+k ctrl+a
    xdotool type --delay 2 "$1"
    xdotool key Return
}
page 'Memory Usage'
sleep 2
xdotool key ctrl+f
xdotool type 'MemTotal'
xdotool key Return Escape ctrl+shift+c
page 'CPU Fibonacci'
sleep 1
xdotool key ctrl+r
sleep 1
# Opening and refreshing a comparison must not start a child benchmark.
for child in $(cat "/proc/$pid/task/$pid/children"); do
    if [ -e "/proc/$child/exe" ] && [ "$(readlink "/proc/$child/exe")" = "$(command -v hardinfo2)" ]; then
        exit 1
    fi
done
# Only an explicit Run should create a child. Escape stops it through
# the running dialog. The test display uses the default 1060 x 740 window.
xdotool mousemove --window "$window" 665 123 click 1
sleep .5
benchmark=
for child in $(cat "/proc/$pid/task/$pid/children"); do
    if [ -e "/proc/$child/exe" ] && [ "$(readlink "/proc/$child/exe")" = "$(command -v hardinfo2)" ]; then
        benchmark=$child
    fi
done
test -n "$benchmark"
xdotool key Escape
timeout 4 sh -c 'while kill -0 "$1" 2>/dev/null; do sleep .1; done' sh "$benchmark"
sleep .5
xdotool key ctrl+s
sleep .5
xdotool key Escape
sleep .5
xdotool windowsize "$window" 430 660
sleep .5
page 'Overview'
xdotool key F9 F9
xdotool windowsize "$window" 1060 740
sleep .5
for name in 'Kernel Modules' 'Sensors' 'Interfaces' 'Summary' 'Overview'; do
    page "$name"
done
sleep 1
xdotool key ctrl+q
timeout 15 sh -c 'while kill -0 "$1" 2>/dev/null; do sleep .1; done' sh "$pid"
wait "$pid"
pid=

# Opt in inside the isolated profile. No requests reach the external service.
cc -shared -fPIC tests/offline-soup.c -o "$work/offline.so" $(pkg-config --cflags --libs libsoup-3.0)
printf '\n[Sync]\nOnStartup=true\n' >> "$work/hardinfo2/settings.ini"
cache="$work/hardinfo2/benchmark.json"
printf 'preserve this cache\n' > "$cache"
touch -t 202001010000 "$cache"
LD_PRELOAD="$work/offline.so" hardinfo2 >>"$work/gui.log" 2>&1 &
pid=$!
window=$(timeout 10 xdotool search --sync --onlyvisible --pid "$pid" | head -1)
timeout 10 sh -c 'until grep -Fq "offline GET https://api.hardinfo2.org/benchmark.json?ver=" "$1"; do sleep .1; done' sh "$work/gui.log"
sleep .5
grep -qx 'preserve this cache' "$cache"
cmp "$work/hardinfo2/vendor.ids" /usr/share/hardinfo2/vendor.ids
xdotool windowfocus "$window" key ctrl+q
wait "$pid"
pid=
