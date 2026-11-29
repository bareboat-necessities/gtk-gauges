#pragma once

#include "circular_gauge.hpp"

#include <gtkmm/box.h>
#include <gtkmm/label.h>

namespace gtk_gauges {

// LVGL-ish theme bundle for the demo
struct SailTheme {
  CircularGauge::Theme gauge;
  Gdk::RGBA panel_bg = Gdk::RGBA("#0b0e12");

  // Zone colors
  Gdk::RGBA accent_red   = Gdk::RGBA("#ff3b30");
  Gdk::RGBA accent_green = Gdk::RGBA("#34c759");

  // "No-go" should be a usual caution color (not red)
  Gdk::RGBA accent_no_go = Gdk::RGBA("#ff9f0a"); // amber
};

// Apparent wind angle: -180..+180 (port -, starboard +).
class WindAngleGauge final : public CircularGauge {
public:
  WindAngleGauge();

  void set_angle_deg(double degrees);
  void set_angle_reading(Reading<double> degrees);
  void set_speed_kn(double knots);
  void set_speed_reading(Reading<double> knots);
  const Reading<double>& speed_reading() const { return speed_kn_; }

  using CircularGauge::apply_theme;
  void apply_theme(const CircularGauge::Theme& theme);

protected:
  double value_to_angle_rad(double v) const override;
  std::string format_major_label(int major_index, double major_value) const override;
  DataQuality readout_quality() const override;
  std::string readout_text(DataQuality quality) const override;

private:
  void apply_geometry_overrides_();

  Reading<double> speed_kn_;
};

// Wind speed gauge: standard arc gauge
class WindSpeedGauge final : public CircularGauge {
public:
  WindSpeedGauge();
  void set_speed_kn(double kn) { set_value(kn); }

  using CircularGauge::apply_theme;
  void apply_theme(const CircularGauge::Theme& theme);

private:
  bool accepts_value(double value) const override;
  void apply_geometry_overrides_();
};

class WindInstrumentPanel final : public Gtk::Box {
public:
  WindInstrumentPanel();

  void apply_theme(const SailTheme& t);
  void apply_theme(const GaugeTheme& theme);
  void set_wind(double awa_deg, double aws_kn);
  void set_wind_readings(Reading<double> angle, Reading<double> speed);
  void set_stale_timeout(ReadingClock::duration timeout);
  void set_refresh_scheduler(std::shared_ptr<RefreshScheduler> scheduler);
  void set_refresh_intervals(ReadingClock::duration angle, ReadingClock::duration speed);
  void refresh(ReadingClock::time_point now = ReadingClock::now());

private:
  WindAngleGauge angle_;
  WindSpeedGauge speed_;

  void snapshot_vfunc(const Glib::RefPtr<Gtk::Snapshot>& snapshot) override;
  class Readout : public GaugeWidget {
  public:
    Readout(const WindAngleGauge& angle, const WindSpeedGauge& speed);
    void update() { data_changed(); }
    void apply(const GaugeTheme& theme) { set_palette(theme); }
  private:
    void draw(const Context& cr, int width, int height);
    const WindAngleGauge& angle_;
    const WindSpeedGauge& speed_;
  };

  Readout readout_{angle_, speed_};
  SailTheme theme_;
};

} // namespace gtk_gauges

using gtk_gauges::SailTheme;
using gtk_gauges::WindAngleGauge;
using gtk_gauges::WindInstrumentPanel;
using gtk_gauges::WindSpeedGauge;
