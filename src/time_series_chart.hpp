#pragma once

#include "marine_gauges.hpp"

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace gtk_gauges {

class TimeSeriesChart : public MarineGauge {
public:
  using TimePoint = std::chrono::steady_clock::time_point;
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

  // Units follow Options::unit. Older timestamps are rejected and a matching
  // timestamp replaces the newest sample. Missing readings break the trace.
  virtual bool append_sample(TimePoint time, std::optional<double> value);
  void set_window(Seconds duration);
  void set_sample_capacity(std::size_t capacity);
  void clear();

  struct TimedValue {
    TimePoint time;
    std::optional<double> value;
  };

  // Sample times must be strictly increasing and at or after now. Data past
  // the horizon is omitted. Invalid input leaves the previous forecast intact.
  bool set_forecast(TimePoint now, Seconds horizon, const std::vector<TimedValue>& values);
  void clear_forecast();

protected:
  virtual std::optional<double> prepare_value(std::optional<double> value) const;



private:
  struct Sample {
    TimePoint time;
    std::optional<double> raw;
    std::optional<double> plotted;
  };

  struct Forecast {
    TimePoint now;
    Seconds horizon;
    std::vector<Sample> samples;
  };

  Sample make_sample(TimePoint time, std::optional<double> value, const Sample* anchor) const;
  void trim();
  void draw(const Context& cr) const override;
  Options options_;
  Seconds window_{20.0};
  std::size_t capacity_ = 12000;
  std::deque<Sample> samples_;
  std::optional<Forecast> forecast_;
};

} // namespace gtk_gauges
