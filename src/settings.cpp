// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "settings.hpp"

#include <glib.h>
#include <glibmm/fileutils.h>
#include <glibmm/keyfile.h>
#include <glibmm/miscutils.h>

namespace lsm {
namespace {

int clamp_int(int v, int lo, int hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

const char* sort_id(SortKey key) {
  switch (key) {
    case SortKey::Name: return "name";
    case SortKey::Pid: return "pid";
    case SortKey::User: return "user";
    case SortKey::Cpu: return "cpu";
    case SortKey::Mem: return "mem";
  }
  return "cpu";
}

SortKey sort_from(const std::string& id) {
  if (id == "name") return SortKey::Name;
  if (id == "pid") return SortKey::Pid;
  if (id == "user") return SortKey::User;
  if (id == "mem") return SortKey::Mem;
  return SortKey::Cpu;
}

}  // namespace

std::string config_directory() {
  return Glib::build_filename(Glib::get_user_config_dir(), "lunduke-system-monitor");
}

std::string settings_path() { return Glib::build_filename(config_directory(), "settings.ini"); }

void Settings::load() {
  const std::string path = settings_path();
  if (!Glib::file_test(path, Glib::FILE_TEST_EXISTS)) return;
  Glib::KeyFile file;
  try {
    if (!file.load_from_file(path)) return;
  } catch (const Glib::Error&) {
    return;
  }
  auto geti = [&](const char* group, const char* key, int fallback) {
    try {
      if (file.has_key(group, key)) return file.get_integer(group, key);
    } catch (const Glib::Error&) {
    }
    return fallback;
  };
  auto getb = [&](const char* group, const char* key, bool fallback) {
    try {
      if (file.has_key(group, key)) return file.get_boolean(group, key);
    } catch (const Glib::Error&) {
    }
    return fallback;
  };
  auto gets = [&](const char* group, const char* key, const std::string& fallback) -> std::string {
    try {
      if (file.has_key(group, key)) return file.get_string(group, key);
    } catch (const Glib::Error&) {
    }
    return fallback;
  };
  width = clamp_int(geti("window", "width", width), 320, 4000);
  height = clamp_int(geti("window", "height", height), 240, 3000);
  page = page_from_id(gets("window", "page", page_id(page)));
  always_on_top = getb("window", "always-on-top", always_on_top);
  compact = getb("window", "compact", compact);
  interval_ms = clamp_int(geti("update", "interval-ms", interval_ms), 200, 30000);
  tree = getb("process", "tree", tree);
  sort = sort_from(gets("process", "sort", sort_id(sort)));
  sort_desc = getb("process", "descending", sort_desc);
  confirm_end = getb("process", "confirm-end", confirm_end);
}

void Settings::save() const {
  g_mkdir_with_parents(config_directory().c_str(), 0700);
  Glib::KeyFile file;
  file.set_integer("window", "width", width);
  file.set_integer("window", "height", height);
  file.set_string("window", "page", page_id(page));
  file.set_boolean("window", "always-on-top", always_on_top);
  file.set_boolean("window", "compact", compact);
  file.set_integer("update", "interval-ms", interval_ms);
  file.set_boolean("process", "tree", tree);
  file.set_string("process", "sort", sort_id(sort));
  file.set_boolean("process", "descending", sort_desc);
  file.set_boolean("process", "confirm-end", confirm_end);
  try {
    file.save_to_file(settings_path());
  } catch (const Glib::Error&) {
  }
}

}  // namespace lsm
