#pragma once

#include "time_series_chart.hpp"

#include <optional>

namespace gtk_gauges {

struct AttitudeReading {
  std::optional<double> roll_deg;  // Positive when starboard goes down.
  std::optional<double> pitch_deg; // Positive when the bow goes up.
  std::optional<double> heave_m;   // Positive upward.
};

struct AttitudeMeasurements {
  Reading<double> roll_deg, pitch_deg, heave_m;
};

struct HorizonScale {
  double roll_limit_deg = 60.0;
  double roll_tick_deg = 10.0;
  double pitch_spacing_deg = 5.0;
  double pitch_pixels_per_degree = 2.3;
  double heave_limit_m = 1.0;
};

class ArtificialHorizonGauge final : public MarineGauge {
public:
  ArtificialHorizonGauge();
  void set_attitude(AttitudeReading reading);
  void set_attitude_readings(AttitudeMeasurements reading);
  bool set_scale(HorizonScale scale);
  const HorizonScale& scale() const { return scale_; }

private:
  void draw(const Context& cr) const override;
  AttitudeMeasurements reading_;
  HorizonScale scale_;
};

class WaveDirectionGauge final : public MarineGauge {
public:
  WaveDirectionGauge();
  // Bearing waves come from, clockwise from the bow. Confidence is 0–100%.
  void set_direction_deg(std::optional<double> from_deg,
                         std::optional<double> confidence_percent = std::nullopt);
  void set_direction_readings(Reading<double> from_deg, Reading<double> confidence = {});

private:
  void draw(const Context& cr) const override;
  void draw_static(const Context& cr) const override;
  Reading<double> from_deg_;
  Reading<double> confidence_;
};

class RateOfTurnGauge final : public MarineGauge {
public:
  RateOfTurnGauge();
  // In degrees per minute, positive for starboard turns.
  void set_rate_deg_per_min(std::optional<double> rate);
  void set_rate_reading(Reading<double> rate);
  void set_limit_deg_per_min(double limit);

private:
  void draw(const Context& cr) const override;
  void draw_static(const Context& cr) const override;
  Reading<double> rate_;
  double limit_ = 60.0;
};

class MotionChart final : public TimeSeriesChart {
public:
  enum class Motion { heave, yaw, sway, surge };
  explicit MotionChart(Motion motion);
};

} // namespace gtk_gauges
