#include "wind_instrument.hpp"
#include "showcase_support.hpp"
#include <cmath>
#include <random>

class DemoWindow final : public Gtk::Window {
public:
  DemoWindow() {
    set_title("Wind Instrument Demo (gtkmm)");
    set_default_size(720, 380);
    set_child(panel_);

    gtk_gauges::GaugeTheme theme;
    theme.panel = Gdk::RGBA("#0b0e12");
    theme.face = Gdk::RGBA("#10151c");
    theme.border = Gdk::RGBA("#27313b");
    theme.tick = Gdk::RGBA("#d7dee8");
    theme.text = Gdk::RGBA("#eef4ff");
    theme.muted = Gdk::RGBA("#9fb0c3");
    theme.needle = Gdk::RGBA("#ff453a");
    panel_.apply_theme(theme);
    panel_.set_refresh_scheduler(std::make_shared<gtk_gauges::RefreshScheduler>());
    panel_.set_refresh_intervals(std::chrono::milliseconds{50}, std::chrono::milliseconds{90});
    panel_.set_stale_timeout(std::chrono::milliseconds{800});

    Glib::signal_timeout().connect(sigc::mem_fun(*this, &DemoWindow::on_tick), 50);
  }

private:
  bool on_tick() {
    const auto now = gtk_gauges::ReadingClock::now();
    const double t = std::chrono::duration<double>(now - start_time_).count();

    // AWA in [-180,180]
    const double awa =  75.0 * std::sin(t * 0.35) + 25.0 * std::sin(t * 1.2);

    // AWS with some noise
    const double base = 14.0 + 6.0 * std::sin(t * 0.22) + 2.0 * std::sin(t * 1.8);
    speed_noise_ = 0.92 * speed_noise_ + 0.08 * dist_(rng_);
    const double aws = std::max(0.0, base + speed_noise_);

    using Reading = gtk_gauges::Reading<double>;
    if (std::fmod(t, 20.0) < 15.0) {
      direction_ = Reading::measured(awa);
    }
    auto speed = std::fmod(t, 20.0) < 18.0 ? Reading::measured(aws) : Reading{};
    panel_.set_wind_readings(direction_, speed);
    return true;
  }

  gtk_gauges::WindInstrumentPanel panel_;
  const gtk_gauges::ReadingClock::time_point start_time_ = gtk_gauges::ReadingClock::now();
  gtk_gauges::Reading<double> direction_;

  std::mt19937 rng_{12345};
  std::normal_distribution<double> dist_{0.0, 0.6};
  double speed_noise_ = 0.0;
};

int main(int argc, char** argv) {
  return gtk_gauges::showcase::run<DemoWindow>(argc, argv, "com.example.gtk.gauges.winddemo");
}
