// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "args.hpp"
#include "format.hpp"
#include "parse.hpp"
#include "version.hpp"
#include "window.hpp"

#include <gdk/gdk.h>
#include <glib-unix.h>
#include <gdkmm/pixbuf.h>
#include <glibmm/fileutils.h>
#include <glibmm/main.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/main.h>
#include <gtkmm/stylecontext.h>
#include <gtkmm/window.h>

#include <clocale>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

extern "C" gboolean quit_on_signal(gpointer data) {
  static_cast<Gtk::Window*>(data)->close();
  return G_SOURCE_REMOVE;
}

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

  const lsm::ProgramArgs parsed = lsm::parse_program_args(argc, argv);
  if (!parsed.ok) {
    std::cerr << parsed.message << "\n";
    return 2;
  }
  if (parsed.version) {
    std::cout << LSM_VERSION << "\n";
    return 0;
  }
  if (parsed.help) {
    std::cout << "lunduke-system-monitor " << LSM_VERSION
              << "\nA system monitor for LCOS.\n\n"
                 "  --version\n  --help\n"
                 "  --page NAME, --page=NAME\n"
                 "  --geometry WxH, --geometry=WxH\n"
                 "  --interval-ms N, --interval-ms=N\n"
                 "  --self-test\n"
                 "  GTK options such as --display, --name, --class, --sync,\n"
                 "  --gtk-module, --gdk-debug, and --disable-crash-handler\n";
    return 0;
  }
  const bool self_test = parsed.self_test;
  const bool timing = parsed.startup_timing || g_getenv("LUNDUKE_SYSMON_TIMING") != nullptr;

  std::vector<std::string> gtk_tokens = parsed.gtk;
  std::vector<char*> forwarded;
  forwarded.push_back(argv[0]);
  for (std::string& token : gtk_tokens) {
    forwarded.push_back(token.empty() ? const_cast<char*>(token.c_str()) : &token[0]);
  }
  int count = static_cast<int>(forwarded.size());
  char** args = forwarded.data();
  Gtk::Main kit(count, args);
  // gtk_init applies the environment locale and undoes the C numeric locale
  // set above, so "1.2" would be printed "1,2".
  std::setlocale(LC_NUMERIC, "C");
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
  if (parsed.width > 0) {
    settings.width = parsed.width;
    settings.height = parsed.height;
  }
  if (!parsed.page.empty()) settings.page = lsm::page_from_id(parsed.page);
  if (parsed.interval_ms > 0) settings.interval_ms = parsed.interval_ms;

  lsm::MainWindow window(settings);
  g_unix_signal_add(SIGTERM, quit_on_signal, &window);
  g_unix_signal_add(SIGINT, quit_on_signal, &window);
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
