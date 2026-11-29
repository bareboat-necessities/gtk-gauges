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

enum class EnvironmentalUnit {
  native, fahrenheit, meters_per_second, kilometers_per_hour, feet, kilopascals, inches_of_mercury
};
enum class DepthReference { unspecified, transducer, keel, waterline };

// Inputs use the metric's native unit. Returns empty for an incompatible
// unit or an unrepresentable result.
std::optional<double> convert_environmental_value(EnvironmentalMetric metric,
    EnvironmentalUnit unit, double native_value);

class EnvironmentalGauge final : public MarineGauge {
public:
  explicit EnvironmentalGauge(EnvironmentalMetric metric);
  void set_reading(std::optional<double> reading);
  void set_measurement(Reading<double> reading);
  bool set_display_unit(EnvironmentalUnit unit);
  void set_depth_reference(DepthReference reference);
  void set_tide_datum(std::string datum);

private:
  void draw(const Context& cr) const override;
  EnvironmentalMetric metric_;
  Reading<double> reading_;
  EnvironmentalUnit unit_ = EnvironmentalUnit::native;
  std::string reference_;
};

class EnvironmentalChart final : public TimeSeriesChart {
public:
  explicit EnvironmentalChart(EnvironmentalMetric metric);
  bool set_display_unit(EnvironmentalUnit unit);
  void set_depth_reference(DepthReference reference);
  void set_tide_datum(std::string datum);
  void set_direction_reference(HeadingReference reference);

protected:
  std::optional<double> prepare_value(std::optional<double> value) const override;
  std::optional<double> display_value(std::optional<double> value) const override;

private:
  EnvironmentalMetric metric_;
  EnvironmentalUnit unit_ = EnvironmentalUnit::native;
};

class MoonPhaseGauge final : public MarineGauge {
public:
  MoonPhaseGauge();
  // Fraction of a lunation since new moon, 0 inclusive to 1 exclusive.
  void set_phase(std::optional<double> cycle_fraction);
  void set_phase_reading(Reading<double> cycle_fraction);

private:
  void draw(const Context& cr) const override;
  Reading<double> phase_;
};

class SolarEventsGauge final : public MarineGauge {
public:
  using LocalTime = std::chrono::seconds;
  enum class Daylight { events, polar_day, polar_night };

  SolarEventsGauge();
  // Local seconds since midnight for the same selected civil date.
  void set_events(std::optional<LocalTime> sunrise, std::optional<LocalTime> sunset,
                  std::string date = {}, Daylight daylight = Daylight::events);
  void set_event_readings(Reading<LocalTime> sunrise, Reading<LocalTime> sunset,
                          std::string date = {}, Daylight daylight = Daylight::events);

private:
  void draw(const Context& cr) const override;
  Reading<LocalTime> sunrise_;
  Reading<LocalTime> sunset_;
  std::string date_;
  Daylight daylight_ = Daylight::events;
};

class CurrentGauge final : public MarineGauge {
public:
  CurrentGauge();
  // Knots and the direction the water flows toward, clockwise from north.
  void set_current(std::optional<double> speed_kn, std::optional<double> set_deg,
                   HeadingReference reference = HeadingReference::true_north);
  void set_current_readings(Reading<double> speed_kn, Reading<double> set_deg,
                            HeadingReference reference = HeadingReference::true_north);
  bool set_speed_unit(EnvironmentalUnit unit);

private:
  void draw(const Context& cr) const override;
  void draw_static(const Context& cr) const override;
  Reading<double> speed_;
  Reading<double> set_deg_;
  EnvironmentalUnit speed_unit_ = EnvironmentalUnit::native;
  HeadingReference reference_ = HeadingReference::true_north;
};

} // namespace gtk_gauges
