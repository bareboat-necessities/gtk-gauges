#pragma once

#include "time_series_chart.hpp"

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

class MotionChart final : public TimeSeriesChart {
public:
  enum class Motion { heave, yaw, sway, surge };
  explicit MotionChart(Motion motion);
};

} // namespace gtk_gauges
