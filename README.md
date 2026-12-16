# Lunduke System Monitor

The default system monitor for LCOS. It is a GTK 3 application with a
classic menu bar and a small dark window: Overview, CPU, Memory, Network,
and Processes.

Version 0.3.13. License: GPL-3.0-or-later.

## What it shows

* Overview stacks three graphs. CPU is green, memory is magenta, and
  network draws receive above a centre line and send below it.
* CPU adds the kernel time, load, temperature when a sensor exists, and
  per-core bars.
* Memory adds a dashed used-plus-cache line, available and swap, and a
  breakdown of apps, kernel, shared, cache, and free. A wider window lists
  the biggest processes.
* Network lists interfaces with link speed or signal and the current
  rates. A wider window adds a top-talkers panel.
* Processes is a tree with a filter, CPU and memory columns, and End Task.
  A wider window adds PID, user, and Net. View switches pages with
  Ctrl+1 through Ctrl+5. Compact Mode is Ctrl+M.
* The default window is 480 by 400. At about 800 wide the extra columns
  and side panels appear. The size and the last page are saved in
  `~/.config/lunduke-system-monitor/settings.ini`.

View > Pause Updates (Ctrl+P) freezes the display. File > Save Snapshot writes
the current readings to a text file. CPU and memory lines use a 0–100%
scale, with a fill under the line. The samples on hand span the full width
of the graph, oldest at the left and newest at the right. Network receive
and send share a centre line, and a small rate stays near that line.
Per-core meters are separate lamps labelled with their percent, in core
order. A process that just appeared is tinted for a few seconds, and the
selection line shows its state, nice value, and thread count.

End Task sends SIGTERM to a process you own. Kill sends SIGKILL. Priority
is setpriority. Confirmation is on by default and can be turned off from
the Process menu. The sampler runs off the UI thread. The default interval
is one second (View, Update Interval).

Numbers come from `/proc` and `/sys` (`stat`, `meminfo`, `net/dev`,
`diskstats`, `loadavg`, and per-pid `stat` / `statm`). Disk throughput is
included in Edit, Copy. There is no systemd and no network access.

Per-process byte rates need a privileged packet counter. Matching
`/proc/net/tcp` inodes to every file descriptor would only show that a
socket exists, and reading every descriptor is too expensive for a
one-second refresh. The Net column and Top Talkers therefore show an
em dash.

## Build

```sh
meson setup build
ninja -C build
xvfb-run -a meson test -C build
```

The binary is `build/lunduke-system-monitor`.

## Package

```sh
./packaging/build-deb.sh
```

That produces `lunduke-system-monitor_0.3.13-1_amd64.deb`.
