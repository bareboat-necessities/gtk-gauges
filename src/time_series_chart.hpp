#pragma once

#include "marine_gauges.hpp"

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace gtk_gauges {

class TimeSeriesChart : public MarineGauge {
public:
  using TimePoint = ReadingClock::time_point;
  using WallTime = std::chrono::time_point<std::chrono::system_clock, TimePoint::duration>;
  using Seconds = std::chrono::duration<double>;
  enum class Scale { automatic, symmetric_zero, continuous_degrees, bearing_degrees };
  enum class Accent { blue, green, amber };

  struct Options {
    std::string title;
    std::string unit;
    double minimum_half_range = 0.1;
    int decimals = 2;
    Scale scale = Scale::automatic;
    Accent accent = Accent::blue;
    bool increasing_downward = false;
    std::string forecast_title = {};
  };

  explicit TimeSeriesChart(Options options);

  // Older observations are rejected. A matching timestamp replaces the newest
  // observation, and a missing reading breaks the trace.
  virtual bool append_sample(TimePoint time, std::optional<double> value);
  bool append_observation(WallTime time, std::optional<double> value);
  bool append_observation_reading(WallTime time, Reading<double> value);
  void set_window(Seconds duration);
  void set_future_window(Seconds duration);
  void set_sample_capacity(std::size_t capacity);
  bool set_vertical_range(double low, double high);
  void clear_vertical_range();
  void clear();

  bool advance_display_time(TimePoint now);
  bool advance_display_time(WallTime now);

  struct TimedValue {
    TimePoint time;
    std::optional<double> value;
  };

  // Compatibility overload for charts on a monotonic timeline.
  bool set_forecast(TimePoint now, Seconds horizon, const std::vector<TimedValue>& values);

  struct Prediction {
    WallTime valid_at;
    std::optional<double> value;
  };
  struct ForecastIssue {
    WallTime generated_at;
    WallTime expires_at;
  };
  enum class EventKind { high_tide, low_tide, current_maximum, current_minimum, slack_water };
  struct ForecastEvent {
    WallTime valid_at;
    double value;
    EventKind kind;
  };
  bool set_predictions(ForecastIssue issue, const std::vector<Prediction>& values,
                       const std::vector<ForecastEvent>& events = {});
  void clear_forecast();
  bool has_active_forecast() const;
  std::size_t sample_count() const { return samples_.size(); }
  std::optional<double> latest_plotted_value() const;

protected:
  virtual std::optional<double> prepare_value(std::optional<double> value) const;
  virtual std::optional<double> display_value(std::optional<double> value) const;
  void set_display_units(std::string unit);
  void set_axis_reference(std::string reference);

private:
  enum class Domain { unset, monotonic, absolute };
  struct Sample {
    TimePoint time;
    std::optional<double> raw;
    std::optional<double> plotted;
    ReadingClock::time_point received{};
    DataQuality quality = DataQuality::unavailable;
  };
  struct Forecast {
    TimePoint generated;
    std::optional<TimePoint> expires;
    std::vector<Sample> samples;
    std::vector<ForecastEvent> events;
  };

  bool accepts_domain(Domain domain) const;
  bool append(Domain domain, TimePoint time, Reading<double> reading);
  bool advance(Domain domain, TimePoint now);
  Sample make_sample(TimePoint time, std::optional<double> value, const Sample* anchor,
                     DataQuality quality = DataQuality::valid) const;
  const Sample* anchor_at(TimePoint time) const;
  TimePoint display_now() const;
  void trim();
  void draw(const Context& cr) const override;
  void draw_static(const Context& cr) const override;

  Options options_;
  Seconds window_{20.0};
  Seconds future_window_{};
  std::size_t capacity_ = 12000;
  std::deque<Sample> samples_;
  std::optional<Forecast> forecast_;
  std::optional<TimePoint> now_;
  std::optional<std::pair<double, double>> fixed_range_;
  std::string reference_;
  Domain domain_ = Domain::unset;
};

} // namespace gtk_gauges
