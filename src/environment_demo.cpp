#include "environment_gauges.hpp"

#include <chrono>
#include <cmath>

namespace {

namespace gauges = gtk_gauges;
using Metric = gauges::EnvironmentalMetric;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

class EnvironmentDemo final : public Gtk::Window {
public:
  EnvironmentDemo() {
    set_title("Marine Environment Instruments");
    set_default_size(1110, 760);
    add_css_class("environment-demo");
    const auto css = Gtk::CssProvider::create();
    css->load_from_data(R"(
      .environment-demo { background-color: #0b1015; }
      .environment-navigation button {
        background: #12171c; color: #a9b7c5; border-color: #343e49; box-shadow: none;
      }
      .environment-navigation button:checked {
        background: #20384b; color: #f1f5f9; border-color: #38a9fa;
      }
    )");
    Gtk::StyleContext::add_provider_for_display(get_display(), css, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);

    root_.set_margin(12);
    root_.set_spacing(10);
    navigation_.add_css_class("environment-navigation");
    navigation_.set_halign(Gtk::Align::CENTER);
    navigation_.set_stack(pages_);
    root_.append(navigation_);
    root_.append(pages_);
    pages_.set_vexpand(true);
    set_child(root_);
    add_page(weather_, "weather", "Weather");
    add_page(light_, "light", "Light & sky");
    add_page(water_, "water", "Water");

    attach(weather_, air_, 0, 0);
    attach(weather_, pressure_, 1, 0);
    attach(weather_, humidity_, 2, 0);
    attach(weather_, air_history_, 0, 1);
    attach(weather_, pressure_history_, 1, 1);
    attach(weather_, humidity_history_, 2, 1);
    attach(weather_, wind_, 0, 2);
    attach(weather_, wind_history_, 1, 2, 2);

    attach(light_, moon_, 0, 0);
    attach(light_, sun_, 1, 0);
    attach(light_, lux_history_, 0, 1);
    attach(light_, solar_history_, 1, 1);
    moon_.set_phase(0.34);
    sun_.set_events(6h + 34min, 19h + 46min, "Sample day");

    attach(water_, sea_, 0, 0);
    attach(water_, tide_, 1, 0);
    attach(water_, current_, 2, 0);
    attach(water_, depth_history_, 0, 1);
    attach(water_, tide_history_, 1, 1);
    attach(water_, current_history_, 2, 1);

    for (auto age = std::chrono::minutes{24h}; age > 0min; age -= 5min) {
      const auto time = start_ - age;
      tide_history_.append_sample(time, tide_at(time));
    }
    for (auto age = 3600s; age > 0s; age -= 30s) add_history(start_ - age);
    update();
    Glib::signal_timeout().connect(sigc::mem_fun(*this, &EnvironmentDemo::update), 250);
  }

private:
  void add_page(Gtk::Grid& grid, const char* name, const char* title) {
    grid.set_column_homogeneous(true);
    grid.set_row_spacing(10);
    grid.set_column_spacing(10);
    pages_.add(grid, name, title);
  }

  static void attach(Gtk::Grid& grid, Gtk::Widget& widget, int column, int row, int width = 1) {
    widget.set_hexpand(true);
    widget.set_vexpand(true);
    grid.attach(widget, column, row, width, 1);
  }

  double minutes_at(Clock::time_point time) const {
    return std::chrono::duration<double, std::ratio<60>>(time - start_).count();
  }

  double tide_at(Clock::time_point time) const {
    return 0.35 + 0.86 * std::sin(minutes_at(time) * 0.00843 + 0.7);
  }

  void add_history(Clock::time_point time) {
    const double t = minutes_at(time);
    const double air = 22.8 + 1.1 * std::sin(t * 0.07);
    const double pressure = 1016.4 - 0.42 * std::sin(t * 0.06 + 0.8);
    const double humidity = 66.2 - 4.0 * std::sin(t * 0.07 - 0.3);
    const double wind = 13.6 + 2.9 * std::sin(t * 0.31) + 1.2 * std::sin(t * 1.3);
    const double sun = 1.0 + 0.24 * std::sin(t * 0.27) + 0.13 * std::cos(t * 0.49);
    const double speed = 1.4 + 0.22 * std::sin(t * 0.07 + 0.5);
    air_history_.append_sample(time, air);
    pressure_history_.append_sample(time, pressure);
    humidity_history_.append_sample(time, humidity);
    wind_history_.append_sample(time, wind);
    lux_history_.append_sample(time, 41000 * sun);
    solar_history_.append_sample(time, 510 * sun);
    depth_history_.append_sample(time, 9.4 + 1.7 * std::sin(t * 0.11) + 0.36 * std::cos(t * 0.78));
    current_history_.append_sample(time, speed);
    if (time < start_) return;
    air_.set_reading(air);
    pressure_.set_reading(pressure);
    humidity_.set_reading(humidity);
    wind_.set_reading(wind);
    sea_.set_reading(17.9 + 0.12 * std::sin(t * 0.05));
    current_.set_current(speed, 63.0 + 12.0 * std::sin(t * 0.04));
  }

  bool update() {
    // Replay an hour of simulation per minute of wall time.
    const auto now = start_ + (Clock::now() - start_) * 60;
    add_history(now);
    const double elevation = tide_at(now);
    tide_.set_reading(elevation);
    tide_history_.append_sample(now, elevation);
    return true;
  }

  Gtk::Box root_{Gtk::Orientation::VERTICAL};
  Gtk::StackSwitcher navigation_;
  Gtk::Stack pages_;
  Gtk::Grid weather_, light_, water_;
  gauges::EnvironmentalGauge air_{Metric::air_temperature};
  gauges::EnvironmentalGauge pressure_{Metric::pressure};
  gauges::EnvironmentalGauge humidity_{Metric::humidity};
  gauges::EnvironmentalGauge wind_{Metric::wind_speed};
  gauges::EnvironmentalGauge sea_{Metric::sea_temperature};
  gauges::EnvironmentalGauge tide_{Metric::tide_elevation};
  gauges::EnvironmentalChart air_history_{Metric::air_temperature};
  gauges::EnvironmentalChart pressure_history_{Metric::pressure};
  gauges::EnvironmentalChart humidity_history_{Metric::humidity};
  gauges::EnvironmentalChart wind_history_{Metric::wind_speed};
  gauges::EnvironmentalChart lux_history_{Metric::illuminance};
  gauges::EnvironmentalChart solar_history_{Metric::solar_radiation};
  gauges::EnvironmentalChart depth_history_{Metric::depth};
  gauges::EnvironmentalChart tide_history_{Metric::tide_elevation};
  gauges::EnvironmentalChart current_history_{Metric::current_speed};
  gauges::MoonPhaseGauge moon_;
  gauges::SolarEventsGauge sun_;
  gauges::CurrentGauge current_;
  const Clock::time_point start_ = Clock::now();
};

} // namespace

int main(int argc, char** argv) {
  auto app = Gtk::Application::create("org.bareboatnecessities.GtkGauges.EnvironmentDemo");
  return app->make_window_and_run<EnvironmentDemo>(argc, argv);
}
