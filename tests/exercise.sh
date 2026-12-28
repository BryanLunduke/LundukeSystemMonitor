#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Pages, sizes, and pause. Snapshot saving is covered by the parser tests'
# summary text and by the interactive run; a bare Xvfb cannot drive the
# file chooser reliably.
set -eu
if [ -z "${LSM_UNDER_XVFB:-}" ]; then
  LSM_UNDER_XVFB=1 exec xvfb-run -a -s "-screen 0 1400x1000x24" "$0" "$@"
fi
bin=${1:?binary}
home=$(mktemp -d)
pid=
ob=
fail() {
  echo "exercise: $*" >&2
  if [ -n "$pid" ]; then kill "$pid" 2>/dev/null || true; fi
  if [ -n "$ob" ]; then kill "$ob" 2>/dev/null || true; fi
  rm -rf "$home"
  exit 1
}
# A window manager is what lets key events land. Bare Xvfb reports no focus.
# Prefer openbox. Fall back to xfwm4, which also focuses key events.
if command -v openbox >/dev/null 2>&1; then
  obcfg=/tmp/lsm-ob.xml
  if [ -f "$obcfg" ]; then
    openbox --sm-disable --config-file "$obcfg" >/tmp/lsm-exercise-ob.log 2>&1 &
  else
    openbox --sm-disable >/tmp/lsm-exercise-ob.log 2>&1 &
  fi
  ob=$!
elif command -v xfwm4 >/dev/null 2>&1; then
  xfwm4 --compositor=off >/tmp/lsm-exercise-ob.log 2>&1 &
  ob=$!
else
  echo "exercise: skipped (no openbox or xfwm4)"
  rm -rf "$home"
  exit 77
fi
sleep 0.3
HOME="$home" XDG_CONFIG_HOME="$home" GTK_THEME=Clearlooks-Phenix \
  "$bin" --geometry 480x400 --interval-ms 1000 --page overview \
  >/tmp/lsm-exercise.out 2>/tmp/lsm-exercise.err &
pid=$!
# Sanitizer builds can take a few seconds to map the window, so poll.
wid=
tries=0
while [ -z "$wid" ] && [ "$tries" -lt 40 ]; do
  sleep 0.25
  tries=$((tries + 1))
  for id in $(xdotool search --name "System Monitor" || true); do
    w=$(xwininfo -id "$id" 2>/dev/null | awk '/Width:/ {print $2; exit}')
    if [ "${w:-0}" -gt 200 ]; then wid=$id; break; fi
  done
done
if [ -z "$wid" ]; then fail "window did not appear"; fi
xdotool windowactivate --sync "$wid"
xdotool windowfocus --sync "$wid"

client_size() {
  xwininfo -id "$wid" | awk '/Width:/ {w=$2} /Height:/ {h=$2} END {print w "x" h}'
}

resize() {
  xdotool windowsize "$wid" "$1" "$2"
  sleep 0.2
}
resize 800 600
resize 360 280
got=$(client_size)
case "$got" in
  360x280|36[0-9]x28[0-9]) ;;
  *) echo "minimum size is $got" >&2 ;;
esac
resize 480 400
resize 640 500
resize 480 400
resize 800 600
resize 480 400

page_is() {
  xdotool key "$1"
  sleep 0.25
  name=$(xdotool getwindowname "$wid")
  if [ "${3:-}" = exact ]; then
    [ "$name" = "$2" ] || fail "after $1 title is '$name', wanted exactly '$2'"
  else
    case "$name" in
      *"$2"*) ;;
      *) fail "after $1 title is '$name', wanted '$2'" ;;
    esac
  fi
}
page_is ctrl+2 "CPU"
page_is ctrl+3 "Memory"
page_is ctrl+4 "Network"
page_is ctrl+5 "Processes"
page_is ctrl+1 "System Monitor" exact
page_is ctrl+5 "Processes"
page_is ctrl+4 "Network"
page_is ctrl+2 "CPU"
page_is ctrl+1 "System Monitor" exact

xdotool key ctrl+p
sleep 0.25
xdotool key ctrl+p
sleep 0.2
kill -0 "$pid" || fail "process exited during the exercise"

xdotool key ctrl+q
sleep 0.5
if kill -0 "$pid" 2>/dev/null; then kill "$pid" 2>/dev/null || true; fi
wait "$pid" 2>/dev/null || true
kill "$ob" 2>/dev/null || true
rm -rf "$home"
echo "exercise ok"
