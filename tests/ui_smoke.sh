#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Open the real window under Xvfb long enough to map, then quit.
set -eu
# A leftover DISPLAY in the environment may not be usable. Always take a
# private server unless this script already started one.
if [ -z "${LSM_UNDER_XVFB:-}" ]; then
  LSM_UNDER_XVFB=1 exec xvfb-run -a "$0" "$@"
fi
bin=${1:?binary}
home=$(mktemp -d)
out=$(HOME="$home" XDG_CONFIG_HOME="$home" timeout 20 "$bin" --self-test 2>&1) || {
  echo "$out"
  rm -rf "$home"
  exit 1
}
rm -rf "$home"
printf '%s\n' "$out" | grep -F "self-test ok" >/dev/null
echo "ui smoke ok"
