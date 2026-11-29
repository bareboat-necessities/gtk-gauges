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

std::optional<double> valid_reading(Metric metric, std::optional<double> value) {
  value = drawing::finite(value);
  if (!value) return std::nullopt;
  if (metric == Metric::current_direction) {
    double bearing = std::fmod(*value, 360.0);
    if (bearing < 0.0) bearing += 360.0;
    return bearing;
  }
  if (metric == Metric::air_temperature || metric == Metric::sea_temperature ||
      metric == Metric::tide_elevation) return value;
  if (*value < 0.0 || (metric == Metric::humidity && *value > 100.0)) return std::nullopt;
  return value;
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

std::optional<SolarEventsGauge::LocalTime> local_time(std::optional<SolarEventsGauge::LocalTime> time) {
  using namespace std::chrono;
  if (time && (*time < seconds::zero() || *time >= hours{24})) time.reset();
  return time;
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

EnvironmentalGauge::EnvironmentalGauge(EnvironmentalMetric metric)
    : MarineGauge(260, 160), metric_(metric) {}

void EnvironmentalGauge::set_reading(std::optional<double> reading) {
  reading_ = valid_reading(metric_, reading);
  queue_draw();
}

void EnvironmentalGauge::draw(const Context& cr) const {
  const auto& s = theme();
  const auto style = metric_style(metric_);
  label(cr, s, style.title, {16, 25}, 14, s.text, Align::left, true, 228);
  label(cr, s, reading_ ? number(*reading_, style.decimals) + style.unit : "—",
        {130, 91}, 34, accent_color(style.accent, s), Align::center, true, 228);
}

EnvironmentalChart::EnvironmentalChart(EnvironmentalMetric metric)
    : TimeSeriesChart(chart_options(metric)), metric_(metric) {
  using namespace std::chrono_literals;
  set_window(metric == Metric::tide_elevation ? 24h : 1h);
}

std::optional<double> EnvironmentalChart::prepare_value(std::optional<double> value) const {
  return valid_reading(metric_, value);
}

MoonPhaseGauge::MoonPhaseGauge() : MarineGauge(320, 220) {}

void MoonPhaseGauge::set_phase(std::optional<double> cycle_fraction) {
  phase_ = drawing::finite(cycle_fraction);
  if (phase_ && (*phase_ < 0.0 || *phase_ >= 1.0)) phase_.reset();
  queue_draw();
}

void MoonPhaseGauge::draw(const Context& cr) const {
  const auto& s = theme();
  label(cr, s, "MOON PHASE", {16, 24}, 14, s.text, Align::left, true);
  constexpr Point center{160, 105};
  constexpr double radius = 52, k = 0.55228475;
  dot(cr, center, radius + 1, s.border);
  dot(cr, center, radius, s.face);
  if (!phase_) {
    label(cr, s, "—", {160, 105}, 24, s.muted);
    return;
  }

  const double phase = *phase_;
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
  label(cr, s, names[index], {160, 177}, 16, s.text, Align::center, true);
  label(cr, s, number(50.0 * (1.0 - cosine)) + "% illuminated", {160, 200}, 12, s.muted);
}

SolarEventsGauge::SolarEventsGauge() : MarineGauge(320, 220) {}

void SolarEventsGauge::set_events(std::optional<LocalTime> sunrise, std::optional<LocalTime> sunset,
                                 std::string date, Daylight daylight) {
  sunrise_ = local_time(sunrise);
  sunset_ = local_time(sunset);
  date_ = std::move(date);
  daylight_ = daylight;
  queue_draw();
}

void SolarEventsGauge::draw(const Context& cr) const {
  const auto& s = theme();
  label(cr, s, "SUNRISE & SUNSET", {16, 24}, 14, s.text, Align::left, true);
  label(cr, s, date_, {304, 24}, 11, s.muted, Align::right, false, 115);
  if (daylight_ != Daylight::events) {
    const bool day = daylight_ == Daylight::polar_day;
    dot(cr, {160, 99}, 28, day ? s.amber : s.face);
    label(cr, s, day ? "POLAR DAY" : "POLAR NIGHT", {160, 155}, 18, s.text, Align::center, true);
    return;
  }

  label(cr, s, "SUNRISE", {76, 67}, 12, s.muted, Align::center, true);
  label(cr, s, "SUNSET", {244, 67}, 12, s.muted, Align::center, true);
  label(cr, s, time_label(sunrise_), {76, 104}, 29, s.amber, Align::center, true);
  label(cr, s, time_label(sunset_), {244, 104}, 29, s.amber, Align::center, true);
  constexpr double left = 24, right = 296, y = 165;
  line(cr, {left, y}, {right, y}, 4, s.border);
  const auto x = [=](LocalTime time) { return left + (right - left) * time.count() / 86400.0; };
  if (sunrise_ && sunset_) {
    if (*sunrise_ <= *sunset_) {
      line(cr, {x(*sunrise_), y}, {x(*sunset_), y}, 4, s.amber);
    } else {
      line(cr, {left, y}, {x(*sunset_), y}, 4, s.amber);
      line(cr, {x(*sunrise_), y}, {right, y}, 4, s.amber);
    }
  }
  if (sunrise_) dot(cr, {x(*sunrise_), y}, 4, s.amber);
  if (sunset_) dot(cr, {x(*sunset_), y}, 4, s.amber);
  label(cr, s, "00:00", {left, 193}, 11, s.muted, Align::left);
  label(cr, s, "LOCAL TIME", {160, 193}, 11, s.muted);
  label(cr, s, "24:00", {right, 193}, 11, s.muted, Align::right);
}

CurrentGauge::CurrentGauge() : MarineGauge(320, 220) {}

void CurrentGauge::set_current(std::optional<double> speed_kn, std::optional<double> set_deg,
                               HeadingReference reference) {
  speed_ = valid_reading(Metric::current_speed, speed_kn);
  set_deg_ = drawing::finite(set_deg);
  if (set_deg_) {
    *set_deg_ = std::fmod(*set_deg_, 360.0);
    if (*set_deg_ < 0.0) *set_deg_ += 360.0;
  }
  reference_ = reference;
  queue_draw();
}

void CurrentGauge::draw(const Context& cr) const {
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
  if (set_deg_) arrow(cr, center, *set_deg_, 48, s.blue);
  dot(cr, center, 3.6, set_deg_ ? s.text : s.tick);
  label(cr, s, speed_ ? number(*speed_, 2) + " kn" : "—",
        {247, 94}, 23, s.blue, Align::center, true, 118);
  std::string bearing = "—";
  if (set_deg_) {
    char text[12];
    std::snprintf(text, sizeof(text), "%03d°", static_cast<int>(std::lround(*set_deg_)) % 360);
    bearing = text;
  }
  label(cr, s, bearing, {247, 132}, 19, s.text, Align::center, true);
  label(cr, s, reference_ == HeadingReference::true_north ? "SET TRUE" : "SET MAG",
        {247, 156}, 11, s.muted);
}

} // namespace gtk_gauges
