#include "showcase_support.hpp"
#include "environment_gauges.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <vector>

namespace {

namespace gauges = gtk_gauges;
using Metric = gauges::EnvironmentalMetric;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
constexpr auto coastal_history = 2h;
constexpr auto coastal_forecast = 22h;

class EnvironmentDemo final : public Gtk::Window {
public:
  EnvironmentDemo() {
    set_title("Marine Environment Instruments");
    set_default_size(1110, 760);
    gauges::showcase::set_widget_css(*this, "window { background-color: #0b1015; }");

    root_.set_margin(12);
    root_.set_spacing(10);
    navigation_.add_css_class("linked");
    navigation_.set_halign(Gtk::Align::CENTER);
    navigation_.set_stack(pages_);
    root_.append(navigation_);
    root_.append(pages_);
    pages_.set_vexpand(true);
    set_child(root_);
    add_page(weather_, "weather", "Weather");
    add_page(light_, "light", "Light & sky");
    add_page(water_, "water", "Water");
    for (auto* button = navigation_.get_first_child(); button; button = button->get_next_sibling()) {
      gauges::showcase::set_widget_css(*button, R"(
        button { background: #12171c; color: #a9b7c5; border-color: #343e49; box-shadow: none; }
        button:checked { background: #20384b; color: #f1f5f9; border-color: #38a9fa; }
      )");
    }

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

    attach(water_, sea_, 0, 0, 2);
    attach(water_, tide_, 2, 0, 2);
    attach(water_, current_, 4, 0, 2);
    attach(water_, depth_history_, 0, 1, 3);
    attach(water_, tide_prediction_, 3, 1, 3);
    attach(water_, current_speed_prediction_, 0, 2, 3);
    attach(water_, current_set_prediction_, 3, 2, 3);

    pressure_.set_display_unit(gauges::EnvironmentalUnit::kilopascals);
    depth_history_.set_depth_reference(gauges::DepthReference::keel);
    tide_.set_tide_datum("MLLW");
    tide_prediction_.set_tide_datum("MLLW");
    current_set_prediction_.set_direction_reference(gauges::HeadingReference::true_north);
    for (auto* chart : {&tide_prediction_, &current_speed_prediction_, &current_set_prediction_}) {
      chart->set_window(coastal_history);
      chart->set_future_window(coastal_forecast);
      chart->set_history_retention(24h);
      chart->set_interaction_enabled(true);
      chart->set_refresh_interval(250ms);
      chart->set_clock_sources({{}, [this] { return wall_time(simulation_now()); }});
    }
    if (g_getenv("GTK_GAUGES_SHOW_WATER")) pages_.set_visible_child("water");
    load_coastal_history();
    const auto replay = Gtk::make_managed<Gtk::ToggleButton>("Replay tide");
    gauges::showcase::set_widget_css(*replay, R"(
      button { background: #12171c; color: #a9b7c5; border-color: #343e49; box-shadow: none; }
      button:checked { background: #20384b; color: #f1f5f9; border-color: #38a9fa; }
    )");
    water_.attach(*replay, 3, 3, 3, 1);
    replay->signal_toggled().connect([this, replay] {
      using Mode = gauges::TimeSeriesChart::ClockMode;
      tide_prediction_.set_clock_mode(replay->get_active() ? Mode::replay : Mode::live);
      if (replay->get_active()) {
        tide_prediction_.seek(wall_time(simulation_now() - 1h));
        tide_prediction_.resume_replay(60);
      }
    });
    refresh_coastal_forecast(start_ - 1h);
    refresh_coastal_forecast(start_);
    refresh_coastal_forecast(start_ + 1h);
    next_issue_ = start_ + 2h;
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

  void attach(Gtk::Grid& grid, gauges::GaugeWidget& widget, int column, int row, int width = 1) {
    widget.set_refresh_scheduler(scheduler_);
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
    air_history_.append_sample(time, air);
    air_history_.advance_display_time(time);
    pressure_history_.append_sample(time, pressure);
    pressure_history_.advance_display_time(time);
    humidity_history_.append_sample(time, humidity);
    humidity_history_.advance_display_time(time);
    wind_history_.append_sample(time, wind);
    wind_history_.advance_display_time(time);
    lux_history_.append_sample(time, 41000 * sun);
    lux_history_.advance_display_time(time);
    solar_history_.append_sample(time, 510 * sun);
    solar_history_.advance_display_time(time);
    depth_history_.append_sample(time, 9.4 + 1.7 * std::sin(t * 0.11) + 0.36 * std::cos(t * 0.78));
    depth_history_.advance_display_time(time);
    if (time < start_) return;
    air_.set_reading(air);
    pressure_.set_reading(pressure);
    humidity_.set_reading(humidity);
    wind_.set_reading(wind);
    sea_.set_reading(17.9 + 0.12 * std::sin(t * 0.05));
  }

  struct CoastalReading {
    double elevation;
    double speed;
    double direction;
  };

  CoastalReading predict_coastal(Clock::time_point time) const {
    const double phase = minutes_at(time) * 0.00843;
    const double east = 1.55 * std::sin(phase + 0.45);
    const double north = 0.12 * std::cos(phase + 0.45);
    return {tide_at(time), std::hypot(east, north),
            std::atan2(east, north) * 180.0 / std::numbers::pi};
  }

  void load_coastal_history() {
    using Observation = gauges::TimeSeriesChart::Observation;
    std::vector<Observation> tide, speed, direction;
    for (auto age = std::chrono::minutes{6h}; age > 0min; age -= 5min) {
      const auto time = start_ - age;
      const auto reading = predict_coastal(time);
      const auto stamp = wall_time(time);
      tide.push_back({stamp, {reading.elevation, time, gauges::DataQuality::estimated}});
      speed.push_back({stamp, {reading.speed, time, gauges::DataQuality::estimated}});
      direction.push_back({stamp, {reading.direction, time, gauges::DataQuality::estimated}});
    }
    tide_prediction_.append_observations(tide);
    current_speed_prediction_.append_observations(speed);
    current_set_prediction_.append_observations(direction);
  }

  void record_coastal_observation(Clock::time_point time) {
    auto reading = predict_coastal(time);
    // A small synthetic measurement residual separates the observed and predicted traces.
    reading.elevation += 0.04 * std::sin(minutes_at(time) * 0.16);
    const auto timestamp = wall_time(time);
    tide_prediction_.append_observation(timestamp, reading.elevation);
    current_speed_prediction_.append_observation(timestamp, reading.speed);
    current_set_prediction_.append_observation(timestamp, reading.direction);
    if (time >= start_) {
      tide_.set_reading(reading.elevation);
      current_.set_current(reading.speed, reading.direction);
    }
  }

  gauges::TimeSeriesChart::WallTime wall_time(Clock::time_point time) const {
    return wall_start_ + (time - start_);
  }

  void refresh_coastal_forecast(Clock::time_point now) {
    using Chart = gauges::TimeSeriesChart;
    using Event = Chart::EventKind;
    std::vector<Chart::Prediction> tide, speed, direction;
    std::vector<Chart::ForecastEvent> tides, currents;
    for (auto offset = 0min; offset <= coastal_forecast + 2h; offset += 5min) {
      const auto time = now + offset;
      const auto stamp = wall_time(time);
      const auto reading = predict_coastal(time);
      tide.push_back({stamp, reading.elevation});
      speed.push_back({stamp, reading.speed});
      direction.push_back({stamp, reading.direction});
      const auto previous = predict_coastal(time - 5min);
      const auto next = predict_coastal(time + 5min);
      if (reading.elevation > previous.elevation && reading.elevation > next.elevation)
        tides.push_back({stamp, reading.elevation, Event::high_tide});
      if (reading.elevation < previous.elevation && reading.elevation < next.elevation)
        tides.push_back({stamp, reading.elevation, Event::low_tide});
      if (reading.speed > previous.speed && reading.speed > next.speed)
        currents.push_back({stamp, reading.speed, Event::current_maximum});
      if (reading.speed < previous.speed && reading.speed < next.speed)
        currents.push_back({stamp, reading.speed, reading.speed < 0.2 ? Event::slack_water : Event::current_minimum});
    }
    const Chart::ForecastIssue issue{wall_time(now), wall_time(now + 75min)};
    tide_prediction_.set_predictions(issue, tide, tides);
    current_speed_prediction_.set_predictions(issue, speed, currents);
    current_set_prediction_.set_predictions(issue, direction);
  }

  Clock::time_point simulation_now() const {
    // Advance coastal forecast time by one hour per minute of wall time.
    return start_ + (Clock::now() - start_) * 60;
  }

  bool update() {
    const auto now = simulation_now();
    add_history(now);
    record_coastal_observation(now);
    const auto current_issue = start_ + std::chrono::floor<std::chrono::hours>(now - start_);
    next_issue_ = std::max(next_issue_, current_issue);
    while (next_issue_ <= current_issue + 1h) {
      refresh_coastal_forecast(next_issue_);
      next_issue_ += 1h;
    }
    return true;
  }

  std::shared_ptr<gauges::RefreshScheduler> scheduler_ = std::make_shared<gauges::RefreshScheduler>();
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
  gauges::EnvironmentalChart tide_prediction_{Metric::tide_elevation};
  gauges::EnvironmentalChart current_speed_prediction_{Metric::current_speed};
  gauges::EnvironmentalChart current_set_prediction_{Metric::current_direction};
  gauges::MoonPhaseGauge moon_;
  gauges::SolarEventsGauge sun_;
  gauges::CurrentGauge current_;
  const Clock::time_point start_ = Clock::now();
  const gauges::TimeSeriesChart::WallTime wall_start_ =
      std::chrono::time_point_cast<Clock::duration>(std::chrono::system_clock::now());
  Clock::time_point next_issue_ = start_;
};

} // namespace

int main(int argc, char** argv) {
  return gtk_gauges::showcase::run<EnvironmentDemo>(argc, argv, "org.bareboatnecessities.GtkGauges.EnvironmentDemo");
}
