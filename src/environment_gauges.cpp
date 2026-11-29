#include "environment_gauges.hpp"
#include "marine_drawing.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <utility>

namespace gtk_gauges {
namespace {

using namespace drawing;
using Metric = EnvironmentalMetric;
using Accent = TimeSeriesChart::Accent;

struct MetricStyle {
  const char* title;
  const char* unit;
  double minimum_half_range;
  int decimals;
  Accent accent = Accent::blue;
};

MetricStyle metric_style(Metric metric) {
  switch (metric) {
    case Metric::air_temperature: return {"AIR TEMPERATURE", " °C", 0.5, 1, Accent::amber};
    case Metric::pressure: return {"AIR PRESSURE", " hPa", 0.5, 1};
    case Metric::humidity: return {"RELATIVE HUMIDITY", "%", 2, 1, Accent::green};
    case Metric::wind_speed: return {"WIND SPEED", " kn", 1, 1};
    case Metric::illuminance: return {"ILLUMINANCE", " lx", 50, 0, Accent::amber};
    case Metric::solar_radiation: return {"SOLAR RADIATION", " W/m²", 10, 0, Accent::amber};
    case Metric::depth: return {"DEPTH", " m", 0.5, 1};
    case Metric::sea_temperature: return {"SEA WATER TEMPERATURE", " °C", 0.5, 1};
    case Metric::tide_elevation: return {"TIDE ELEVATION", " m", 0.1, 2, Accent::green};
    case Metric::current_speed: return {"CURRENT SPEED", " kn", 0.1, 2};
    case Metric::current_direction: return {"CURRENT SET", "°", 5.0, 0, Accent::amber};
  }
  return {"", "", 0.1, 2};
}

bool valid_reading(Metric metric, double value) {
  if (!std::isfinite(value)) return false;
  switch (metric) {
    case Metric::air_temperature:
    case Metric::sea_temperature: return value >= -273.15;
    case Metric::tide_elevation:
    case Metric::current_direction: return true;
    case Metric::depth: return value >= 0;
    case Metric::pressure: return value > 0;
    case Metric::humidity: return value >= 0 && value <= 100;
    case Metric::wind_speed:
    case Metric::current_speed:
    case Metric::illuminance:
    case Metric::solar_radiation: return value >= 0;
  }
  return false;
}

using Unit = EnvironmentalUnit;
struct Conversion { double factor; double offset; const char* label; };

std::optional<Conversion> unit_conversion(Metric metric, Unit unit) {
  if (unit == Unit::native) return Conversion{1, 0, metric_style(metric).unit};
  if (metric == Metric::air_temperature || metric == Metric::sea_temperature) {
    if (unit == Unit::fahrenheit) return Conversion{1.8, 32, " °F"};
  } else if (metric == Metric::wind_speed || metric == Metric::current_speed) {
    if (unit == Unit::meters_per_second) return Conversion{1852.0 / 3600.0, 0, " m/s"};
    if (unit == Unit::kilometers_per_hour) return Conversion{1.852, 0, " km/h"};
  } else if (metric == Metric::depth || metric == Metric::tide_elevation) {
    if (unit == Unit::feet) return Conversion{1.0 / 0.3048, 0, " ft"};
  } else if (metric == Metric::pressure) {
    if (unit == Unit::kilopascals) return Conversion{0.1, 0, " kPa"};
    if (unit == Unit::inches_of_mercury) return Conversion{1.0 / 33.8638866667, 0, " inHg"};
  }
  return std::nullopt;
}

const char* depth_reference_text(DepthReference reference) {
  switch (reference) {
    case DepthReference::transducer: return "BELOW TRANSDUCER";
    case DepthReference::keel: return "BELOW KEEL";
    case DepthReference::waterline: return "BELOW WATERLINE";
    case DepthReference::unspecified: return "REFERENCE UNSPECIFIED";
  }
  return "REFERENCE UNSPECIFIED";
}

const Gdk::RGBA& accent_color(Accent accent, const MarineTheme& style) {
  if (accent == Accent::amber) return style.amber;
  if (accent == Accent::green) return style.green;
  return style.blue;
}

TimeSeriesChart::Options chart_options(Metric metric) {
  const auto style = metric_style(metric);
  using Scale = TimeSeriesChart::Scale;
  auto scale = Scale::automatic;
  if (metric == Metric::tide_elevation) scale = Scale::symmetric_zero;
  if (metric == Metric::current_direction) scale = Scale::bearing_degrees;
  return {std::string(style.title) + " HISTORY", style.unit, style.minimum_half_range,
          style.decimals, scale, style.accent, metric == Metric::depth,
          std::string(style.title) + " FORECAST"};
}

std::string time_label(std::optional<SolarEventsGauge::LocalTime> time) {
  if (!time) return "—";
  const std::chrono::hh_mm_ss hms{*time};
  char text[16];
  std::snprintf(text, sizeof(text), "%02d:%02d", static_cast<int>(hms.hours().count()),
                static_cast<int>(hms.minutes().count()));
  return text;
}

constexpr double full_circle = 2.0 * std::numbers::pi;

} // namespace

std::optional<double> convert_environmental_value(EnvironmentalMetric metric, EnvironmentalUnit unit,
                                                   double native_value) {
  const auto conversion = unit_conversion(metric, unit);
  if (!conversion || !valid_reading(metric, native_value)) return std::nullopt;
  if (metric == Metric::current_direction) return normalize_bearing(native_value);
  return finite(native_value * conversion->factor + conversion->offset);
}

EnvironmentalGauge::EnvironmentalGauge(EnvironmentalMetric metric)
    : MarineGauge(260, 160), metric_(metric) {
  set_accessible_name(metric_style(metric_).title);
}

void EnvironmentalGauge::set_reading(std::optional<double> reading) {
  set_measurement(Reading<double>::measured(reading));
}

void EnvironmentalGauge::set_measurement(Reading<double> reading) {
  if (replace_reading(reading_, validate_reading(reading, [this](double value) { return valid_reading(metric_, value); })))
    data_changed();
}

bool EnvironmentalGauge::set_display_unit(EnvironmentalUnit unit) {
  if (!unit_conversion(metric_, unit)) return false;
  unit_ = unit;
  queue_draw();
  return true;
}

void EnvironmentalGauge::set_depth_reference(DepthReference reference) {
  if (metric_ != Metric::depth) return;
  reference_ = depth_reference_text(reference);
  queue_draw();
}

void EnvironmentalGauge::set_tide_datum(std::string datum) {
  if (metric_ != Metric::tide_elevation) return;
  reference_ = datum.empty() ? "" : "DATUM " + std::move(datum);
  queue_draw();
}

void EnvironmentalGauge::draw(const Context& cr) const {
  const auto& s = theme();
  const auto style = metric_style(metric_);
  auto converted = reading_;
  if (converted.value) converted.value = convert_environmental_value(metric_, unit_, *converted.value);
  const auto status = reading_.value && !converted.value ? DataQuality::invalid : quality(converted);
  const auto readout = reading_text(converted, status, style.decimals, unit_conversion(metric_, unit_)->label);
  label(cr, s, style.title, {16, 25}, 14, s.text, Align::left, true, 228);
  label(cr, s, readout, {130, 91}, 34,
        status == DataQuality::valid ? accent_color(style.accent, s) : quality_color(s, status),
        Align::center, true, 228);
  label(cr, s, reference_, {130, 133}, 11, s.muted, Align::center, false, 228);
  set_accessible_readout(readout, status);
}

EnvironmentalChart::EnvironmentalChart(EnvironmentalMetric metric)
    : TimeSeriesChart(chart_options(metric)), metric_(metric) {
  using namespace std::chrono_literals;
  if (metric == Metric::tide_elevation || metric == Metric::current_speed || metric == Metric::current_direction) {
    set_window(2h);
    set_future_window(22h);
  } else {
    set_window(1h);
  }
}

bool EnvironmentalChart::set_display_unit(EnvironmentalUnit unit) {
  const auto conversion = unit_conversion(metric_, unit);
  if (!conversion) return false;
  if (unit == unit_) return true;
  unit_ = unit;
  set_display_units(conversion->label);
  clear_vertical_range();
  return true;
}

void EnvironmentalChart::set_depth_reference(DepthReference reference) {
  if (metric_ == Metric::depth) set_axis_reference(depth_reference_text(reference));
}

void EnvironmentalChart::set_tide_datum(std::string datum) {
  if (metric_ == Metric::tide_elevation)
    set_axis_reference(datum.empty() ? "" : "DATUM " + std::move(datum));
}

void EnvironmentalChart::set_direction_reference(HeadingReference reference) {
  if (metric_ == Metric::current_direction && valid_heading_reference(reference))
    set_axis_reference(reference == HeadingReference::true_north ? "SET TRUE" : "SET MAG");
}

std::optional<double> EnvironmentalChart::prepare_value(std::optional<double> value) const {
  if (value && valid_reading(metric_, *value)) return value;
  return std::nullopt;
}

std::optional<double> EnvironmentalChart::display_value(std::optional<double> value) const {
  if (!value || unit_ == Unit::native) return value;
  return convert_environmental_value(metric_, unit_, *value);
}

MoonPhaseGauge::MoonPhaseGauge() : MarineGauge(320, 220) { set_accessible_name("Moon phase"); }

void MoonPhaseGauge::set_phase(std::optional<double> phase) {
  set_phase_reading(Reading<double>::measured(phase));
}

void MoonPhaseGauge::set_phase_reading(Reading<double> phase) {
  phase_ = validate_reading(phase, [](double value) { return value >= 0 && value < 1; });
  data_changed();
}

void MoonPhaseGauge::draw(const Context& cr) const {
  const auto& s = theme();
  label(cr, s, "MOON PHASE", {16, 24}, 14, s.text, Align::left, true);
  constexpr Point center{160, 105};
  constexpr double radius = 52, k = 0.55228475;
  dot(cr, center, radius + 1, s.border);
  dot(cr, center, radius, s.face);
  const auto status = quality(phase_);
  if (!has_indicator(status)) {
    label(cr, s, quality_text(status), {160, 105}, 24, quality_color(s, status),
          Align::center, true, 100);
    set_accessible_readout({}, status);
    return;
  }

  const double phase = *phase_.value;
  const double cosine = std::cos(full_circle * phase);
  if (phase > 0.0) {
    cr->save();
    cr->translate(center.x, center.y);
    cr->begin_new_path();
    const bool waxing = phase <= 0.5;
    constexpr double half_pi = std::numbers::pi / 2.0;
    if (waxing) cr->arc(0, 0, radius, -half_pi, half_pi);
    else cr->arc_negative(0, 0, radius, -half_pi, -3.0 * half_pi);
    const double offset = (waxing ? 1.0 : -1.0) * radius * cosine;
    cr->curve_to(k * offset, radius, offset, k * radius, offset, 0);
    cr->curve_to(offset, -k * radius, k * offset, -radius, 0, -radius);
    cr->close_path();
    color(cr, s.text);
    cr->fill();
    cr->restore();
  }

  static constexpr std::array names{"New moon", "Waxing crescent", "First quarter",
      "Waxing gibbous", "Full moon", "Waning gibbous", "Last quarter", "Waning crescent"};
  const auto index = static_cast<std::size_t>(std::lround(phase * names.size())) % names.size();
  const auto name = names[index] + status_suffix(status);
  label(cr, s, name, {160, 177}, 16, quality_color(s, status), Align::center, true);
  set_accessible_readout(name, status);
  label(cr, s, number(50.0 * (1.0 - cosine)) + "% illuminated", {160, 200}, 12, s.muted);
}

SolarEventsGauge::SolarEventsGauge() : MarineGauge(320, 220) {
  set_accessible_name("Sunrise and sunset");
}

void SolarEventsGauge::set_events(std::optional<LocalTime> sunrise, std::optional<LocalTime> sunset,
                                 std::string date, Daylight daylight) {
  set_event_readings(Reading<LocalTime>::measured(sunrise), Reading<LocalTime>::measured(sunset),
                     std::move(date), daylight);
}

void SolarEventsGauge::set_event_readings(Reading<LocalTime> sunrise, Reading<LocalTime> sunset,
                                         std::string date, Daylight daylight) {
  const auto valid = [](LocalTime time) {
    return time >= LocalTime::zero() && time < std::chrono::hours{24};
  };
  sunrise_ = validate_reading(sunrise, valid);
  sunset_ = validate_reading(sunset, valid);
  date_ = std::move(date);
  daylight_ = daylight;
  data_changed();
}

void SolarEventsGauge::draw(const Context& cr) const {
  const auto& s = theme();
  label(cr, s, "SUNRISE & SUNSET", {16, 24}, 14, s.text, Align::left, true);
  label(cr, s, date_, {304, 24}, 11, s.muted, Align::right, false, 115);
  if (daylight_ == Daylight::polar_day || daylight_ == Daylight::polar_night) {
    const bool day = daylight_ == Daylight::polar_day;
    dot(cr, {160, 99}, 28, day ? s.amber : s.face);
    label(cr, s, day ? "POLAR DAY" : "POLAR NIGHT", {160, 155}, 18, s.text, Align::center, true);
    set_accessible_readout(day ? "Polar day" : "Polar night", DataQuality::valid);
    return;
  }

  label(cr, s, "SUNRISE", {76, 67}, 12, s.muted, Align::center, true);
  label(cr, s, "SUNSET", {244, 67}, 12, s.muted, Align::center, true);
  const auto rise_status = quality(sunrise_);
  const auto set_status = quality(sunset_);
  const auto present = [](const Reading<LocalTime>& time, DataQuality status) {
    return time.value ? time_label(time.value) + status_suffix(status) : quality_text(status);
  };
  const auto rise = present(sunrise_, rise_status), set = present(sunset_, set_status);
  label(cr, s, rise, {76, 104}, 29, rise_status == DataQuality::valid ? s.amber : quality_color(s, rise_status),
        Align::center, true, 132);
  label(cr, s, set, {244, 104}, 29, set_status == DataQuality::valid ? s.amber : quality_color(s, set_status),
        Align::center, true, 132);
  set_accessible_readout("Sunrise " + rise + ", sunset " + set, DataQuality::valid);
  constexpr double left = 24, right = 296, y = 165;
  line(cr, {left, y}, {right, y}, 4, s.border);
  const auto x = [=](LocalTime time) { return left + (right - left) * time.count() / 86400.0; };
  if (has_indicator(rise_status) && has_indicator(set_status)) {
    if (*sunrise_.value <= *sunset_.value) {
      line(cr, {x(*sunrise_.value), y}, {x(*sunset_.value), y}, 4, s.amber);
    } else {
      line(cr, {left, y}, {x(*sunset_.value), y}, 4, s.amber);
      line(cr, {x(*sunrise_.value), y}, {right, y}, 4, s.amber);
    }
  }
  if (has_indicator(rise_status)) dot(cr, {x(*sunrise_.value), y}, 4, s.amber);
  if (has_indicator(set_status)) dot(cr, {x(*sunset_.value), y}, 4, s.amber);
  label(cr, s, "00:00", {left, 193}, 11, s.muted, Align::left);
  label(cr, s, "LOCAL TIME", {160, 193}, 11, s.muted);
  label(cr, s, "24:00", {right, 193}, 11, s.muted, Align::right);
}

CurrentGauge::CurrentGauge() : MarineGauge(320, 220) {
  enable_static_layer();
  set_accessible_name("Current");
}

void CurrentGauge::set_current(std::optional<double> speed_kn, std::optional<double> set_deg,
                               HeadingReference reference) {
  set_current_readings(Reading<double>::measured(speed_kn), Reading<double>::measured(set_deg), reference);
}

void CurrentGauge::set_current_readings(Reading<double> speed_kn, Reading<double> set_deg,
                                        HeadingReference reference) {
  const bool speed_changed = replace_reading(speed_, nonnegative_reading(speed_kn));
  if (!valid_heading_reference(reference)) {
    if (replace_reading(set_deg_, {std::nullopt, set_deg.timestamp, DataQuality::invalid}) || speed_changed)
      data_changed();
    return;
  }
  const bool changed = replace_reading(set_deg_, bearing_reading(set_deg)) || reference != reference_;
  reference_ = reference;
  if (changed || speed_changed) data_changed();
}

bool CurrentGauge::set_speed_unit(EnvironmentalUnit unit) {
  if (!unit_conversion(Metric::current_speed, unit)) return false;
  speed_unit_ = unit;
  queue_draw();
  return true;
}

void CurrentGauge::draw_static(const Context& cr) const {
  const auto& s = theme();
  constexpr Point center{106, 124};
  label(cr, s, "CURRENT", {16, 24}, 14, s.text, Align::left, true);
  dot(cr, center, 66, s.border);
  dot(cr, center, 65, s.face);
  for (int mark = 0; mark < 360; mark += 15) {
    line(cr, polar(center, 61, mark), polar(center, mark % 90 == 0 ? 55 : 58, mark), 1.1, s.tick);
  }
  label(cr, s, "N", {106, 49}, 11, s.muted);
  label(cr, s, "E", {182, 124}, 11, s.muted);
  label(cr, s, "S", {106, 198}, 11, s.muted);
  label(cr, s, "W", {30, 124}, 11, s.muted);
}

void CurrentGauge::draw(const Context& cr) const {
  const auto& s = theme();
  constexpr Point center{106, 124};
  const auto status = quality(set_deg_);
  if (has_indicator(status)) arrow(cr, center, *set_deg_.value, 48, s.blue);
  dot(cr, center, 3.6, has_indicator(status) ? s.text : s.tick);

  auto speed = speed_;
  if (speed.value) speed.value = convert_environmental_value(Metric::current_speed, speed_unit_, *speed.value);
  const auto speed_status = speed_.value && !speed.value ? DataQuality::invalid : quality(speed);
  const auto readout = reading_text(speed, speed_status, 2, unit_conversion(Metric::current_speed, speed_unit_)->label);
  label(cr, s, readout, {247, 94}, 23, speed_status == DataQuality::valid ? s.blue : quality_color(s, speed_status),
        Align::center, true, 118);
  std::string bearing = quality_text(status);
  if (set_deg_.value) {
    char text[12];
    std::snprintf(text, sizeof(text), "%03d°", static_cast<int>(std::lround(*set_deg_.value)) % 360);
    bearing = text + status_suffix(status);
  }
  label(cr, s, bearing, {247, 132}, 19, quality_color(s, status), Align::center, true, 118);
  label(cr, s, reference_ == HeadingReference::true_north ? "SET TRUE" : "SET MAG",
        {247, 156}, 11, s.muted);
  set_accessible_readout("Speed " + readout + ", set " + bearing, DataQuality::valid);
}

} // namespace gtk_gauges
