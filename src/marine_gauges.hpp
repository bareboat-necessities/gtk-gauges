#pragma once

#include "circular_gauge.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace gtk_gauges {

class MarineGauge : public GaugeWidget {
public:
  void apply_theme(const MarineTheme& theme);
  const MarineTheme& theme() const { return appearance(); }

protected:
  MarineGauge(double width, double height);
  void set_design_height(double height);
  virtual void draw(const Context& cr) const = 0;
  virtual void draw_static(const Context&) const {}
  void enable_static_layer() { cache_panel_ = true; }

  double design_height() const { return height_; }

private:
  void draw_panel(const Context& cr, int width, int height);
  void draw_background(const Context& cr, int width, int height) const;
  void transform(const Context& cr, int width, int height) const;
  bool cache_panel_ = false;

  double width_;
  double height_;
};

enum class HeadingReference { true_north, magnetic_north };

inline bool valid_heading_reference(HeadingReference reference) {
  return reference == HeadingReference::true_north || reference == HeadingReference::magnetic_north;
}

class CompassGauge final : public MarineGauge {
public:
  CompassGauge();

  // Degrees clockwise from the selected north. Wraps into [0, 360).
  void set_heading_deg(std::optional<double> heading,
                       HeadingReference reference = HeadingReference::true_north);
  void set_heading_reading(Reading<double> heading,
                           HeadingReference reference = HeadingReference::true_north);

private:
  void draw(const Context& cr) const override;

  Reading<double> heading_;
  HeadingReference reference_ = HeadingReference::true_north;
};

class MarineAngleGauge : public MarineGauge {
public:
  // Negative is port (left), positive is starboard (right).
  void set_angle_deg(std::optional<double> angle);
  void set_angle_reading(Reading<double> angle);

  // Maximum magnitude of the displayed scale, in degrees (0 < limit <= 180).
  void set_limit_deg(double limit);

protected:
  enum class Kind { rudder, heel };
  explicit MarineAngleGauge(Kind kind);

private:
  void draw(const Context& cr) const override;

  Kind kind_;
  Reading<double> angle_;
  double limit_ = 45.0;
};

class RudderGauge final : public MarineAngleGauge {
public:
  RudderGauge();
};

class HeelGauge final : public MarineAngleGauge {
public:
  HeelGauge();
};

struct TankLevel {
  std::string name;
  std::optional<double> percent;
  Gdk::RGBA color = Gdk::RGBA("#38a9fa");
};

class TankLevelsGauge final : public MarineGauge {
public:
  TankLevelsGauge();
  // Levels use 0–100 percent. Values outside that range are invalid.
  void set_tanks(std::vector<TankLevel> tanks);
  struct TankReading {
    std::string name;
    Reading<double> percent;
    Gdk::RGBA color{"#38a9fa"};
  };
  void set_tank_readings(std::vector<TankReading> tanks);

private:
  void draw(const Context& cr) const override;

  std::vector<TankReading> tanks_;
};

class EngineGauge final : public CircularGauge {
public:
  enum class Instrument { rpm, oil_pressure, temperature };
  explicit EngineGauge(Instrument instrument);

  // Supply RPM, psi, or degrees Celsius according to instrument.
  void set_reading(std::optional<double> reading);
  using CircularGauge::set_reading;
  void apply_theme(const MarineTheme& theme);

private:
  std::string format_major_label(int major_index, double major_value) const override;
  std::string format_value_readout(double value) const override;

  bool accepts_value(double value) const override;
  Instrument instrument_;
};

class ClockGauge final : public MarineGauge {
public:
  ClockGauge();

  // Supply the time of day in the host's chosen time zone and an optional date label.
  void set_time(std::optional<std::chrono::seconds> since_midnight, std::string date = {});
  void set_time_reading(Reading<std::chrono::seconds> since_midnight, std::string date = {});

private:
  void draw(const Context& cr) const override;

  void draw_static(const Context& cr) const override;
  Reading<std::chrono::seconds> time_;
  std::string date_;
};

struct PowerFeeds {
  std::optional<double> shore_w;
  std::optional<double> solar_w;
  std::optional<double> ac_load_w;
  std::optional<double> dc_load_w;
  std::optional<double> battery_percent;
  std::optional<double> battery_w;  // Positive while discharging.
  std::optional<double> inverter_w; // Positive when supplying AC from DC.
};

struct PowerReadings {
  Reading<double> shore_w, solar_w, ac_load_w, dc_load_w;
  Reading<double> battery_percent, battery_w, inverter_w;
};

class PowerFeedsGauge final : public MarineGauge {
public:
  PowerFeedsGauge();
  void set_feeds(PowerFeeds feeds);
  void set_feed_readings(PowerReadings feeds);

private:
  void draw(const Context& cr) const override;

  PowerReadings feeds_;
};

} // namespace gtk_gauges
