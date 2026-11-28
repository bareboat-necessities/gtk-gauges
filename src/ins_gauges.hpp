#pragma once

#include "marine_gauges.hpp"

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>

namespace gtk_gauges {

struct AttitudeReading {
  std::optional<double> roll_deg;  // Positive when starboard goes down.
  std::optional<double> pitch_deg; // Positive when the bow goes up.
  std::optional<double> heave_m;   // Positive upward.
};

class ArtificialHorizonGauge final : public MarineGauge {
public:
  ArtificialHorizonGauge();
  void set_attitude(AttitudeReading reading);

private:
  void draw(const Context& cr) const override;
  AttitudeReading reading_;
};

class WaveDirectionGauge final : public MarineGauge {
public:
  WaveDirectionGauge();
  // Bearing waves come from, clockwise from the bow. Confidence is 0–100%.
  void set_direction_deg(std::optional<double> from_deg,
                         std::optional<double> confidence_percent = std::nullopt);

private:
  void draw(const Context& cr) const override;
  std::optional<double> from_deg_;
  std::optional<double> confidence_;
};

class RateOfTurnGauge final : public MarineGauge {
public:
  RateOfTurnGauge();
  // In degrees per minute, positive for starboard turns.
  void set_rate_deg_per_min(std::optional<double> rate);
  void set_limit_deg_per_min(double limit);

private:
  void draw(const Context& cr) const override;
  std::optional<double> rate_;
  double limit_ = 60.0;
};

class MotionChart final : public MarineGauge {
public:
  enum class Motion { heave, yaw, sway, surge };
  using TimePoint = std::chrono::steady_clock::time_point;
  using Seconds = std::chrono::duration<double>;

  explicit MotionChart(Motion motion);
  // Strictly older timestamps are rejected. A matching timestamp replaces the
  // last sample. An unavailable sample advances the clock and breaks the trace.
  bool append_sample(TimePoint time, std::optional<double> value);
  void set_window(Seconds duration);
  // At least two samples. The oldest samples are dropped when the limit is hit.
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
  Motion motion_;
  Seconds window_{20.0};
  std::size_t capacity_ = 12000;
  std::deque<Sample> samples_;
};

} // namespace gtk_gauges
