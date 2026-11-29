#pragma once

#include "time_series_chart.hpp"

#include <chrono>
#include <optional>
#include <string>

namespace gtk_gauges {

enum class EnvironmentalMetric {
  air_temperature, pressure, humidity, wind_speed, illuminance, solar_radiation,
  depth, sea_temperature, tide_elevation, current_speed, current_direction
};

class EnvironmentalGauge final : public MarineGauge {
public:
  explicit EnvironmentalGauge(EnvironmentalMetric metric);
  void set_reading(std::optional<double> reading);

private:
  void draw(const Context& cr) const override;
  EnvironmentalMetric metric_;
  std::optional<double> reading_;
};

class EnvironmentalChart final : public TimeSeriesChart {
public:
  explicit EnvironmentalChart(EnvironmentalMetric metric);

protected:
  std::optional<double> prepare_value(std::optional<double> value) const override;

private:
  EnvironmentalMetric metric_;
};

class MoonPhaseGauge final : public MarineGauge {
public:
  MoonPhaseGauge();
  // Fraction of a lunation since new moon, 0 inclusive to 1 exclusive.
  void set_phase(std::optional<double> cycle_fraction);

private:
  void draw(const Context& cr) const override;
  std::optional<double> phase_;
};

class SolarEventsGauge final : public MarineGauge {
public:
  using LocalTime = std::chrono::seconds;
  enum class Daylight { events, polar_day, polar_night };

  SolarEventsGauge();
  // Local seconds since midnight for the same selected civil date.
  void set_events(std::optional<LocalTime> sunrise, std::optional<LocalTime> sunset,
                  std::string date = {}, Daylight daylight = Daylight::events);

private:
  void draw(const Context& cr) const override;
  std::optional<LocalTime> sunrise_;
  std::optional<LocalTime> sunset_;
  std::string date_;
  Daylight daylight_ = Daylight::events;
};

class CurrentGauge final : public MarineGauge {
public:
  CurrentGauge();
  // Knots and the direction the water flows toward, clockwise from north.
  void set_current(std::optional<double> speed_kn, std::optional<double> set_deg,
                   HeadingReference reference = HeadingReference::true_north);

private:
  void draw(const Context& cr) const override;
  std::optional<double> speed_;
  std::optional<double> set_deg_;
  HeadingReference reference_ = HeadingReference::true_north;
};

} // namespace gtk_gauges
