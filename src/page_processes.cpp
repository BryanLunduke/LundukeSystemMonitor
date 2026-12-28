// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 LCOS <lcos@lunduke.com>

#include "page_processes.hpp"

#include "draw.hpp"
#include "format.hpp"
#include "parse.hpp"

#include <gdk/gdkkeysyms.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/drawingarea.h>
#include <gtkmm/entry.h>
#include <gtkmm/label.h>
#include <gtkmm/scrolledwindow.h>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace lsm {
namespace {

constexpr int kRowH = 20;
constexpr int kHeadH = 22;

struct Columns {
  double x_pid = 0, w_pid = 0;
  double x_user = 0, w_user = 0;
  double x_cmd = 0, w_cmd = 0;
  double x_cpu = 0, w_cpu = 0;
  double x_mem = 0, w_mem = 0;
  double x_net = 0, w_net = 0;
  bool expanded = false;
};

Columns make_columns(double width, bool expanded) {
  Columns c;
  c.expanded = expanded;
  const double left = 8;
  const double right = 8;
  const double gap = 8;
  if (expanded) {
    c.w_pid = 52;
    c.w_user = 78;
    c.w_cpu = 96;
    c.w_mem = 78;
    c.w_net = 72;
  } else {
    c.w_cpu = 72;
    c.w_mem = 74;
  }
  int gaps = 2;
  if (expanded) gaps = 5;
  const double fixed = c.w_pid + c.w_user + c.w_cpu + c.w_mem + c.w_net;
  c.w_cmd = width - left - right - fixed - gap * gaps;
  if (c.w_cmd < 36) c.w_cmd = 36;
  double x = left;
  auto place = [&](double& ox, double w) {
    ox = x;
    if (w > 0) x += w + gap;
  };
  if (expanded) {
    place(c.x_pid, c.w_pid);
    place(c.x_user, c.w_user);
  }
  place(c.x_cmd, c.w_cmd);
  place(c.x_cpu, c.w_cpu);
  place(c.x_mem, c.w_mem);
  if (expanded) place(c.x_net, c.w_net);
  return c;
}

bool printable_text(const GdkEventKey* event) {
  if (event->string == nullptr || event->string[0] == '\0') return false;
  const gunichar ch = gdk_keyval_to_unicode(event->keyval);
  if (ch != 0 && !g_unichar_isprint(ch)) return false;
  if (!g_utf8_validate(event->string, -1, nullptr)) return false;
  for (const char* p = event->string; *p != '\0'; p = g_utf8_next_char(p)) {
    if (!g_unichar_isprint(g_utf8_get_char(p))) return false;
  }
  return true;
}

// Dead keys sit in three blocks in the X keysym list, with other keysyms
// between them. A range check keeps the compose sequence out of the filter
// text until the entry's input method turns it into a character.
bool dead_key(guint keyval) {
  return keyval == GDK_KEY_Multi_key ||
         (keyval >= GDK_KEY_dead_grave && keyval <= GDK_KEY_dead_currency) ||
         (keyval >= GDK_KEY_dead_a && keyval <= GDK_KEY_dead_greek) ||
         (keyval >= GDK_KEY_dead_lowline && keyval <= GDK_KEY_dead_longsolidusoverlay);
}

}  // namespace

struct ProcessPage::Impl {
  class Header : public Gtk::DrawingArea {
   public:
    explicit Header(Impl* host) : host_(host) {
      set_size_request(-1, kHeadH);
      add_events(Gdk::BUTTON_PRESS_MASK);
    }
    bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
    bool on_button_press_event(GdkEventButton* event) override;

   private:
    Impl* host_ = nullptr;
  };

  class List : public Gtk::DrawingArea {
   public:
    explicit List(Impl* host) : host_(host) {
      add_events(Gdk::BUTTON_PRESS_MASK | Gdk::KEY_PRESS_MASK);
      set_can_focus(true);
    }
    bool on_draw(const Cairo::RefPtr<Cairo::Context>& cr) override;
    bool on_button_press_event(GdkEventButton* event) override;
    bool on_key_press_event(GdkEventKey* event) override;

   private:
    Impl* host_ = nullptr;
  };

  Impl(ProcessPage& page, const Settings& settings);
  void build();
  void rebuild();
  void note_processes(const Snapshot* snap);
  bool is_fresh(int pid) const;
  void style_mode();
  void update_footer();
  void move_sel(int index);
  int selected_index() const;
  bool selected_visible() const;
  const Proc* selected_proc() const;
  void ensure_visible(int index);
  SortKey column_at(double x) const;

  ProcessPage& page_;
  Header header_;
  List list_;
  Gtk::Box box_{Gtk::ORIENTATION_VERTICAL, 0};
  Gtk::Box toolbar_{Gtk::ORIENTATION_HORIZONTAL, 6};
  Gtk::Box footer_{Gtk::ORIENTATION_HORIZONTAL, 8};
  Gtk::Entry filter_;
  Gtk::Button tree_btn_{"TREE"};
  Gtk::Button flat_btn_{"FLAT"};
  Gtk::ScrolledWindow scroll_;
  Gtk::Label selected_name_;
  Gtk::Label selected_stats_;
  Gtk::Button end_btn_{"END TASK"};
  Glib::RefPtr<Gtk::Adjustment> adj_;

  const Snapshot* snap_ = nullptr;
  bool expanded_ = false;
  bool tree_ = true;
  bool desc_ = true;
  bool dirty_ = true;
  SortKey sort_ = SortKey::Cpu;
  int selected_pid_ = 0;
  uint64_t selected_start_ = 0;
  std::unordered_set<int> seen_pids_;
  std::unordered_map<int, int> fresh_;
  bool saw_processes_ = false;
  std::vector<std::pair<int, int>> struct_ids_;
  std::vector<long long> struct_ranks_;
  std::string struct_filter_;
  bool struct_tree_ = false;
  SortKey struct_sort_ = SortKey::Cpu;
  bool struct_desc_ = true;
  std::string filter_text_;
  std::vector<FlatProc> rows_;

  sigc::signal<void> end_signal_;
  sigc::signal<void, int> renice_signal_;
  sigc::signal<void> prefs_signal_;
};

ProcessPage::Impl::Impl(ProcessPage& page, const Settings& settings)
    : page_(page), header_(this), list_(this) {
  tree_ = settings.tree;
  sort_ = settings.sort;
  desc_ = settings.sort_desc;
  build();
}

void ProcessPage::Impl::build() {
  page_.set_hexpand(true);
  page_.set_vexpand(true);
  page_.get_style_context()->add_class("lsm-page");
  box_.set_hexpand(true);
  box_.set_vexpand(true);

  filter_.set_placeholder_text("filter...");
  filter_.set_hexpand(true);
  filter_.get_style_context()->add_class("lsm-filter");
  tree_btn_.set_relief(Gtk::RELIEF_NONE);
  flat_btn_.set_relief(Gtk::RELIEF_NONE);
  tree_btn_.get_style_context()->add_class("lsm-mode");
  flat_btn_.get_style_context()->add_class("lsm-mode");
  end_btn_.set_relief(Gtk::RELIEF_NONE);
  end_btn_.set_can_default(false);
  end_btn_.get_style_context()->add_class("lsm-end");
  // The name ellipsizes. The stats do not, so the thread count stays visible
  // at 480 wide instead of being cut down to a dash.
  selected_name_.set_halign(Gtk::ALIGN_START);
  selected_name_.set_hexpand(true);
  selected_name_.set_ellipsize(Pango::ELLIPSIZE_END);
  selected_name_.get_style_context()->add_class("lsm-sel");
  selected_stats_.set_halign(Gtk::ALIGN_END);
  selected_stats_.set_ellipsize(Pango::ELLIPSIZE_NONE);
  selected_stats_.get_style_context()->add_class("lsm-sel");

  toolbar_.set_margin_top(6);
  toolbar_.set_margin_bottom(4);
  toolbar_.set_margin_start(6);
  toolbar_.set_margin_end(6);
  toolbar_.pack_start(filter_, Gtk::PACK_EXPAND_WIDGET);
  toolbar_.pack_start(tree_btn_, Gtk::PACK_SHRINK);
  toolbar_.pack_start(flat_btn_, Gtk::PACK_SHRINK);

  scroll_.set_policy(Gtk::POLICY_NEVER, Gtk::POLICY_AUTOMATIC);
  scroll_.set_overlay_scrolling(false);
  scroll_.set_shadow_type(Gtk::SHADOW_NONE);
  scroll_.set_vexpand(true);
  scroll_.get_style_context()->add_class("lsm-scroll");
  scroll_.add(list_);
  adj_ = scroll_.get_vadjustment();

  footer_.set_margin_top(4);
  footer_.set_margin_bottom(6);
  footer_.set_margin_start(8);
  footer_.set_margin_end(8);
  footer_.pack_start(selected_name_, Gtk::PACK_EXPAND_WIDGET);
  footer_.pack_start(selected_stats_, Gtk::PACK_SHRINK);
  footer_.pack_start(end_btn_, Gtk::PACK_SHRINK);

  box_.pack_start(toolbar_, Gtk::PACK_SHRINK);
  box_.pack_start(header_, Gtk::PACK_SHRINK);
  box_.pack_start(scroll_, Gtk::PACK_EXPAND_WIDGET);
  box_.pack_start(footer_, Gtk::PACK_SHRINK);
  page_.add(box_);

  filter_.signal_changed().connect([this] {
    filter_text_ = filter_.get_text();
    rebuild();
  });
  filter_.signal_key_press_event().connect([this](GdkEventKey* event) {
    if (event->keyval != GDK_KEY_Escape) return false;
    filter_.set_text("");
    list_.grab_focus();
    return true;
  });
  tree_btn_.signal_clicked().connect([this] {
    tree_ = expanded_ ? true : !tree_;
    style_mode();
    rebuild();
    prefs_signal_.emit();
  });
  flat_btn_.signal_clicked().connect([this] {
    tree_ = false;
    style_mode();
    rebuild();
    prefs_signal_.emit();
  });
  end_btn_.signal_clicked().connect([this] { end_signal_.emit(); });
  adj_->signal_value_changed().connect([this] { list_.queue_draw(); });
  style_mode();
  update_footer();
}

void ProcessPage::Impl::style_mode() {
  auto mark = [](Gtk::Button& button, bool on) {
    if (on) button.get_style_context()->add_class("active");
    else button.get_style_context()->remove_class("active");
  };
  mark(tree_btn_, tree_);
  mark(flat_btn_, !tree_);
  flat_btn_.set_visible(expanded_);
}

const Proc* ProcessPage::Impl::selected_proc() const {
  if (!snap_ || selected_pid_ <= 0) return nullptr;
  for (const Proc& proc : snap_->procs) {
    if (proc.pid == selected_pid_) return &proc;
  }
  return nullptr;
}

int ProcessPage::Impl::selected_index() const {
  for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
    const Proc& proc = snap_->procs[static_cast<std::size_t>(rows_[static_cast<std::size_t>(i)].index)];
    if (proc.pid == selected_pid_) return i;
  }
  return -1;
}

bool ProcessPage::Impl::selected_visible() const {
  return selected_index() >= 0;
}

void ProcessPage::Impl::note_processes(const Snapshot* snap) {
  if (!snap) return;
  std::unordered_set<int> now;
  now.reserve(snap->procs.size());
  for (const Proc& proc : snap->procs) now.insert(proc.pid);
  if (saw_processes_) {
    for (auto it = fresh_.begin(); it != fresh_.end();) {
      if (!now.count(it->first) || --(it->second) <= 0) it = fresh_.erase(it);
      else ++it;
    }
    for (int pid : now) {
      if (!seen_pids_.count(pid)) fresh_[pid] = 3;
    }
  }
  seen_pids_ = std::move(now);
  saw_processes_ = true;
}

bool ProcessPage::Impl::is_fresh(int pid) const {
  return fresh_.find(pid) != fresh_.end();
}

void ProcessPage::Impl::update_footer() {
  if (const Proc* proc = selected_proc()) {
    selected_start_ = proc->start;
    selected_name_.set_text(proc->name);
    selected_stats_.set_text("PID " + std::to_string(proc->pid) + "  ·  " + std::string(1, proc->state) +
                             "  ·  nice " + std::to_string(proc->nice) + "  ·  " +
                             std::to_string(proc->threads) + " thr");
    end_btn_.set_sensitive(true);
  } else {
    selected_name_.set_text("No process selected");
    selected_start_ = 0;
    selected_stats_.set_text("");
    end_btn_.set_sensitive(false);
  }
}

void ProcessPage::Impl::ensure_visible(int index) {
  if (!adj_ || index < 0) return;
  const double y = index * kRowH;
  const double top = adj_->get_value();
  const double page = adj_->get_page_size();
  if (y < top) adj_->set_value(y);
  else if (y + kRowH > top + page) adj_->set_value(std::max(0.0, y + kRowH - page));
}

void ProcessPage::Impl::move_sel(int index) {
  if (rows_.empty() || !snap_) {
    selected_pid_ = 0;
    update_footer();
    list_.queue_draw();
    return;
  }
  if (index < 0) index = 0;
  if (index >= static_cast<int>(rows_.size())) index = static_cast<int>(rows_.size()) - 1;
  const FlatProc& row = rows_[static_cast<std::size_t>(index)];
  selected_pid_ = snap_->procs[static_cast<std::size_t>(row.index)].pid;
  ensure_visible(index);
  update_footer();
  list_.queue_draw();
}

void ProcessPage::Impl::rebuild() {
  dirty_ = false;
  std::vector<std::pair<int, int>> ids;
  if (snap_) {
    ids.reserve(snap_->procs.size());
    for (const Proc& proc : snap_->procs) ids.emplace_back(proc.pid, proc.ppid);
  }
  // Live numbers are read from the snapshot. Rebuild the tree only when the
  // process set or the sort order changes, so an idle list does not allocate
  // a new row prefix every second.
  std::vector<long long> ranks;
  if (snap_ && (sort_ == SortKey::Cpu || sort_ == SortKey::Mem)) {
    ranks.reserve(snap_->procs.size());
    for (const Proc& proc : snap_->procs) {
      if (sort_ == SortKey::Cpu) ranks.push_back(std::llround(proc.cpu * 1000.0));
      else ranks.push_back(proc.rss_bytes);
    }
  }
  // A reused PID is a different process. Drop the highlight before it can
  // be used for End Task under the old identity.
  bool identity_changed = false;
  if (selected_pid_ > 0 && snap_ && selected_start_ > 0) {
    for (const Proc& proc : snap_->procs) {
      if (proc.pid != selected_pid_) continue;
      if (proc.start > 0 && proc.start != selected_start_) {
        selected_pid_ = 0;
        selected_start_ = 0;
        identity_changed = true;
      }
      break;
    }
  }
  const bool structure = ids == struct_ids_ && ranks == struct_ranks_ && filter_text_ == struct_filter_ &&
                         tree_ == struct_tree_ && sort_ == struct_sort_ && desc_ == struct_desc_;
  if (structure && !rows_.empty() && !identity_changed) {
    update_footer();
    list_.queue_draw();
    return;
  }
  struct_ids_ = std::move(ids);
  struct_ranks_ = std::move(ranks);
  struct_filter_ = filter_text_;
  struct_tree_ = tree_;
  struct_sort_ = sort_;
  struct_desc_ = desc_;
  rows_.clear();
  if (snap_) rows_ = flatten_processes(snap_->procs, filter_text_, sort_, desc_, tree_);
  // The highlight has to be a row the list is actually showing. A process
  // that the filter hid, or that exited, must not stay armed for End Task.
  // A reused PID was cleared above. Do not arm the new process in its place.
  if (!selected_visible()) selected_pid_ = 0;
  if (!identity_changed && selected_pid_ == 0 && snap_ && !rows_.empty()) {
    selected_pid_ = snap_->procs[static_cast<std::size_t>(rows_[0].index)].pid;
  }
  const int height = std::max(kRowH, static_cast<int>(rows_.size()) * kRowH);
  list_.set_size_request(-1, height);
  style_mode();
  update_footer();
  header_.queue_draw();
  list_.queue_draw();
}

SortKey ProcessPage::Impl::column_at(double x) const {
  const Columns c = make_columns(header_.get_allocated_width(), expanded_);
  auto hit = [&](double ox, double w) { return w > 0 && x >= ox && x < ox + w; };
  if (hit(c.x_pid, c.w_pid)) return SortKey::Pid;
  if (hit(c.x_user, c.w_user)) return SortKey::User;
  if (hit(c.x_cpu, c.w_cpu)) return SortKey::Cpu;
  if (hit(c.x_mem, c.w_mem)) return SortKey::Mem;
  return SortKey::Name;
}

bool ProcessPage::Impl::Header::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const double W = get_allocated_width();
  paint_bg(cr, W, kHeadH);
  cr->set_source_rgba(theme::cyan.r, theme::cyan.g, theme::cyan.b, 0.18);
  cr->set_line_width(1);
  cr->move_to(0, kHeadH - 0.5);
  cr->line_to(W, kHeadH - 0.5);
  cr->stroke();
  const Columns c = make_columns(W, host_->expanded_);
  auto label = [&](const std::string& text, double x, double w, SortKey key, Align align) {
    if (w <= 0) return;
    const bool active = host_->sort_ == key;
    const Rgb color = active ? theme::green : theme::muted;
    const double tx = align == Align::Right ? x + w - 2 : x;
    std::string shown = text;
    if (active) shown += host_->desc_ ? "  ▾" : "  ▴";
    show_text(*this, cr, shown, tx, 4, "DejaVu Sans Mono Bold 8", color, align, w);
  };
  if (c.expanded) {
    label("PID", c.x_pid, c.w_pid, SortKey::Pid, Align::Left);
    label("USER", c.x_user, c.w_user, SortKey::User, Align::Left);
  }
  label("COMMAND", c.x_cmd, c.w_cmd, SortKey::Name, Align::Left);
  label("CPU%", c.x_cpu, c.w_cpu, SortKey::Cpu, Align::Right);
  label("MEM", c.x_mem, c.w_mem, SortKey::Mem, Align::Right);
  if (c.expanded) {
    show_text(*this, cr, "NET", c.x_net + c.w_net - 2, 4, "DejaVu Sans Mono Bold 8", theme::muted,
              Align::Right);
  }
  return false;
}

bool ProcessPage::Impl::Header::on_button_press_event(GdkEventButton* event) {
  if (event->button != 1) return false;
  const Columns c = make_columns(get_allocated_width(), host_->expanded_);
  if (c.expanded && event->x >= c.x_net && event->x < c.x_net + c.w_net) return true;
  const SortKey key = host_->column_at(event->x);
  if (key == host_->sort_) host_->desc_ = !host_->desc_;
  else {
    host_->sort_ = key;
    host_->desc_ = !(key == SortKey::Name || key == SortKey::User || key == SortKey::Pid);
  }
  host_->rebuild();
  host_->prefs_signal_.emit();
  return true;
}

bool ProcessPage::Impl::List::on_draw(const Cairo::RefPtr<Cairo::Context>& cr) {
  const gint64 t0 = g_get_monotonic_time();
  const double W = std::max(1, get_allocated_width());
  const double H = std::max(1, get_allocated_height());
  paint_bg(cr, W, H);
  if (!host_->snap_) return false;
  const Columns c = make_columns(W, host_->expanded_);
  double top = 0;
  double view = H;
  if (host_->adj_) {
    top = host_->adj_->get_value();
    // The drawing area is as tall as every row. The adjustment page is only
    // the viewport, so a long list must not repaint rows that are off screen.
    const double span = host_->adj_->get_page_size();
    if (span > 1.0) view = span;
  }
  int i0 = static_cast<int>(top / kRowH) - 1;
  int i1 = static_cast<int>((top + view) / kRowH) + 2;
  if (i0 < 0) i0 = 0;
  if (i1 > static_cast<int>(host_->rows_.size())) i1 = static_cast<int>(host_->rows_.size());
  if (host_->rows_.empty()) {
    show_text(*this, cr, "No matching processes", 12, 8, "DejaVu Sans 9", theme::muted);
    log_frame("processes", t0);
    return false;
  }
  for (int i = i0; i < i1; ++i) {
    const FlatProc& flat = host_->rows_[static_cast<std::size_t>(i)];
    const Proc& proc = host_->snap_->procs[static_cast<std::size_t>(flat.index)];
    const double y = i * kRowH;
    if (proc.pid == host_->selected_pid_) {
      cr->set_source_rgb(theme::select.r, theme::select.g, theme::select.b);
      cr->rectangle(0, y, W, kRowH);
      cr->fill();
    } else if (host_->is_fresh(proc.pid)) {
      cr->set_source_rgba(theme::amber.r, theme::amber.g, theme::amber.b, 0.22);
      cr->rectangle(0, y, W, kRowH);
      cr->fill();
    } else if (i % 2 == 1) {
      cr->set_source_rgba(1, 1, 1, 0.015);
      cr->rectangle(0, y, W, kRowH);
      cr->fill();
    }
    const double ty = y + 3;
    if (c.expanded) {
      show_text(*this, cr, std::to_string(proc.pid), c.x_pid, ty, "DejaVu Sans Mono 8", theme::muted,
                Align::Left, c.w_pid);
      show_text(*this, cr, proc.user, c.x_user, ty, "DejaVu Sans Mono 8", theme::muted, Align::Left,
                c.w_user);
    }
    double name_x = c.x_cmd;
    if (!flat.prefix.empty()) {
      const int tw =
          show_text(*this, cr, flat.prefix, name_x, ty, "DejaVu Sans Mono 8", theme::muted);
      name_x += tw;
    }
    const double name_w = std::max(8.0, c.x_cmd + c.w_cmd - name_x);
    show_text(*this, cr, proc.name, name_x, ty, "DejaVu Sans Mono 8", theme::text, Align::Left, name_w);

    if (c.expanded && c.w_cpu > 60) {
      const double pct = std::max(0.0, std::min(100.0, proc.cpu)) / 100.0;
      const double bw = 30;
      const double bh = 6;
      const double bx = c.x_cpu;
      const double by = y + (kRowH - bh) / 2.0;
      cr->rectangle(bx, by, bw, bh);
      cr->set_source_rgba(theme::green.r, theme::green.g, theme::green.b, 0.12);
      cr->fill();
      const Rgb bar = proc.cpu >= 80 ? theme::amber : theme::green;
      cr->rectangle(bx, by, bw * pct, bh);
      cr->set_source_rgb(bar.r, bar.g, bar.b);
      cr->fill();
    }
    const Rgb cpu_color = proc.cpu >= 80 ? theme::amber : theme::green;
    show_text(*this, cr, format_cpu_cell(proc.cpu), c.x_cpu + c.w_cpu - 2, ty, "DejaVu Sans Mono 8",
              cpu_color, Align::Right);
    show_text(*this, cr, format_bytes(static_cast<double>(proc.rss_bytes)), c.x_mem + c.w_mem - 2, ty,
              "DejaVu Sans Mono 8", theme::magenta, Align::Right);
    if (c.expanded) {
      show_text(*this, cr, "—", c.x_net + c.w_net - 2, ty, "DejaVu Sans Mono 8", theme::muted,
                Align::Right);
    }
  }
  log_frame("processes", t0);
  return false;
}

bool ProcessPage::Impl::List::on_button_press_event(GdkEventButton* event) {
  grab_focus();
  if (!host_->snap_ || event->button != 1) return true;
  const int row = static_cast<int>(event->y / kRowH);
  if (row >= 0 && row < static_cast<int>(host_->rows_.size())) host_->move_sel(row);
  return true;
}

bool ProcessPage::Impl::List::on_key_press_event(GdkEventKey* event) {
  // Escape, Enter, and typing still apply when the filter matches nothing.
  // Returning early there left the old text stuck and Backspace ignored.
  if (event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) {
    host_->end_signal_.emit();
    return true;
  }
  if (event->keyval == GDK_KEY_Escape) {
    if (!host_->filter_.get_text().empty()) host_->filter_.set_text("");
    return true;
  }
  if (!host_->rows_.empty()) {
    int index = host_->selected_index();
    int jump = 8;
    if (host_->adj_) jump = std::max(1, static_cast<int>(host_->adj_->get_page_size() / kRowH) - 1);
    if (event->keyval == GDK_KEY_Up) {
      host_->move_sel(index < 0 ? 0 : index - 1);
      return true;
    }
    if (event->keyval == GDK_KEY_Down) {
      host_->move_sel(index < 0 ? 0 : index + 1);
      return true;
    }
    if (event->keyval == GDK_KEY_Home) {
      host_->move_sel(0);
      return true;
    }
    if (event->keyval == GDK_KEY_End) {
      host_->move_sel(static_cast<int>(host_->rows_.size()) - 1);
      return true;
    }
    if (event->keyval == GDK_KEY_Page_Down) {
      host_->move_sel(index < 0 ? 0 : index + jump);
      return true;
    }
    if (event->keyval == GDK_KEY_Page_Up) {
      host_->move_sel(index < 0 ? 0 : index - jump);
      return true;
    }
  }
  const guint mods = event->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK | GDK_SUPER_MASK);
  if (mods != 0) return false;
  if (event->keyval == GDK_KEY_Tab || event->keyval == GDK_KEY_ISO_Left_Tab) return false;
  // Backspace edits the filter even when the list, not the box, has focus.
  if (event->keyval == GDK_KEY_BackSpace) {
    Glib::ustring text = host_->filter_.get_text();
    if (!text.empty()) {
      text.erase(text.length() - 1, 1);
      host_->filter_.set_text(text);
    }
    return true;
  }
  // A dead key has an empty string. Hand it to the filter box so the input
  // method can compose the next letter instead of dropping the accent.
  if (dead_key(event->keyval)) {
    host_->filter_.grab_focus();
    host_->filter_.set_position(-1);
    host_->filter_.event(reinterpret_cast<GdkEvent*>(event));
    return true;
  }
  // Delete and keypad Delete arrive as the string "\x7f" on X11. They are
  // not text, so they must not land in the filter and hide every process.
  if (event->keyval == GDK_KEY_Delete || event->keyval == GDK_KEY_KP_Delete) return true;
  // A printable key starts the filter, the same as typing into the box.
  // Other control characters, and anything that is not valid text, are ignored.
  if (event->string != nullptr && event->string[0] != '\0' && printable_text(event)) {
    host_->filter_.grab_focus();
    host_->filter_.set_text(host_->filter_.get_text() + event->string);
    host_->filter_.set_position(-1);
    return true;
  }
  return false;
}

ProcessPage::ProcessPage(const Settings& settings) : impl_(std::make_unique<Impl>(*this, settings)) {}

ProcessPage::~ProcessPage() = default;

void ProcessPage::on_map() {
  Gtk::EventBox::on_map();
  if (impl_->dirty_) impl_->rebuild();
  if (!impl_->filter_.has_focus()) impl_->list_.grab_focus();
}

void ProcessPage::clear_for_sample() {
  impl_->snap_ = nullptr;
  impl_->rows_.clear();
  impl_->selected_pid_ = 0;
  impl_->dirty_ = false;
  impl_->update_footer();
  impl_->list_.set_size_request(-1, 20);
  impl_->list_.queue_draw();
}

void ProcessPage::set_snapshot(const Snapshot* snap, bool expanded) {
  impl_->snap_ = snap;
  impl_->expanded_ = expanded;
  impl_->dirty_ = true;
  impl_->style_mode();
  if (get_mapped()) impl_->rebuild();
}

void ProcessPage::note_processes(const Snapshot* snap) { impl_->note_processes(snap); }

void ProcessPage::set_expanded(bool expanded) {
  if (impl_->expanded_ == expanded) return;
  impl_->expanded_ = expanded;
  impl_->dirty_ = true;
  impl_->style_mode();
  if (get_mapped()) impl_->rebuild();
}

const Proc* ProcessPage::selected() const { return impl_->selected_proc(); }

bool ProcessPage::tree() const { return impl_->tree_; }

SortKey ProcessPage::sort_key() const { return impl_->sort_; }

bool ProcessPage::sort_desc() const { return impl_->desc_; }

void ProcessPage::focus_filter() { impl_->filter_.grab_focus(); }

sigc::signal<void>& ProcessPage::signal_end_task() { return impl_->end_signal_; }

sigc::signal<void, int>& ProcessPage::signal_renice() { return impl_->renice_signal_; }

sigc::signal<void>& ProcessPage::signal_prefs() { return impl_->prefs_signal_; }

}  // namespace lsm
