// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "window.hpp"

#include "actions.hpp"
#include "draw.hpp"
#include "format.hpp"
#include "version.hpp"

#include <gdk/gdkkeysyms.h>
#include <glibmm/main.h>
#include <gtkmm/main.h>
#include <gtkmm/aboutdialog.h>
#include <gtkmm/accelgroup.h>
#include <gtkmm/clipboard.h>
#include <gtkmm/editable.h>
#include <gtkmm/filechooserdialog.h>
#include <gtkmm/menu.h>
#include <gtkmm/menuitem.h>
#include <gtkmm/messagedialog.h>
#include <gtkmm/separatormenuitem.h>

#include <gdk/gdk.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>

namespace lsm {
namespace {

constexpr Page kPages[] = {Page::Overview, Page::Cpu, Page::Memory, Page::Network, Page::Processes};

int detail_for(Page page, bool wide) {
  if (page == Page::Processes) return 2;
  if (page == Page::Memory && wide) return 1;
  // The wide status line shows a process and thread count. A compact page
  // does not, so it does not walk /proc.
  if (wide) return 0;
  return -1;
}

gint64 g_timing_origin = 0;
bool g_logged_sample = false;
bool g_logged_delta = false;

void note_shown_sample(const Snapshot& snap) {
  if (!g_timing_origin || snap.mem_total == 0) return;
  const double ms = (g_get_monotonic_time() - g_timing_origin) / 1000.0;
  if (!g_logged_sample) {
    g_logged_sample = true;
    std::cerr << "first_sample_ms=" << ms << "\n";
  }
  if (!g_logged_delta && snap.has_delta) {
    g_logged_delta = true;
    std::cerr << "first_delta_ms=" << ms << "\n";
  }
}

// _NET_WM_DESKTOP is a 32-bit property. GDK returns format-32 items as longs.
bool desktop_is_current(GdkWindow* window) {
  if (!window) return true;
  auto card = [](GdkWindow* win, const char* name, gulong& out) {
    GdkAtom type = GDK_NONE;
    gint format = 0;
    gint n = 0;
    guchar* data = nullptr;
    GdkAtom atom = gdk_atom_intern_static_string(name);
    if (!gdk_property_get(win, atom, GDK_NONE, 0, 16, FALSE, &type, &format, &n, &data)) return false;
    const bool ok = data && n >= 1 && format == 32;
    if (ok) out = reinterpret_cast<gulong*>(data)[0];
    if (data) g_free(data);
    return ok;
  };
  gulong mine = 0;
  if (!card(window, "_NET_WM_DESKTOP", mine)) return true;
  if (mine == 0xFFFFFFFFul) return true;
  GdkWindow* root = gdk_screen_get_root_window(gdk_window_get_screen(window));
  gulong current = 0;
  if (!card(root, "_NET_CURRENT_DESKTOP", current)) return true;
  return mine == current;
}

}  // namespace

TabStrip::TabStrip() {
  set_size_request(-1, 24);
  add_events(Gdk::BUTTON_PRESS_MASK);
}

void TabStrip::set_page(Page page) {
  if (page_ == page) return;
  page_ = page;
  queue_draw();
}

bool TabStrip::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const double W = get_allocated_width();
  paint_bg(cr, W, 24);
  const char* labels[] = {"OVERVIEW", "CPU", "MEMORY", "NETWORK", "PROCESSES"};
  const Rgb colors[] = {theme::green, theme::green, theme::magenta, theme::cyan, theme::amber};
  hits_.clear();
  // Letter-spacing is dropped when the strip is narrower than the labels,
  // so PROCESSES is not clipped at the window's minimum size.
  int letter = 1400;
  int gap = 18;
  Glib::RefPtr<Pango::Layout> layouts[5];
  int widths[5] = {};
  auto measure = [&](int letter_space) {
    for (int i = 0; i < 5; ++i) {
      if (!layouts[i]) {
        layouts[i] = create_pango_layout(labels[i]);
        design_text_resolution(layouts[i]);
        layouts[i]->set_font_description(Pango::FontDescription("DejaVu Sans Bold 8"));
      }
      if (letter_space > 0) {
        Pango::AttrList attrs;
        auto spacing = Pango::Attribute::create_attr_letter_spacing(letter_space);
        attrs.insert(spacing);
        layouts[i]->set_attributes(attrs);
      } else {
        Pango::AttrList none;
        layouts[i]->set_attributes(none);
      }
      int tw = 0;
      int th = 0;
      layouts[i]->get_pixel_size(tw, th);
      widths[i] = tw;
    }
  };
  auto total_width = [&](int letter_space, int gap_px) {
    measure(letter_space);
    double x = 12;
    for (int i = 0; i < 5; ++i) x += widths[i] + gap_px;
    return x;
  };
  while (letter > 0 && total_width(letter, gap) > W - 4) letter -= 200;
  while (gap > 8 && total_width(letter, gap) > W - 4) gap -= 2;
  measure(letter);
  double x = 12;
  for (int i = 0; i < 5; ++i) {
    const bool on = page_ == kPages[i];
    const Rgb color = on ? colors[i] : theme::muted;
    auto layout = layouts[i];
    int tw = widths[i];
    int th = 0;
    (void)th;
    cr->set_source_rgb(color.r, color.g, color.b);
    cr->move_to(x, 5);
    layout->show_in_cairo_context(cr);
    if (on) {
      cr->set_source_rgb(colors[i].r, colors[i].g, colors[i].b);
      cr->set_line_width(2);
      cr->move_to(x, 21.5);
      cr->line_to(x + tw, 21.5);
      cr->stroke();
    }
    hits_.push_back(Hit{kPages[i], x - 6, x + tw + 10});
    x += tw + gap;
  }
  cr->set_source_rgba(theme::muted.r, theme::muted.g, theme::muted.b, 0.25);
  cr->set_line_width(1);
  cr->move_to(0, 23.5);
  cr->line_to(W, 23.5);
  cr->stroke();
  return false;
}

bool TabStrip::on_button_press_event(GdkEventButton* event) {
  if (event->button != 1) return false;
  for (const Hit& hit : hits_) {
    if (event->x >= hit.x0 && event->x <= hit.x1) {
      signal_page.emit(hit.page);
      return true;
    }
  }
  return false;
}

StatusBar::StatusBar() { set_size_request(-1, 18); }

void StatusBar::set_state(const Snapshot* snap, bool expanded, const std::string& notice) {
  snap_ = snap;
  expanded_ = expanded;
  notice_ = notice;
}

bool StatusBar::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const double W = get_allocated_width();
  const double H = get_allocated_height();
  cr->set_source_rgb(0.012, 0.02, 0.035);
  cr->rectangle(0, 0, W, H);
  cr->fill();
  cr->set_source_rgba(theme::muted.r, theme::muted.g, theme::muted.b, 0.28);
  cr->set_line_width(1);
  cr->move_to(0, 0.5);
  cr->line_to(W, 0.5);
  cr->stroke();
  std::string left = "Uptime —";
  if (snap_) {
    if (expanded_) {
      left = "Processes: " + format_count(static_cast<uint64_t>(std::max(0, snap_->process_count))) +
             "    Threads: " + format_count(static_cast<uint64_t>(std::max(0, snap_->thread_count))) +
             "    Uptime: " + format_uptime(snap_->uptime);
    } else {
      left = "Uptime " + format_uptime(snap_->uptime);
    }
  }
  show_text(*this, cr, left, 8, 2, "DejaVu Sans 8", theme::muted, Align::Left, W * 0.72);
  if (!notice_.empty()) {
    show_text(*this, cr, notice_, W - 8, 2, "DejaVu Sans 8", theme::text, Align::Right, W * 0.45);
  }
  return false;
}

MainWindow::MainWindow(Settings settings) : settings_(std::move(settings)), processes_(settings_) {
  accel_ = Gtk::AccelGroup::create();
  add_accel_group(accel_);
  set_default_size(settings_.width, settings_.height);
  set_size_request(360, 280);
  if (settings_.always_on_top) set_keep_above(true);

  build_menu();
  body_.get_style_context()->add_class("lsm-body");
  stack_.set_transition_type(Gtk::STACK_TRANSITION_TYPE_NONE);
  stack_.get_style_context()->add_class("lsm-stack");
  stack_.add(overview_, "overview");
  stack_.add(cpu_, "cpu");
  stack_.add(memory_, "memory");
  stack_.add(network_, "network");
  stack_.add(processes_, "processes");

  root_.pack_start(menubar_, Gtk::PACK_SHRINK);
  body_.pack_start(tabs_, Gtk::PACK_SHRINK);
  body_.pack_start(stack_, Gtk::PACK_EXPAND_WIDGET);
  body_.pack_start(status_, Gtk::PACK_SHRINK);
  root_.pack_start(body_, Gtk::PACK_EXPAND_WIDGET);
  add(root_);

  tabs_.signal_page.connect([this](Page page) { set_page(page, false); });
  processes_.signal_end_task().connect([this] { end_selected(SIGTERM); });
  processes_.signal_prefs().connect([this] { save_process_prefs(); });

  block_menu_ = true;
  if (always_item_) always_item_->set_active(settings_.always_on_top);
  if (compact_item_) compact_item_->set_active(settings_.compact);
  if (confirm_item_) confirm_item_->set_active(settings_.confirm_end);
  block_menu_ = false;

  set_page(settings_.page, false);
  apply_interval(settings_.interval_ms, false);
  signal_window_state_event().connect([this](GdkEventWindowState*) {
    if (hidden_dirty_ && surface_visible()) {
      hidden_dirty_ = false;
      refresh();
    }
    return false;
  });
  sampler_.dispatcher().connect(sigc::mem_fun(*this, &MainWindow::on_sample));
  // Overlap the first read with the rest of startup so numbers are ready
  // when the window appears, instead of starting the walk after map.
  sampler_.start();
}

MainWindow::~MainWindow() {
  closing_ = true;
  if (size_save_.connected()) size_save_.disconnect();
  if (ease_conn_.connected()) ease_conn_.disconnect();
  if (pulse_conn_.connected()) pulse_conn_.disconnect();
  sampler_.stop();
}

void set_timing_origin(gint64 origin) { g_timing_origin = origin; }

void MainWindow::set_self_test(bool enabled) {
  self_test_ = enabled;
  if (!enabled) return;
  signal_map().connect([this] {
    int w = 0;
    int h = 0;
    get_size(w, h);
    std::cout << "size=" << w << "x" << h << "\n";
    std::cout << "page=" << page_id(page_) << "\n";
    std::cout << "self-test ok\n" << std::flush;
    Glib::signal_timeout().connect_once([] { Gtk::Main::quit(); }, 200);
  });
}

void MainWindow::build_menu() {
  auto sep = [](Gtk::Menu* menu) { menu->append(*Gtk::manage(new Gtk::SeparatorMenuItem())); };
  auto item = [](Gtk::Menu* menu, const char* label) {
    auto* entry = Gtk::manage(new Gtk::MenuItem(label, true));
    menu->append(*entry);
    return entry;
  };

  auto* file_menu = Gtk::manage(new Gtk::Menu());
  auto* file = Gtk::manage(new Gtk::MenuItem("_File", true));
  file->set_submenu(*file_menu);
  auto* save = item(file_menu, "_Save Snapshot...");
  save->signal_activate().connect([this] { save_snapshot(); });
  file_menu->append(*Gtk::manage(new Gtk::SeparatorMenuItem()));
  auto* quit = item(file_menu, "_Quit");
  quit->add_accelerator("activate", accel_, GDK_KEY_q, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  quit->signal_activate().connect([this] { close(); });
  menubar_.append(*file);

  auto* edit_menu = Gtk::manage(new Gtk::Menu());
  auto* edit = Gtk::manage(new Gtk::MenuItem("_Edit", true));
  edit->set_submenu(*edit_menu);
  auto* copy = item(edit_menu, "_Copy");
  copy->signal_activate().connect([this] { copy_summary(); });
  menubar_.append(*edit);

  auto* view_menu = Gtk::manage(new Gtk::Menu());
  auto* view = Gtk::manage(new Gtk::MenuItem("_View", true));
  view->set_submenu(*view_menu);
  const char* page_labels[] = {"_Overview", "_CPU", "_Memory", "_Network", "_Processes"};
  const guint page_keys[] = {GDK_KEY_1, GDK_KEY_2, GDK_KEY_3, GDK_KEY_4, GDK_KEY_5};
  for (int i = 0; i < 5; ++i) {
    page_items_[i] = Gtk::manage(new Gtk::RadioMenuItem(page_group_, page_labels[i], true));
    page_items_[i]->add_accelerator("activate", accel_, page_keys[i], Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
    view_menu->append(*page_items_[i]);
    page_items_[i]->signal_activate().connect([this, i] {
      if (block_menu_) return;
      set_page(kPages[i], true);
    });
  }
  sep(view_menu);
  always_item_ = Gtk::manage(new Gtk::CheckMenuItem("_Always on Top", true));
  view_menu->append(*always_item_);
  always_item_->signal_toggled().connect([this] {
    if (block_menu_) return;
    settings_.always_on_top = always_item_->get_active();
    set_keep_above(settings_.always_on_top);
    settings_.save();
  });

  auto* interval = Gtk::manage(new Gtk::MenuItem("Update _Interval", true));
  auto* interval_menu = Gtk::manage(new Gtk::Menu());
  interval->set_submenu(*interval_menu);
  const char* interval_labels[] = {"_0.5 seconds", "_1 second", "_2 seconds", "_5 seconds"};
  for (int i = 0; i < 4; ++i) {
    interval_items_[i] = Gtk::manage(new Gtk::RadioMenuItem(interval_group_, interval_labels[i], true));
    interval_menu->append(*interval_items_[i]);
    const int ms = interval_values_[i];
    interval_items_[i]->signal_activate().connect([this, ms] {
      if (block_menu_) return;
      apply_interval(ms, true);
    });
  }
  view_menu->append(*interval);
  sep(view_menu);
  compact_item_ = Gtk::manage(new Gtk::CheckMenuItem("Compact Mo_de", true));
  compact_item_->add_accelerator("activate", accel_, GDK_KEY_m, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  view_menu->append(*compact_item_);
  compact_item_->signal_toggled().connect([this] {
    if (block_menu_) return;
    settings_.compact = compact_item_->get_active();
    settings_.save();
    refresh();
  });
  pause_item_ = Gtk::manage(new Gtk::CheckMenuItem("Pause _Updates", true));
  pause_item_->add_accelerator("activate", accel_, GDK_KEY_p, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  view_menu->append(*pause_item_);
  pause_item_->signal_toggled().connect([this] {
    if (block_menu_) return;
    paused_ = pause_item_->get_active();
    sampler_.set_paused(paused_);
    if (paused_) {
      if (ease_conn_.connected()) ease_conn_.disconnect();
      if (pulse_conn_.connected()) pulse_conn_.disconnect();
      pulse_ = 0;
    }
    refresh();
  });
  menubar_.append(*view);

  auto* process_menu = Gtk::manage(new Gtk::Menu());
  auto* process = Gtk::manage(new Gtk::MenuItem("_Process", true));
  process->set_submenu(*process_menu);
  // Selection can change between samples (a click, or a filter edit), so
  // re-check it each time the Process menu opens.
  process_menu->signal_map().connect([this] { update_process_actions(); });
  end_item_ = item(process_menu, "End _Task");
  end_item_->signal_activate().connect([this] { end_selected(SIGTERM); });
  kill_item_ = item(process_menu, "_Kill");
  kill_item_->signal_activate().connect([this] { end_selected(SIGKILL); });
  sep(process_menu);
  priority_item_ = Gtk::manage(new Gtk::MenuItem("_Priority", true));
  auto* priority = priority_item_;
  auto* priority_menu = Gtk::manage(new Gtk::Menu());
  priority->set_submenu(*priority_menu);
  const char* nice_labels[] = {"_High", "A_bove Normal", "_Normal", "Be_low Normal", "Lo_w"};
  const int nice_values[] = {-5, -1, 0, 5, 10};
  for (int i = 0; i < 5; ++i) {
    auto* nice = item(priority_menu, nice_labels[i]);
    const int value = nice_values[i];
    nice->signal_activate().connect([this, value] { renice_selected(value); });
  }
  process_menu->append(*priority);
  sep(process_menu);
  confirm_item_ = Gtk::manage(new Gtk::CheckMenuItem("_Confirm End Task", true));
  process_menu->append(*confirm_item_);
  confirm_item_->signal_toggled().connect([this] {
    if (block_menu_) return;
    settings_.confirm_end = confirm_item_->get_active();
    settings_.save();
  });
  menubar_.append(*process);

  auto* window_menu = Gtk::manage(new Gtk::Menu());
  auto* window = Gtk::manage(new Gtk::MenuItem("_Window", true));
  window->set_submenu(*window_menu);
  auto* close_item = item(window_menu, "_Close");
  close_item->add_accelerator("activate", accel_, GDK_KEY_w, Gdk::CONTROL_MASK, Gtk::ACCEL_VISIBLE);
  close_item->signal_activate().connect([this] { close(); });
  menubar_.append(*window);

  auto* help_menu = Gtk::manage(new Gtk::Menu());
  auto* help = Gtk::manage(new Gtk::MenuItem("_Help", true));
  help->set_submenu(*help_menu);
  auto* about = item(help_menu, "_About");
  about->signal_activate().connect([this] { show_about(); });
  menubar_.append(*help);
  update_process_actions();
}

void MainWindow::update_process_actions() {
  // End Task, Kill, and Priority only act on a process the user can see.
  // Off the Processes page the old selection is hidden, so disarm them.
  const bool armed = page_ == Page::Processes && processes_.selected() != nullptr;
  if (end_item_) end_item_->set_sensitive(armed);
  if (kill_item_) kill_item_->set_sensitive(armed);
  if (priority_item_) priority_item_->set_sensitive(armed);
}

void MainWindow::set_page(Page page, bool from_menu) {
  if (page != page_) drop_page_chrome(page_);
  page_ = page;
  settings_.page = page;
  tabs_.set_page(page);
  set_title(page_title(page));
  if (!from_menu) {
    block_menu_ = true;
    const int index = static_cast<int>(page);
    if (index >= 0 && index < 5 && page_items_[index]) page_items_[index]->set_active(true);
    block_menu_ = false;
  }
  // Sample before the page is shown, so it does not paint the previous
  // page's lighter records.
  refresh();
  // The child has to be shown before the stack will display it. show_all()
  // runs after construction, so on_map() applies this again.
  if (Gtk::Widget* child = stack_.get_child_by_name(page_id(page))) {
    child->show();
    stack_.set_visible_child(*child);
  }
  update_process_actions();
  if (!closing_) settings_.save();
}

void MainWindow::apply_interval(int ms, bool from_menu) {
  if (ms < 200) ms = 200;
  if (ms > 30000) ms = 30000;
  settings_.interval_ms = ms;
  sampler_.set_interval_ms(ms);
  if (!from_menu) {
    block_menu_ = true;
    for (int i = 0; i < 4; ++i) {
      if (interval_values_[i] == ms && interval_items_[i]) interval_items_[i]->set_active(true);
    }
    block_menu_ = false;
  }
  if (!closing_) settings_.save();
}

bool MainWindow::expanded() const {
  if (settings_.compact) return false;
  int w = 0;
  int h = 0;
  get_size(w, h);
  if (w < 2) w = settings_.width;
  return w >= 700;
}

void MainWindow::push_history() {
  if (!snap_.has_delta) return;
  double used_frac = 0;
  double plus_frac = 0;
  if (snap_.mem_total > 0) {
    const double total = static_cast<double>(snap_.mem_total);
    double used = snap_.mem_available <= snap_.mem_total
                      ? static_cast<double>(snap_.mem_total - snap_.mem_available)
                      : 0;
    double plus = snap_.mem_free <= snap_.mem_total ? static_cast<double>(snap_.mem_total - snap_.mem_free) : 0;
    used_frac = std::clamp(used / total, 0.0, 1.0);
    plus_frac = std::clamp(plus / total, 0.0, 1.0);
    if (plus_frac < used_frac) plus_frac = used_frac;
  }
  hist_.push(std::clamp(snap_.cpu_busy / 100.0, 0.0, 1.0), std::clamp(snap_.cpu_kernel / 100.0, 0.0, 1.0),
             used_frac, plus_frac, std::max(0.0, snap_.rx_bps), std::max(0.0, snap_.tx_bps));
}

void MainWindow::apply_detail() {
  const int want = detail_for(page_, expanded());
  if (sampler_.set_detail(want)) ingest(sampler_.latest(), false);
}

void MainWindow::ingest(Snapshot snap, bool draw) {
  if (closing_ || paused_) return;
  if (snap.when == snap_.when && snap.process_detail == snap_.process_detail) return;
  snap_ = std::move(snap);
  push_history();
  if (!draw) return;
  if (!surface_visible()) {
    hidden_dirty_ = true;
    return;
  }
  hidden_dirty_ = false;
  if (page_ == Page::Processes && snap_.processes_detailed) processes_.note_processes(&snap_);
  sync_pulse();
  if (page_ == Page::Cpu && cpu_.ease_cores()) kick_ease();
  refresh();
}

void MainWindow::drop_page_chrome(Page page) {
  switch (page) {
    case Page::Overview: overview_.drop_chrome(); break;
    case Page::Cpu: cpu_.drop_chrome(); break;
    case Page::Memory: memory_.drop_chrome(); break;
    case Page::Network: network_.drop_chrome(); break;
    case Page::Processes: break;
  }
}

bool MainWindow::surface_visible() const {
  if (!get_mapped()) return false;
  auto window = get_window();
  if (!window || !window->is_viewable()) return false;
  const auto state = window->get_state();
  if ((state & Gdk::WINDOW_STATE_ICONIFIED) || (state & Gdk::WINDOW_STATE_WITHDRAWN)) return false;
  return desktop_is_current(const_cast<GdkWindow*>(window->gobj()));
}

void MainWindow::refresh() {
  const bool wide = expanded();
  expanded_ = wide;
  apply_detail();
  overview_.set_data(&snap_, &hist_, wide, pulse_);
  cpu_.set_data(&snap_, &hist_, wide, pulse_);
  memory_.set_data(&snap_, &hist_, wide, pulse_);
  network_.set_data(&snap_, &hist_, wide, pulse_);
  if (page_ == Page::Processes) {
    if (snap_.processes_detailed) processes_.set_snapshot(&snap_, wide);
    else processes_.clear_for_sample();
  } else {
    processes_.set_expanded(wide);
  }
  switch (page_) {
    case Page::Overview: overview_.queue_draw(); break;
    case Page::Cpu: cpu_.queue_draw(); break;
    case Page::Memory: memory_.queue_draw(); break;
    case Page::Network: network_.queue_draw(); break;
    case Page::Processes: break;
  }
  std::string notice = notice_;
  if (!notice.empty() && g_get_monotonic_time() > notice_until_) notice.clear();
  if (paused_ && notice.empty()) notice = "paused";
  status_.set_state(&snap_, wide, notice);
  status_.queue_draw();
  note_shown_sample(snap_);
  update_process_actions();
}

void MainWindow::kick_ease() {
  if (ease_conn_.connected() || paused_ || closing_) return;
  ease_conn_ = Glib::signal_timeout().connect(
      [this] {
        if (closing_ || paused_) return false;
        const bool cores = cpu_.ease_cores();
        if (cores) cpu_.queue_draw();
        return cores;
      },
      50);
}

void MainWindow::sync_pulse() {
  const bool mem_hot = snap_.mem_total > 0 && snap_.mem_available <= snap_.mem_total &&
                       (snap_.mem_total - snap_.mem_available) * 10 >= snap_.mem_total * 9;
  const bool hot = snap_.cpu_busy >= 90.0 || mem_hot;
  if (!hot || paused_) {
    if (pulse_conn_.connected()) pulse_conn_.disconnect();
    pulse_ = 0;
    return;
  }
  if (pulse_conn_.connected()) return;
  pulse_conn_ = Glib::signal_timeout().connect(
      [this] {
        if (closing_ || paused_) return false;
        pulse_phase_ += 0.45;
        pulse_ = 0.5 + 0.5 * std::sin(pulse_phase_);
        refresh();
        const bool mem_still = snap_.mem_total > 0 && snap_.mem_available <= snap_.mem_total &&
                               (snap_.mem_total - snap_.mem_available) * 10 >= snap_.mem_total * 9;
        return snap_.cpu_busy >= 90.0 || mem_still;
      },
      90);
}

void MainWindow::on_sample() {
  if (closing_ || paused_) return;
  // History is recorded even while the window is minimized. The draw is not.
  ingest(sampler_.latest(), true);
}

void MainWindow::save_snapshot() {
  Gtk::FileChooserDialog dialog(*this, "Save snapshot", Gtk::FILE_CHOOSER_ACTION_SAVE);
  dialog.set_transient_for(*this);
  dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
  dialog.add_button("_Save", Gtk::RESPONSE_ACCEPT);
  dialog.set_current_name("system-monitor.txt");
  dialog.set_do_overwrite_confirmation(true);
  // The chooser's natural size is about 1096x822, which pushes Cancel and
  // Save below a 1280x800 screen. Open smaller, and smaller still when the
  // usable screen area cannot fit that.
  int snap_w = 760;
  int snap_h = 540;
  if (GdkDisplay* display = gdk_display_get_default()) {
    GdkMonitor* monitor = nullptr;
    if (Glib::RefPtr<Gdk::Window> win = get_window()) {
      monitor = gdk_display_get_monitor_at_window(display, win->gobj());
    }
    if (!monitor) monitor = gdk_display_get_primary_monitor(display);
    if (!monitor && gdk_display_get_n_monitors(display) > 0) monitor = gdk_display_get_monitor(display, 0);
    if (monitor) {
      GdkRectangle area{};
      gdk_monitor_get_workarea(monitor, &area);
      if (area.width > 0) snap_w = std::min(snap_w, std::max(400, area.width - 80));
      // Leave room for the title bar and a margin above and below.
      if (area.height > 0) snap_h = std::min(snap_h, std::max(300, area.height - 120));
    }
  }
  dialog.set_default_size(snap_w, snap_h);
  // Cap the chooser at that size. Typing a path or confirming an overwrite
  // makes GTK lay the chooser out again at its remembered size, which can
  // be taller than the screen.
  Gdk::Geometry snap_limits;
  snap_limits.max_width = snap_w;
  snap_limits.max_height = snap_h;
  dialog.set_geometry_hints(dialog, snap_limits, Gdk::HINT_MAX_SIZE);
  // GTK remembers the last file chooser size in GSettings
  // (org.gtk.Settings.FileChooser window-size) and applies it when the
  // dialog is mapped, which overrides the default size. A remembered size
  // taller than the screen also makes the window manager maximize the
  // dialog. Resize it on the first map, and once more when idle right
  // after mapping, unmaximizing it if the window manager did that.
  auto fit_snapshot_dialog = [&dialog, snap_w, snap_h] {
    if (dialog.is_maximized()) dialog.unmaximize();
    dialog.resize(snap_w, snap_h);
  };
  // The idle callback refers to the stack-allocated dialog. Cancel it when
  // the modal loop ends, including when the user closes the dialog before
  // the main loop becomes idle. The destructor also covers exceptions.
  struct SnapshotIdle {
    sigc::connection connection;
    sigc::connection map_connection;
    bool closed = false;

    SnapshotIdle() = default;
    SnapshotIdle(const SnapshotIdle&) = delete;
    SnapshotIdle& operator=(const SnapshotIdle&) = delete;
    ~SnapshotIdle() { close(); }

    void close() {
      closed = true;
      if (map_connection.connected()) map_connection.disconnect();
      if (connection.connected()) connection.disconnect();
    }
  } resize_idle;

  resize_idle.map_connection = dialog.signal_map().connect(
      [&dialog, &resize_idle, fit_snapshot_dialog, sized = false]() mutable {
        if (sized || resize_idle.closed) return;
        sized = true;
        fit_snapshot_dialog();
        resize_idle.connection = Glib::signal_idle().connect([&dialog, fit_snapshot_dialog] {
          if (dialog.get_mapped()) fit_snapshot_dialog();
          return false;
        });
      },
      false);
  const int response = dialog.run();
  resize_idle.close();
  if (response != Gtk::RESPONSE_ACCEPT) return;
  std::ofstream out(dialog.get_filename());
  if (!out) {
    notify("Could not save the snapshot");
    return;
  }
  const Proc* selected = page_ == Page::Processes ? processes_.selected() : nullptr;
  out << summary_text(snap_, page_, selected);
  notify("Saved snapshot");
}

void MainWindow::copy_summary() {
  const Proc* selected = page_ == Page::Processes ? processes_.selected() : nullptr;
  Gtk::Clipboard::get()->set_text(summary_text(snap_, page_, selected));
  notify("Copied");
}

void MainWindow::end_selected(int sig) {
  if (page_ != Page::Processes) return;
  const Proc* proc = processes_.selected();
  if (!proc) {
    notify("Select a process first");
    return;
  }
  const int pid = proc->pid;
  const uint64_t start = proc->start;
  const std::string name = proc->name;
  if (settings_.confirm_end || sig == SIGKILL) {
    const bool kill = sig == SIGKILL;
    Gtk::MessageDialog dialog(*this, (kill ? "Kill " : "End ") + name + "?", false, Gtk::MESSAGE_QUESTION,
                              Gtk::BUTTONS_NONE, true);
    dialog.set_secondary_text("PID " + std::to_string(pid) +
                              (kill ? " will be killed." : " will be asked to quit."));
    dialog.add_button("_Cancel", Gtk::RESPONSE_CANCEL);
    dialog.add_button(kill ? "_Kill" : "_End Task", Gtk::RESPONSE_OK);
    if (dialog.run() != Gtk::RESPONSE_OK) return;
  }
  const ActionResult result = signal_process(pid, sig, start);
  notify(result.message.empty() ? "Could not signal that process" : result.message);
}

void MainWindow::renice_selected(int nice_value) {
  if (page_ != Page::Processes) return;
  const Proc* proc = processes_.selected();
  if (!proc) {
    notify("Select a process first");
    return;
  }
  const int pid = proc->pid;
  const uint64_t start = proc->start;
  const ActionResult result = renice_process(pid, nice_value, start);
  notify(result.message.empty() ? "Could not change priority" : result.message);
}

void MainWindow::save_process_prefs() {
  settings_.tree = processes_.tree();
  settings_.sort = processes_.sort_key();
  settings_.sort_desc = processes_.sort_desc();
  if (!closing_) settings_.save();
}

void MainWindow::show_about() {
  Gtk::AboutDialog dialog;
  dialog.set_transient_for(*this);
  dialog.set_program_name(LSM_APP_NAME);
  dialog.set_version(LSM_VERSION);
  dialog.set_comments(
      "A small system monitor for LCOS. It reads /proc and /sys directly. "
      "There is no systemd and no network access.");
  dialog.set_copyright("Copyright © 2026 Lunduke Journal");
  dialog.set_authors({"Lunduke Journal <bryan@lunduke.com>"});
  dialog.set_license_type(Gtk::LICENSE_GPL_3_0);
  dialog.set_website("https://github.com/BryanLunduke/LundukeSystemMonitor");
  dialog.set_website_label("github.com/BryanLunduke/LundukeSystemMonitor");
  dialog.set_logo_icon_name(LSM_APP_ID);
  dialog.run();
}

void MainWindow::notify(const std::string& text) {
  notice_ = text;
  notice_until_ = g_get_monotonic_time() + 4 * 1000000;
  status_.queue_draw();
  refresh();
}

bool MainWindow::on_delete_event(GdkEventAny* event) {
  (void)event;
  closing_ = true;
  if (size_save_.connected()) size_save_.disconnect();
  if (ease_conn_.connected()) ease_conn_.disconnect();
  if (pulse_conn_.connected()) pulse_conn_.disconnect();
  settings_.save();
  sampler_.stop();
  return false;
}

bool MainWindow::on_configure_event(GdkEventConfigure* event) {
  const bool handled = Gtk::Window::on_configure_event(event);
  if (event->width > 0 && event->height > 0 &&
      (event->width != settings_.width || event->height != settings_.height)) {
    settings_.width = event->width;
    settings_.height = event->height;
    if (size_save_.connected()) size_save_.disconnect();
    size_save_ = Glib::signal_timeout().connect(
        [this] {
          if (!closing_) settings_.save();
          return false;
        },
        400);
  }
  return handled;
}

bool MainWindow::on_key_press_event(GdkEventKey* event) {
  const bool ctrl = (event->state & GDK_CONTROL_MASK) != 0;
  if (ctrl && (event->keyval == GDK_KEY_c || event->keyval == GDK_KEY_C)) {
    if (!dynamic_cast<Gtk::Editable*>(get_focus())) {
      copy_summary();
      return true;
    }
  }
  if (ctrl && (event->keyval == GDK_KEY_f || event->keyval == GDK_KEY_F) && page_ == Page::Processes) {
    processes_.focus_filter();
    return true;
  }
  return Gtk::Window::on_key_press_event(event);
}

void MainWindow::on_map() {
  Gtk::Window::on_map();
  if (Gtk::Widget* child = stack_.get_child_by_name(page_id(page_))) {
    child->show();
    stack_.set_visible_child(*child);
  }
  if (hidden_dirty_ && surface_visible()) {
    hidden_dirty_ = false;
    refresh();
  }
}

void MainWindow::on_size_allocate(Gtk::Allocation& allocation) {
  Gtk::Window::on_size_allocate(allocation);
  if (closing_) return;
  const bool wide = expanded();
  if (wide != expanded_) refresh();
}

}  // namespace lsm
