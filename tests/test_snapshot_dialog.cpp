// SPDX-License-Identifier: GPL-3.0-or-later

#include "window.hpp"

#include <glibmm/main.h>
#include <gtk/gtk.h>
#include <gtkmm/main.h>
#include <gtkmm/menu.h>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace {

enum class Mode { CancelOnMap, DeleteOnMap, Normal };

Mode mode = Mode::CancelOnMap;
bool opened = false;
bool closed_immediately = false;
int failures = 0;
std::string output;
sigc::connection delayed;

void check(bool ok, const std::string& message) {
  if (ok) return;
  std::cerr << "snapshot dialog: " << message << "\n";
  ++failures;
}

bool is_snapshot(gpointer object) {
  if (!GTK_IS_FILE_CHOOSER_DIALOG(object)) return false;
  const char* title = gtk_window_get_title(GTK_WINDOW(object));
  return title && std::string(title) == "Save snapshot";
}

void check_button(GtkWidget* dialog, int response, const char* name) {
  GtkWidget* button = gtk_dialog_get_widget_for_response(GTK_DIALOG(dialog), response);
  if (!button || !gtk_widget_get_mapped(button)) {
    check(false, std::string(name) + " is not visible");
    return;
  }
  GtkAllocation a{};
  gtk_widget_get_allocation(button, &a);
  int x = 0, y = 0, wx = 0, wy = 0, w = 0, h = 0;
  check(gtk_widget_translate_coordinates(button, dialog, 0, 0, &x, &y), "cannot locate button");
  gtk_window_get_position(GTK_WINDOW(dialog), &wx, &wy);
  gtk_window_get_size(GTK_WINDOW(dialog), &w, &h);
  check(x >= 0 && y >= 0 && x + a.width <= w && y + a.height <= h,
        std::string(name) + " is outside the dialog");
  check(wx + x >= 0 && wy + y >= 0 && wx + x + a.width <= 1280 && wy + y + a.height <= 800,
        std::string(name) + " is outside the 1280x800 screen");
}

void on_map(GtkWidget* dialog, gpointer) {
  if (mode == Mode::CancelOnMap || mode == Mode::DeleteOnMap) {
    const int response = mode == Mode::CancelOnMap ? GTK_RESPONSE_CANCEL : GTK_RESPONSE_DELETE_EVENT;
    // Higher priority than the dialog's default-idle resize: close before
    // that callback can run, without depending on wall-clock timing.
    Glib::signal_idle().connect(
        [dialog, response] {
          closed_immediately = true;
          gtk_dialog_response(GTK_DIALOG(dialog), response);
          return false;
        },
        Glib::PRIORITY_HIGH);

  } else if (mode == Mode::Normal && !delayed.connected()) {
    delayed = Glib::signal_timeout().connect(
        [dialog] {
          int w = 0, h = 0;
          gtk_window_get_size(GTK_WINDOW(dialog), &w, &h);
          std::cout << "normal Save Snapshot size=" << w << "x" << h << "\n";
          check(w == 760 && h == 540, "normal dialog is not 760x540");
          check(!gtk_window_is_maximized(GTK_WINDOW(dialog)), "normal dialog is maximized");
          check_button(dialog, GTK_RESPONSE_CANCEL, "Cancel");
          check_button(dialog, GTK_RESPONSE_ACCEPT, "Save");
          GtkFileChooser* chooser = GTK_FILE_CHOOSER(dialog);
          const auto slash = output.find_last_of('/');
          gtk_file_chooser_set_current_folder(chooser, output.substr(0, slash).c_str());
          gtk_file_chooser_set_current_name(chooser, output.substr(slash + 1).c_str());
          delayed = Glib::signal_timeout().connect(
              [dialog] {
                gtk_dialog_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
                return false;
              },
              300);
          return false;
        },
        800);
  }
}

gboolean on_show(GSignalInvocationHint*, guint, const GValue* values, gpointer) {
  gpointer object = g_value_get_object(&values[0]);
  if (!is_snapshot(object)) return TRUE;
  auto* dialog = static_cast<GtkWidget*>(object);
  if (!g_object_get_data(G_OBJECT(dialog), "lsm-test-hooked")) {
    g_object_set_data(G_OBJECT(dialog), "lsm-test-hooked", GINT_TO_POINTER(1));
    opened = true;
  }
  return TRUE;
}

gboolean on_map_emission(GSignalInvocationHint*, guint, const GValue* values, gpointer) {
  gpointer object = g_value_get_object(&values[0]);
  if (is_snapshot(object)) on_map(static_cast<GtkWidget*>(object), nullptr);
  return TRUE;
}

Gtk::MenuItem* find_save(Gtk::Widget* widget) {
  if (auto* item = dynamic_cast<Gtk::MenuItem*>(widget)) {
    if (item->get_label() == "_Save Snapshot..." || item->get_label() == "Save Snapshot...") return item;
    if (Gtk::Menu* sub = item->get_submenu()) {
      if (auto* found = find_save(sub)) return found;
    }
  }
  if (auto* container = dynamic_cast<Gtk::Container*>(widget)) {
    for (Gtk::Widget* child : container->get_children()) {
      if (auto* found = find_save(child)) return found;
    }
  }
  return nullptr;
}

void pump(int milliseconds) {
  const gint64 end = g_get_monotonic_time() + milliseconds * 1000;
  auto context = Glib::MainContext::get_default();
  do {
    while (context->iteration(false)) {
    }
    g_usleep(5000);
  } while (g_get_monotonic_time() < end);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: test_snapshot_dialog OUTPUT\n";
    return 2;
  }
  output = argv[1];
  Gtk::Main kit(argc, argv);
  lsm::Settings settings;
  lsm::MainWindow window(settings);
  window.show_all();
  pump(300);

  Gtk::MenuItem* save = find_save(&window);
  if (!save) {
    std::cerr << "Save Snapshot menu item not found\n";
    return 1;
  }
  const guint show_id = g_signal_lookup("show", GTK_TYPE_WIDGET);
  const gulong hook = g_signal_add_emission_hook(show_id, 0, on_show, nullptr, nullptr);

  const guint map_id = g_signal_lookup("map", GTK_TYPE_WIDGET);
  const gulong map_hook = g_signal_add_emission_hook(map_id, 0, on_map_emission, nullptr, nullptr);

  auto run = [&](Mode next, const std::string& name) {
    mode = next;
    opened = false;
    closed_immediately = false;
    std::cout << name << std::endl;
    auto watchdog = Glib::signal_timeout().connect(
        [] {
          std::cerr << "snapshot dialog: timed out\n";
          std::_Exit(1);
          return false;
        },
        15000);
    save->activate();
    watchdog.disconnect();
    check(opened, name + ": dialog did not open");
    if (next != Mode::Normal) check(closed_immediately, name + ": dialog was not closed immediately");
    // Dispatch any callback that the closed dialog left behind.
    pump(150);
  };

  for (int i = 0; i < 3; ++i) run(Mode::CancelOnMap, "immediate cancel " + std::to_string(i + 1));
  run(Mode::DeleteOnMap, "immediate delete-event close");
  check(!std::ifstream(output).good(), "cancelled dialog wrote a snapshot");
  run(Mode::Normal, "normal open and save");
  run(Mode::CancelOnMap, "immediate cancel after normal save");

  g_signal_remove_emission_hook(show_id, hook);
  g_signal_remove_emission_hook(map_id, map_hook);
  std::ifstream in(output);
  const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  check(in.is_open() || !content.empty(), "saved snapshot is missing");
  check(!content.empty(), "saved snapshot is empty");

  window.close();
  pump(50);
  if (failures) return 1;
  std::cout << "snapshot dialog ok\n";
  return 0;
}
