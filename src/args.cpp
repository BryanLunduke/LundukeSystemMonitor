// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "args.hpp"

#include <stdexcept>
#include <string>

namespace lsm {
namespace {

bool parse_geom(const std::string& text, int& w, int& h) {
  const auto x = text.find('x');
  if (x == std::string::npos || x == 0 || x + 1 >= text.size()) return false;
  try {
    std::size_t nw = 0;
    std::size_t nh = 0;
    const int width = std::stoi(text.substr(0, x), &nw);
    const int height = std::stoi(text.substr(x + 1), &nh);
    if (nw != x || nh != text.size() - x - 1) return false;
    w = width;
    h = height;
  } catch (...) {
    return false;
  }
  return w >= 320 && h >= 240 && w <= 4000 && h <= 3000;
}

bool gtk_flag(const std::string& key) {
  return key == "sync" || key == "g-fatal-warnings" || key == "disable-crash-handler";
}

bool gtk_value(const std::string& key) {
  return key == "display" || key == "name" || key == "class" || key == "gtk-module" ||
         key == "gdk-debug" || key == "gdk-no-debug" || key == "gtk-debug" || key == "gtk-no-debug";
}

void split_long(const std::string& arg, std::string& key, bool& has_value, std::string& value) {
  const auto eq = arg.find('=');
  if (eq == std::string::npos) {
    key = arg.substr(2);
    has_value = false;
    value.clear();
    return;
  }
  key = arg.substr(2, eq - 2);
  has_value = true;
  value = arg.substr(eq + 1);
}

}  // namespace

ProgramArgs parse_program_args(int argc, char** argv) {
  ProgramArgs out;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i] ? argv[i] : "";
    if (arg == "--self-test") {
      out.self_test = true;
      continue;
    }
    if (arg == "--version") {
      out.version = true;
      return out;
    }
    if (arg == "--help") {
      out.help = true;
      return out;
    }
    if (arg == "--startup-timing") {
      out.startup_timing = true;
      continue;
    }
    if (arg == "-") {
      out.ok = false;
      out.message = "unknown option -";
      return out;
    }
    if (arg.empty() || arg[0] != '-') {
      // A file name is not an option. GTK ignores it.
      out.gtk.push_back(arg);
      continue;
    }
    if (arg.size() < 2 || arg[1] != '-') {
      out.ok = false;
      out.message = "unknown option " + arg;
      return out;
    }
    std::string key;
    bool has_value = false;
    std::string value;
    split_long(arg, key, has_value, value);

    auto take_value = [&](std::string& dest) -> bool {
      if (has_value) {
        dest = value;
        return true;
      }
      if (i + 1 >= argc || !argv[i + 1] || argv[i + 1][0] == '-') return false;
      dest = argv[++i];
      return true;
    };

    if (key == "page") {
      std::string page;
      if (!take_value(page) || page.empty()) {
        out.ok = false;
        out.message = "page looks like overview";
        return out;
      }
      // page_from_id() maps anything unknown to Overview, so reject a typo
      // here instead of silently opening Overview.
      if (page != "overview" && page != "cpu" && page != "memory" && page != "network" &&
          page != "processes") {
        out.ok = false;
        out.message = "unknown page " + page + " (use overview, cpu, memory, network, or processes)";
        return out;
      }
      out.page = page;
      continue;
    }
    if (key == "geometry") {
      std::string text;
      int w = 0;
      int h = 0;
      if (!take_value(text) || !parse_geom(text, w, h)) {
        out.ok = false;
        out.message = "geometry looks like 480x400";
        return out;
      }
      out.width = w;
      out.height = h;
      continue;
    }
    if (key == "interval-ms") {
      std::string text;
      if (!take_value(text)) {
        out.ok = false;
        out.message = "interval looks like 1000";
        return out;
      }
      try {
        std::size_t n = 0;
        const int ms = std::stoi(text, &n);
        if (n != text.size()) throw std::invalid_argument("tail");
        out.interval_ms = ms;
      } catch (const std::exception&) {
        out.ok = false;
        out.message = "interval looks like 1000";
        return out;
      }
      continue;
    }
    if (gtk_flag(key)) {
      out.gtk.push_back(arg);
      continue;
    }
    if (gtk_value(key)) {
      if (has_value) {
        out.gtk.push_back(arg);
        continue;
      }
      out.gtk.push_back(arg);
      if (i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-') out.gtk.push_back(argv[++i]);
      continue;
    }
    out.ok = false;
    out.message = "unknown option " + arg;
    return out;
  }
  return out;
}

}  // namespace lsm
