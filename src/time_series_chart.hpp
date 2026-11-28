#pragma once

#include "marine_gauges.hpp"

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>

namespace gtk_gauges {

class TimeSeriesChart : public MarineGauge {
public:
  using TimePoint = std::chrono::steady_clock::time_point;
  using Seconds = std::chrono::duration<double>;
  enum class Scale { automatic, symmetric_zero, continuous_degrees };
  enum class Accent { blue, green, amber };

  struct Options {
    std::string title;
    std::string unit;
    double minimum_half_range = 0.1;
    int decimals = 2;
    Scale scale = Scale::automatic;
    Accent accent = Accent::blue;
    bool increasing_downward = false;
  };

  explicit TimeSeriesChart(Options options);

  // Units follow Options::unit. Older timestamps are rejected and a matching
  // timestamp replaces the newest sample. Missing readings break the trace.
  virtual bool append_sample(TimePoint time, std::optional<double> value);
  void set_window(Seconds duration);
  void set_sample_capacity(std::size_t capacity);
  void clear();

private:
  struct Sample {
    TimePoint time;
    std::optional<double> raw;
    std::optional<double> plotted;
  };

  void trim();
  void draw(const Context& cr) const override;
  Options options_;
  Seconds window_{20.0};
  std::size_t capacity_ = 12000;
  std::deque<Sample> samples_;
};

} // namespace gtk_gauges
