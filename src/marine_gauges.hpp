#pragma once

#include "circular_gauge.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace gtk_gauges {

struct MarineTheme {
  Gdk::RGBA panel = Gdk::RGBA("#12171c");
  Gdk::RGBA face = Gdk::RGBA("#232a32");
  Gdk::RGBA border = Gdk::RGBA("#343e49");
  Gdk::RGBA tick = Gdk::RGBA("#9ba9b5");
  Gdk::RGBA text = Gdk::RGBA("#f1f5f9");
  Gdk::RGBA muted = Gdk::RGBA("#a9b7c5");
  Gdk::RGBA blue = Gdk::RGBA("#38a9fa");
  Gdk::RGBA green = Gdk::RGBA("#60ca86");
  Gdk::RGBA amber = Gdk::RGBA("#ffb347");
  Gdk::RGBA red = Gdk::RGBA("#ff6464");
  std::string font_family = "Sans";
};

class MarineGauge : public Gtk::DrawingArea {
public:
  void apply_theme(const MarineTheme& theme);
  const MarineTheme& theme() const { return theme_; }

protected:
  using Context = Cairo::RefPtr<Cairo::Context>;

  MarineGauge(double width, double height);
  void set_design_height(double height);
  virtual void draw(const Context& cr) const = 0;

  double design_height() const { return height_; }

private:
  void draw_panel(const Context& cr, int width, int height) const;

  MarineTheme theme_;
  double width_;
  double height_;
};

enum class HeadingReference { true_north, magnetic_north };

class CompassGauge final : public MarineGauge {
public:
  CompassGauge();

  // Degrees clockwise from the selected north. Wraps into [0, 360).
  void set_heading_deg(std::optional<double> heading,
                       HeadingReference reference = HeadingReference::true_north);

private:
  void draw(const Context& cr) const override;

  std::optional<double> heading_;
  HeadingReference reference_ = HeadingReference::true_north;
};

class MarineAngleGauge : public MarineGauge {
public:
  // Negative is port (left), positive is starboard (right).
  void set_angle_deg(std::optional<double> angle);

  // Maximum magnitude of the displayed scale, in degrees (0 < limit <= 180).
  void set_limit_deg(double limit);

protected:
  enum class Kind { rudder, heel };
  explicit MarineAngleGauge(Kind kind);

private:
  void draw(const Context& cr) const override;

  Kind kind_;
  std::optional<double> angle_;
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
  // Levels use 0–100 percent. Finite values outside that range are clamped.
  void set_tanks(std::vector<TankLevel> tanks);

private:
  void draw(const Context& cr) const override;

  std::vector<TankLevel> tanks_;
};

class EngineGauge final : public CircularGauge {
public:
  enum class Instrument { rpm, oil_pressure, temperature };
  explicit EngineGauge(Instrument instrument);

  // Supply RPM, psi, or degrees Celsius according to instrument.
  void set_reading(std::optional<double> reading);
  void apply_theme(const MarineTheme& theme);

private:
  std::string format_major_label(int major_index, double major_value) const override;
  std::string format_value_readout(double value) const override;

  Instrument instrument_;
};

class ClockGauge final : public MarineGauge {
public:
  ClockGauge();

  // Supply the time of day in the host's chosen time zone and an optional date label.
  void set_time(std::optional<std::chrono::seconds> since_midnight, std::string date = {});

private:
  void draw(const Context& cr) const override;

  std::optional<std::chrono::seconds> time_;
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

class PowerFeedsGauge final : public MarineGauge {
public:
  PowerFeedsGauge();
  void set_feeds(PowerFeeds feeds);

private:
  void draw(const Context& cr) const override;

  PowerFeeds feeds_;
};

} // namespace gtk_gauges
