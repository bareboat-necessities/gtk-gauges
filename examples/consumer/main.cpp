#include <gtk_gauges.hpp>
#include <gtkmm/application.h>
#include <gtkmm/box.h>
#include <gtkmm/window.h>

#include <array>
#include <string_view>

using namespace std::chrono_literals;
using namespace gtk_gauges;

namespace {

class InstrumentWindow final : public Gtk::Window {
public:
  InstrumentWindow() {
    set_title("Marine instruments");
    set_default_size(650, 350);
    set_child(row_);
    row_.append(compass_);
    row_.append(tide_);
    compass_.set_heading_deg(355.0);
    tide_.set_refresh_scheduler(scheduler_);
    tide_.set_interaction_enabled(true);
    tide_.set_clock_mode(TimeSeriesChart::ClockMode::replay);
    tide_.seek(now_);

    using Observation = TimeSeriesChart::Observation;
    const auto received = ReadingClock::now();
    const std::array records{
        Observation{now_ - 20min, {1.2, received, DataQuality::valid}},
        Observation{now_ - 10min, {1.4, received, DataQuality::estimated}}};
    tide_.append_observations(records);
    tide_.set_predictions({now_ - 1h, now_ + 1h}, {{now_, 1.5}, {now_ + 4h, 2.1}});
    tide_.set_predictions({now_ + 1h, now_ + 4h}, {{now_ + 1h, 1.7}, {now_ + 4h, 2.2}});
  }

  bool verify() {
    const auto observation = tide_.inspect_at(now_ - 10min);
    const auto first = tide_.inspect_at(now_ + 2h);
    if (!observation || observation->quality != DataQuality::estimated || !first || !first->interpolated ||
        !tide_.seek(now_ + 2h)) return false;
    const auto second = tide_.inspect_at(now_ + 4h);
    return second && second->forecast_generated_at == TimeSeriesChart::Timestamp{now_ + 1h} &&
           tide_.zoom_view(2.0) && tide_.forecast_issue_count() == 2;
  }

private:
  const TimeSeriesChart::WallTime now_{std::chrono::days(20000)};
  std::shared_ptr<RefreshScheduler> scheduler_ = std::make_shared<RefreshScheduler>(g_main_context_default());
  Gtk::Box row_;
  CompassGauge compass_;
  EnvironmentalChart tide_{EnvironmentalMetric::tide_elevation};
};

} // namespace

int main(int argc, char** argv) {
  auto app = Gtk::Application::create("org.gtk_gauges.Consumer");
  if (argc == 2 && std::string_view(argv[1]) == "--verify") {
    if (!app->register_application()) return 1;
    InstrumentWindow window;
    window.present();
    while (g_main_context_iteration(nullptr, false)) {}
    return window.verify() ? 0 : 1;
  }
  return app->make_window_and_run<InstrumentWindow>(argc, argv);
}
