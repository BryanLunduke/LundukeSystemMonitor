#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Close Save Snapshot before its idle resize runs, then check a normal open
# and save on a 1280x800 screen.
set -eu
if [ -z "${LSM_UNDER_XVFB:-}" ]; then
  LSM_UNDER_XVFB=1 exec xvfb-run -a -s "-screen 0 1280x800x24" "$0" "$@"
fi
bin=${1:?binary}
home=$(mktemp -d)
wm=
pid=
cleanup() {
  if [ -n "$pid" ]; then kill "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; fi
  if [ -n "$wm" ]; then kill "$wm" 2>/dev/null || true; wait "$wm" 2>/dev/null || true; fi
  rm -rf "$home"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

if command -v xfwm4 >/dev/null 2>&1; then
  HOME="$home" XDG_CONFIG_HOME="$home/config" XDG_CACHE_HOME="$home/cache" xfwm4 --compositor=off >"$home/wm.log" 2>&1 &
  wm=$!
elif command -v openbox >/dev/null 2>&1; then
  HOME="$home" openbox --sm-disable >"$home/wm.log" 2>&1 &
  wm=$!
fi
if [ -n "$wm" ]; then sleep 0.3; fi

HOME="$home" XDG_CONFIG_HOME="$home/config" XDG_CACHE_HOME="$home/cache" XDG_DATA_HOME="$home/data" GSETTINGS_BACKEND=memory G_DEBUG=fatal-criticals NO_AT_BRIDGE=1 "$bin" "$home/snapshot.txt" >"$home/out" 2>&1 &
pid=$!
status=0
wait "$pid" || status=$?
pid=
cat "$home/out"
if [ "$status" -ne 0 ]; then
  if [ -f "$home/wm.log" ]; then cat "$home/wm.log" >&2; fi
  exit "$status"
fi
grep -F "snapshot dialog ok" "$home/out" >/dev/null
if grep -Eq "CRITICAL|ERROR: AddressSanitizer|runtime error:" "$home/out"; then
  exit 1
fi
