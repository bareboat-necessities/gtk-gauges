#include "showcase_support.hpp"
#include "marine_gauges.hpp"

#include <chrono>
#include <cmath>

namespace {

namespace gauges = gtk_gauges;

class MarineDemo final : public Gtk::Window {
public:
  MarineDemo() {
    set_title("Marine Instruments");
    set_default_size(980, 800);
    dashboard_.set_margin(12);
    dashboard_.set_column_spacing(10);
    dashboard_.set_row_spacing(10);
    dashboard_.set_column_homogeneous(true);
    dashboard_.set_row_homogeneous(true);
    set_child(dashboard_);

    gauges::showcase::set_widget_css(*this, "window { background-color: #0b1015; }");
    gauges::GaugeTheme night;
    night.panel = Gdk::RGBA("#18202a");
    night.blue = Gdk::RGBA("#6cbbff");
    compass_.apply_theme(night);
    rudder_.set_limit_deg(35);
    compass_.set_refresh_interval(std::chrono::milliseconds{80});
    oil_.set_refresh_interval(std::chrono::milliseconds{160});
    oil_.set_stale_timeout(std::chrono::milliseconds{1500});

    add_gauge(compass_, 0, 0);
    add_gauge(rudder_, 1, 0);
    add_gauge(heel_, 2, 0);
    add_gauge(tanks_, 0, 1);
    add_gauge(clock_, 1, 1);
    add_gauge(power_, 2, 1);
    add_engine_gauge(rpm_, 0);
    add_engine_gauge(oil_, 1);
    add_engine_gauge(temperature_, 2);

    tanks_.set_tanks({
      {"Grey water", 32.0, Gdk::RGBA("#96a9bd")},
      {"Black water", 14.0, Gdk::RGBA("#bd9ae9")},
      {"Fresh water", 72.4, Gdk::RGBA("#38a9fa")},
      {"Fuel", 58.3, Gdk::RGBA("#60ca86")},
      {"Lube oil", 91.1, Gdk::RGBA("#ffb347")},
    });

    update();
    Glib::signal_timeout().connect(sigc::mem_fun(*this, &MarineDemo::update), 100);
  }

private:
  void add_gauge(Gtk::Widget& gauge, int column, int row) {
    if (auto* instrument = dynamic_cast<gauges::GaugeWidget*>(&gauge)) instrument->set_refresh_scheduler(scheduler_);
    gauge.set_hexpand(true);
    gauge.set_vexpand(true);
    dashboard_.attach(gauge, column, row, 1, 1);
  }

  void add_engine_gauge(gauges::EngineGauge& gauge, int column) {
    gauge.set_refresh_scheduler(scheduler_);
    auto* frame = Gtk::make_managed<Gtk::Frame>();
    frame->set_child(gauge);
    gauges::showcase::set_widget_css(*frame,
        "frame { background-color: #12171c; border: 1px solid #343e49; border-radius: 10px; }");
    add_gauge(*frame, column, 2);
  }

  bool update() {
    using namespace std::chrono;
    const double elapsed = duration<double>(steady_clock::now() - start_).count();
    compass_.set_heading_deg(191.0 + 12.0 * std::sin(elapsed * 0.24));
    rudder_.set_angle_deg(-12.0 + 17.0 * std::sin(elapsed * 0.70));
    heel_.set_angle_deg(8.0 + 11.0 * std::sin(elapsed * 0.90));
    rpm_.set_reading(2620.0 + 180.0 * std::sin(elapsed * 0.30));
    if (std::fmod(elapsed, 15.0) < 11.0) {
      oil_.set_reading(52.0 + 3.0 * std::sin(elapsed * 0.30));
    }
    temperature_.set_reading(82.0 + 1.5 * std::sin(elapsed * 0.12));

    const auto local = Glib::DateTime::create_now_local();
    clock_.set_time(hours{local.get_hour()} + minutes{local.get_minute()} + seconds{local.get_second()},
                    local.format("%Y-%m-%d"));

    const double solar = 489.0 + 24.0 * std::sin(elapsed * 0.15);
    power_.set_feeds({.shore_w = std::nullopt,
                      .solar_w = solar,
                      .ac_load_w = 113.0,
                      .dc_load_w = 180.0,
                      .battery_percent = 88.6,
                      .battery_w = 320.0 - solar,
                      .inverter_w = 140.0});
    return true;
  }

  std::shared_ptr<gauges::RefreshScheduler> scheduler_ = std::make_shared<gauges::RefreshScheduler>();
  Gtk::Grid dashboard_;
  gauges::CompassGauge compass_;
  gauges::RudderGauge rudder_;
  gauges::HeelGauge heel_;
  gauges::TankLevelsGauge tanks_;
  gauges::ClockGauge clock_;
  gauges::PowerFeedsGauge power_;
  gauges::EngineGauge rpm_{gauges::EngineGauge::Instrument::rpm};
  gauges::EngineGauge oil_{gauges::EngineGauge::Instrument::oil_pressure};
  gauges::EngineGauge temperature_{gauges::EngineGauge::Instrument::temperature};
  std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};

} // namespace

int main(int argc, char** argv) {
  return gtk_gauges::showcase::run<MarineDemo>(argc, argv, "org.bareboatnecessities.GtkGauges.MarineDemo");
}
