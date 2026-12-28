// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#pragma once

#include "model.hpp"
#include "page_processes.hpp"
#include "pages.hpp"
#include "sampler.hpp"
#include "settings.hpp"

#include <gtkmm/box.h>
#include <gtkmm/checkmenuitem.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/menubar.h>
#include <gtkmm/menuitem.h>
#include <gtkmm/radiomenuitem.h>
#include <gtkmm/stack.h>
#include <gtkmm/window.h>

#include <vector>

namespace lsm {

class TabStrip : public Gtk::DrawingArea {
 public:
  TabStrip();
  void set_page(Page page);
  sigc::signal<void, Page> signal_page;

 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
  bool on_button_press_event(GdkEventButton* event) override;

 private:
  Page page_ = Page::Overview;
  struct Hit {
    Page page;
    double x0;
    double x1;
  };
  std::vector<Hit> hits_;
};

class StatusBar : public Gtk::DrawingArea {
 public:
  StatusBar();
  void set_state(const Snapshot* snap, bool expanded, const std::string& notice);

 protected:
  bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;

 private:
  const Snapshot* snap_ = nullptr;
  bool expanded_ = false;
  std::string notice_;
};

class MainWindow : public Gtk::Window {
 public:
  explicit MainWindow(Settings settings);
  ~MainWindow() override;

  void set_self_test(bool enabled);

 private:
  void build_menu();
  void set_page(Page page, bool from_menu);
  void apply_interval(int ms, bool from_menu);
  void refresh();
  bool expanded() const;
  void push_history();
  void on_sample();
  void copy_summary();
  void save_snapshot();
  void end_selected(int sig);
  void renice_selected(int nice_value);
  void update_process_actions();
  void save_process_prefs();
  void show_about();
  void notify(const std::string& text);
  void kick_ease();
  void sync_pulse();
  void apply_detail();
  void ingest(Snapshot snap, bool draw);
  void drop_page_chrome(Page page);
  bool surface_visible() const;

  bool on_delete_event(GdkEventAny* event) override;
  bool on_configure_event(GdkEventConfigure* event) override;
  bool on_key_press_event(GdkEventKey* event) override;
  void on_size_allocate(Gtk::Allocation& allocation) override;
  void on_map() override;

  Settings settings_;
  Sampler sampler_;
  Snapshot snap_;
  History hist_;
  Page page_ = Page::Overview;
  bool expanded_ = false;
  bool closing_ = false;
  bool paused_ = false;
  bool block_menu_ = false;
  bool self_test_ = false;
  bool hidden_dirty_ = false;
  double pulse_ = 0;
  double pulse_phase_ = 0;
  std::string notice_;
  gint64 notice_until_ = 0;
  sigc::connection size_save_;
  sigc::connection ease_conn_;
  sigc::connection pulse_conn_;

  Glib::RefPtr<Gtk::AccelGroup> accel_;
  Gtk::RadioMenuItem::Group page_group_;
  Gtk::RadioMenuItem::Group interval_group_;
  Gtk::RadioMenuItem* page_items_[5] = {};
  Gtk::RadioMenuItem* interval_items_[4] = {};
  Gtk::CheckMenuItem* always_item_ = nullptr;
  Gtk::CheckMenuItem* compact_item_ = nullptr;
  Gtk::CheckMenuItem* confirm_item_ = nullptr;
  Gtk::CheckMenuItem* pause_item_ = nullptr;
  Gtk::MenuItem* end_item_ = nullptr;
  Gtk::MenuItem* kill_item_ = nullptr;
  Gtk::MenuItem* priority_item_ = nullptr;
  int interval_values_[4] = {500, 1000, 2000, 5000};

  Gtk::Box root_{Gtk::ORIENTATION_VERTICAL, 0};
  Gtk::Box body_{Gtk::ORIENTATION_VERTICAL, 0};
  Gtk::MenuBar menubar_;
  TabStrip tabs_;
  Gtk::Stack stack_;
  OverviewPage overview_;
  CpuPage cpu_;
  MemoryPage memory_;
  NetworkPage network_;
  ProcessPage processes_;
  StatusBar status_;
};

// --startup-timing prints first_sample_ms and first_delta_ms from this origin.
void set_timing_origin(gint64 origin);

}  // namespace lsm
