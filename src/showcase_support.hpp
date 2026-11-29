#pragma once

#include <gtkmm.h>
#include <gtk/gtk.h>

namespace gtk_gauges::showcase {

// Only the given widget receives the provider. The context owns it for the
// widget's lifetime. Gauges themselves paint their themed surfaces directly.
inline void set_widget_css(Gtk::Widget& widget, const char* css) {
  auto provider = Gtk::CssProvider::create();
  provider->load_from_data(css);
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  gtk_style_context_add_provider(gtk_widget_get_style_context(widget.gobj()),
                                 GTK_STYLE_PROVIDER(provider->gobj()),
                                 GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  G_GNUC_END_IGNORE_DEPRECATIONS
}

template<class Window>
int run(int argc, char** argv, const char* id) {
  auto app = Gtk::Application::create(id);
  sigc::connection smoke;
  if (g_getenv("GTK_GAUGES_SMOKE")) {
    smoke = Glib::signal_timeout().connect([application = app.get()] {
      application->quit();
      return false;
    }, 400);
  }
  const int status = app->make_window_and_run<Window>(argc, argv);
  smoke.disconnect();
  return status;
}

} // namespace gtk_gauges::showcase
