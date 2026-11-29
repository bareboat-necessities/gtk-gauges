#include <gtk_gauges.hpp>
#include <gtkmm/application.h>
#include <gtkmm/window.h>

class InstrumentWindow final : public Gtk::Window {
public:
  InstrumentWindow() {
    set_title("Heading");
    set_default_size(320, 250);
    set_child(compass_);
    compass_.set_heading_deg(355.0);
  }
private:
  gtk_gauges::CompassGauge compass_;
};

int main(int argc, char** argv) {
  return Gtk::Application::create("org.gtk_gauges.Consumer")
      ->make_window_and_run<InstrumentWindow>(argc, argv);
}
