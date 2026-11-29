#include "showcase_support.hpp"
#include "ins_gauges.hpp"

#include <chrono>
#include <cmath>

namespace {

namespace gauges = gtk_gauges;
using Motion = gauges::MotionChart::Motion;
using Clock = std::chrono::steady_clock;

class InsDemo final : public Gtk::Window {
public:
  InsDemo() {
    set_title("Marine INS Instruments");
    set_default_size(1050, 805);
    gauges::showcase::set_widget_css(*this, "window { background-color: #0b1015; }");

    grid_.set_margin(12);
    grid_.set_row_spacing(10);
    grid_.set_column_spacing(10);
    grid_.set_column_homogeneous(true);
    set_child(grid_);

    attach(horizon_, 0, 0, 2);
    attach(wave_, 2, 0, 2);
    attach(rate_, 4, 0, 2);
    attach(heave_, 0, 1, 3);
    attach(yaw_, 3, 1, 3);
    attach(sway_, 0, 2, 3);
    attach(surge_, 3, 2, 3);

    using namespace std::chrono_literals;
    rate_.set_limit_deg_per_min(90.0);
    horizon_.set_scale({.heave_limit_m = 1.25});
    const auto now = Clock::now();
    next_sample_ = now - 20s;
    heave_.set_vertical_range(-0.75, 0.75);
    for (auto* chart : {&heave_, &yaw_, &sway_, &surge_}) chart->set_refresh_interval(40ms);
    update();
    Glib::signal_timeout().connect(sigc::mem_fun(*this, &InsDemo::update), 40);
  }

private:
  void attach(Gtk::Widget& gauge, int column, int row, int width) {
    gauge.set_hexpand(true);
    gauge.set_vexpand(true);
    grid_.attach(gauge, column, row, width, 1);
  }

  double seconds_at(Clock::time_point time) const {
    return std::chrono::duration<double>(time - start_).count();
  }

  static double heave_at(double t) {
    return 0.36 * std::sin(1.25 * t) + 0.13 * std::cos(2.1 * t);
  }

  void add_sample(Clock::time_point time) {
    const double t = seconds_at(time);
    heave_.append_sample(time, heave_at(t));
    const double yaw = 1.2 + 5.4 * std::sin(0.20 * t);
    yaw_.append_sample(time, yaw < 0.0 ? 360.0 + yaw : yaw);
    sway_.append_sample(time, 0.26 * std::sin(1.25 * t + 0.6) + 0.06 * std::cos(3.0 * t));
    surge_.append_sample(time, 0.31 * std::cos(1.25 * t) + 0.11 * std::sin(0.82 * t));
  }

  bool update() {
    const auto now = Clock::now();
    const double t = seconds_at(now);
    horizon_.set_attitude({9.0 * std::sin(0.85 * t + 0.9),
                           5.2 * std::cos(1.25 * t), heave_at(t)});
    wave_.set_direction_deg(54.0 + 18.0 * std::sin(0.14 * t), 92.0 + 4.0 * std::cos(0.12 * t));
    rate_.set_rate_deg_per_min(64.8 * std::cos(0.20 * t));
    while (next_sample_ <= now) {
      add_sample(next_sample_);
      next_sample_ += std::chrono::milliseconds{5};
    }
    for (auto* chart : {&heave_, &yaw_, &sway_, &surge_}) chart->refresh(now);
    return true;
  }

  Gtk::Grid grid_;
  gauges::ArtificialHorizonGauge horizon_;
  gauges::WaveDirectionGauge wave_;
  gauges::RateOfTurnGauge rate_;
  gauges::MotionChart heave_{Motion::heave};
  gauges::MotionChart yaw_{Motion::yaw};
  gauges::MotionChart sway_{Motion::sway};
  gauges::MotionChart surge_{Motion::surge};
  const Clock::time_point start_ = Clock::now();
  Clock::time_point next_sample_;
};

} // namespace

int main(int argc, char** argv) {
  return gtk_gauges::showcase::run<InsDemo>(argc, argv, "org.bareboatnecessities.GtkGauges.InsDemo");
}
