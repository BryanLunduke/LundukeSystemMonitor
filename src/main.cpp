// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "format.hpp"
#include "parse.hpp"
#include "version.hpp"
#include "window.hpp"

#include <gdk/gdk.h>
#include <gdkmm/pixbuf.h>
#include <glibmm/fileutils.h>
#include <glibmm/main.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/main.h>
#include <gtkmm/stylecontext.h>
#include <gtkmm/window.h>

#include <clocale>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

const char kCss[] =
    ".lsm-body, .lsm-page, .lsm-stack {\n"
    "  background-color: #05080f;\n"
    "}\n"
    ".lsm-scroll, .lsm-scroll viewport {\n"
    "  background-color: #05080f;\n"
    "  border: none;\n"
    "}\n"
    ".lsm-scroll scrollbar slider {\n"
    "  background-color: #1b3c48;\n"
    "  border-radius: 4px;\n"
    "  min-width: 6px;\n"
    "  min-height: 6px;\n"
    "}\n"
    "entry.lsm-filter {\n"
    "  background-image: none;\n"
    "  background-color: #0b121c;\n"
    "  color: #e7fff3;\n"
    "  border: 1px solid #1c3a44;\n"
    "  border-radius: 3px;\n"
    "  box-shadow: none;\n"
    "  caret-color: #3dff7a;\n"
    "  font-family: \"DejaVu Sans Mono\", monospace;\n"
    "  font-size: 9pt;\n"
    "  min-height: 0;\n"
    "  padding: 2px 8px;\n"
    "}\n"
    "entry.lsm-filter placeholder {\n"
    "  color: #7d93a1;\n"
    "}\n"
    "button.lsm-mode {\n"
    "  background-image: none;\n"
    "  background-color: #071018;\n"
    "  color: #7d93a1;\n"
    "  border: 1px solid #234048;\n"
    "  border-radius: 3px;\n"
    "  box-shadow: none;\n"
    "  text-shadow: none;\n"
    "  font-family: \"DejaVu Sans\", sans-serif;\n"
    "  font-size: 8pt;\n"
    "  font-weight: bold;\n"
    "  padding: 1px 8px;\n"
    "}\n"
    "button.lsm-mode.active {\n"
    "  color: #3dff7a;\n"
    "  border-color: #3dff7a;\n"
    "}\n"
    "button.lsm-end {\n"
    "  background-image: none;\n"
    "  background-color: #14080c;\n"
    "  color: #ff4458;\n"
    "  border: 1px solid #ff3048;\n"
    "  border-radius: 3px;\n"
    "  box-shadow: none;\n"
    "  text-shadow: none;\n"
    "  font-family: \"DejaVu Sans\", sans-serif;\n"
    "  font-size: 8pt;\n"
    "  font-weight: bold;\n"
    "  padding: 2px 10px;\n"
    "}\n"
    "button.lsm-end:hover {\n"
    "  background-color: #2a1018;\n"
    "}\n"
    "label.lsm-sel {\n"
    "  color: #e7fff3;\n"
    "  font-family: \"DejaVu Sans Mono\", monospace;\n"
    "  font-size: 9pt;\n"
    "}\n";

std::string exe_dir() {
  char buf[4096];
  const ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n <= 0) return ".";
  buf[n] = 0;
  std::string path(buf);
  const auto slash = path.rfind('/');
  return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

void load_icon() {
  const std::string dir = exe_dir();
  const char* tail = "icons/hicolor/128x128/apps/org.lunduke.SystemMonitor.png";
  const std::string paths[] = {
      "data/" + std::string(tail),
      dir + "/../data/" + tail,
      dir + "/../../data/" + tail,
      "/usr/share/icons/hicolor/128x128/apps/org.lunduke.SystemMonitor.png",
  };
  for (const std::string& path : paths) {
    if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS)) continue;
    try {
      Gtk::Window::set_default_icon(Gdk::Pixbuf::create_from_file(path));
      return;
    } catch (const Glib::Error&) {
    }
  }
}

bool logic_ok() {
  std::vector<lsm::CpuTimes> cpus;
  if (!lsm::parse_stat("cpu  10 0 5 85 0 0 0 0 0 0\n", cpus) || cpus.size() != 1 || cpus[0].user != 10) {
    return false;
  }
  double up = 0;
  if (!lsm::parse_uptime("274320.00 1\n", up)) return false;
  if (lsm::format_uptime(up) != "3d 04:12") return false;
  return true;
}

bool parse_geom(const std::string& text, int& w, int& h) {
  const auto x = text.find('x');
  if (x == std::string::npos || x == 0) return false;
  try {
    w = std::stoi(text.substr(0, x));
    h = std::stoi(text.substr(x + 1));
  } catch (...) {
    return false;
  }
  return w >= 320 && h >= 240 && w <= 4000 && h <= 3000;
}

}  // namespace

int main(int argc, char** argv) {
  const gint64 started = g_get_monotonic_time();
  g_set_prgname("lunduke-system-monitor");
  gdk_set_allowed_backends("x11");
  if (!g_getenv("DBUS_SESSION_BUS_ADDRESS") && !g_getenv("NO_AT_BRIDGE")) {
    g_setenv("NO_AT_BRIDGE", "1", TRUE);
  }
  std::setlocale(LC_NUMERIC, "C");

  if (!logic_ok()) {
    std::cerr << "self-check failed\n";
    return 1;
  }

  bool self_test = false;
  bool timing = g_getenv("LUNDUKE_SYSMON_TIMING") != nullptr;
  int geom_w = -1;
  int geom_h = -1;
  int interval = -1;
  std::string page;
  std::vector<char*> forwarded;
  forwarded.push_back(argv[0]);
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--self-test") self_test = true;
    else if (arg == "--version") {
      std::cout << LSM_VERSION << "\n";
      return 0;
    } else if (arg == "--help") {
      std::cout << "lunduke-system-monitor " << LSM_VERSION
                << "\nA system monitor for LCOS.\n\n"
                   "  --version\n  --help\n  --page overview|cpu|memory|network|processes\n"
                   "  --geometry WxH\n  --interval-ms N\n  --self-test\n";
      return 0;
    } else if (arg == "--page") {
      if (i + 1 >= argc || argv[i + 1][0] == '-') {
        std::cerr << "page looks like overview\n";
        return 2;
      }
      page = argv[++i];
    } else if (arg == "--geometry") {
      if (i + 1 >= argc || !parse_geom(argv[i + 1], geom_w, geom_h)) {
        std::cerr << "geometry looks like 480x400\n";
        return 2;
      }
      ++i;
    } else if (arg == "--interval-ms") {
      if (i + 1 >= argc) {
        std::cerr << "interval looks like 1000\n";
        return 2;
      }
      try {
        interval = std::stoi(argv[++i]);
      } catch (const std::exception&) {
        std::cerr << "interval looks like 1000\n";
        return 2;
      }
    } else if (arg == "--startup-timing") timing = true;
    else if (arg == "--display") {
      // GTK still has to see the display name. Every other unknown flag
      // used to be ignored and the window opened anyway.
      if (i + 1 >= argc || argv[i + 1][0] == '-') {
        std::cerr << "unknown option " << arg << "\n";
        return 2;
      }
      forwarded.push_back(argv[i]);
      forwarded.push_back(argv[++i]);
    } else if (!arg.empty() && arg[0] == '-') {
      std::cerr << "unknown option " << arg << "\n";
      return 2;
    } else forwarded.push_back(argv[i]);
  }

  int count = static_cast<int>(forwarded.size());
  char** args = forwarded.data();
  Gtk::Main kit(count, args);
  load_icon();
  try {
    auto css = Gtk::CssProvider::create();
    css->load_from_data(kCss);
    if (Gdk::Screen::get_default()) {
      Gtk::StyleContext::add_provider_for_screen(Gdk::Screen::get_default(), css,
                                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
  } catch (const Glib::Error& err) {
    std::cerr << err.what() << "\n";
  }

  lsm::Settings settings;
  settings.load();
  if (geom_w > 0) {
    settings.width = geom_w;
    settings.height = geom_h;
  }
  if (!page.empty()) settings.page = lsm::page_from_id(page);
  if (interval > 0) settings.interval_ms = interval;

  lsm::MainWindow window(settings);
  if (timing) {
    lsm::set_timing_origin(started);
    window.signal_map().connect([started] {
      std::cerr << "startup_ms=" << (g_get_monotonic_time() - started) / 1000.0 << "\n";
    });
  }
  if (self_test) {
    window.set_self_test(true);
    Glib::signal_timeout().connect_once(
        [] {
          std::cerr << "self-test timed out\n";
          std::exit(1);
        },
        8000);
  }
  window.show_all();
  Gtk::Main::run(window);
  return 0;
}
