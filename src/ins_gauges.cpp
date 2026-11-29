#include "ins_gauges.hpp"
#include "marine_drawing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace gtk_gauges {
namespace {

using namespace drawing;

constexpr double turn = 2.0 * std::numbers::pi;

void face(const Context& cr, const MarineTheme& style, Point center, double radius) {
  dot(cr, center, radius + 1.0, style.border);
  dot(cr, center, radius, style.face);
}


} // namespace

ArtificialHorizonGauge::ArtificialHorizonGauge() : MarineGauge(320, 270) {
  set_accessible_name("Artificial horizon");
}

void ArtificialHorizonGauge::set_attitude(AttitudeReading reading) {
  using Numeric = Reading<double>;
  set_attitude_readings({Numeric::measured(reading.roll_deg), Numeric::measured(reading.pitch_deg),
                         Numeric::measured(reading.heave_m)});
}

void ArtificialHorizonGauge::set_attitude_readings(AttitudeMeasurements reading) {
  reading.roll_deg = finite_reading(reading.roll_deg);
  if (reading.roll_deg.value) reading.roll_deg.value = normalize_relative(*reading.roll_deg.value);
  reading_ = {reading.roll_deg, validate_reading(reading.pitch_deg, [](double pitch) {
                 return std::abs(pitch) <= 90; }), finite_reading(reading.heave_m)};
  data_changed();
}

bool ArtificialHorizonGauge::set_scale(HorizonScale scale) {
  if (!(scale.roll_limit_deg >= 1 && scale.roll_limit_deg <= 180 &&
        scale.roll_tick_deg >= 1 && scale.roll_tick_deg <= scale.roll_limit_deg &&
        scale.pitch_spacing_deg >= 1 && scale.pitch_spacing_deg <= 90 &&
        scale.pitch_pixels_per_degree >= 0.05 && scale.pitch_pixels_per_degree <= 20 &&
        std::isfinite(scale.heave_limit_m) && scale.heave_limit_m > 0)) return false;
  scale_ = scale;
  queue_draw();
  return true;
}

void ArtificialHorizonGauge::draw(const Context& cr) const {
  const auto& s = theme();
  constexpr Point center{135, 134};
  constexpr double radius = 82;
  label(cr, s, "ARTIFICIAL HORIZON", {16, 24}, 14, s.text, Align::left, true);
  face(cr, s, center, radius);
  const auto roll_status = quality(reading_.roll_deg);
  const auto pitch_status = quality(reading_.pitch_deg);
  const auto heave_status = quality(reading_.heave_m);
  const bool valid = has_indicator(roll_status) && has_indicator(pitch_status);
  const auto roll = reading_.roll_deg.value;
  const auto pitch = reading_.pitch_deg.value;
  const auto heave = reading_.heave_m.value;
  const bool roll_limit = roll && std::abs(*roll) > scale_.roll_limit_deg;
  const bool pitch_limit = pitch && std::abs(*pitch) * scale_.pitch_pixels_per_degree > radius;
  const bool heave_limit = heave && std::abs(*heave) > scale_.heave_limit_m;
  if (valid) {
    cr->save();
    cr->arc(center.x, center.y, radius, 0, turn);
    cr->clip();
    cr->translate(center.x, center.y);
    cr->rotate(-*roll * std::numbers::pi / 180.0);

    const double horizon = *pitch * scale_.pitch_pixels_per_degree;
    color(cr, s.blue, 0.50);
    cr->rectangle(-radius, -radius, 2 * radius, std::clamp(horizon + radius, 0.0, 2 * radius));
    cr->fill();
    color(cr, s.panel, 0.67);
    const double lower = std::clamp(horizon, -radius, radius);
    cr->rectangle(-radius, lower, 2 * radius, radius - lower);
    cr->fill();
    if (!pitch_limit) line(cr, {-radius, horizon}, {radius, horizon}, 2.0, s.text);

    const int steps = static_cast<int>(90 / scale_.pitch_spacing_deg);
    for (int i = -steps; i <= steps; ++i) {
      const double mark = i * scale_.pitch_spacing_deg;
      const double y = horizon - scale_.pitch_pixels_per_degree * mark;
      if (i == 0 || std::abs(y) > radius) continue;
      const bool major = i % 2 == 0;
      const double half_width = major ? 24.0 : 10.0;
      line(cr, {-half_width, y}, {half_width, y}, major ? 1.2 : 0.8, s.text, 0.85);
      if (major) {
        label(cr, s, number(mark, 1), {-32, y}, 9, s.text, Align::right);
        label(cr, s, number(mark, 1), {32, y}, 9, s.text, Align::left);
      }
    }
    cr->restore();
  }

  const int roll_steps = static_cast<int>(std::ceil(scale_.roll_limit_deg / scale_.roll_tick_deg));
  for (int i = -roll_steps; i <= roll_steps; ++i) {
    const double mark = std::clamp(i * scale_.roll_tick_deg, -scale_.roll_limit_deg, scale_.roll_limit_deg);
    const bool major = i % 3 == 0 || std::abs(i) == roll_steps;
    line(cr, polar(center, 94, mark), polar(center, major ? 87 : 90, mark),
         major ? 1.8 : 1.0, s.tick);
    if (major && mark != 0) {
      label(cr, s, number(mark), polar(center, 106, mark), 9, s.muted);
    }
  }
  if (has_indicator(roll_status)) {
    const double mark = std::clamp(*roll, -scale_.roll_limit_deg, scale_.roll_limit_deg);
    line(cr, polar(center, 84, mark), polar(center, 97, mark), 3, roll_limit ? s.red : s.amber);
  }
  line(cr, {100, 134}, {123, 134}, 2.8, s.amber);
  line(cr, {147, 134}, {170, 134}, 2.8, s.amber);
  dot(cr, center, 3.2, s.amber);
  if (!valid) label(cr, s, "ATTITUDE —", {135, 156}, 11, s.muted);

  label(cr, s, "HEAVE", {264, 76}, 11, s.muted, Align::center, true);
  const auto heave_text = reading_text(reading_.heave_m, heave_status, 2, " m") + (heave_limit ? " LIMIT" : "");
  label(cr, s, heave_text, {264, 103}, 18, heave_limit ? s.amber : quality_color(s, heave_status),
        Align::center, true, 90);
  line(cr, {264, 131}, {264, 192}, 2, s.border);
  line(cr, {257, 161.5}, {271, 161.5}, 1.6, s.tick);
  if (has_indicator(heave_status)) {
    const double limit = scale_.heave_limit_m;
    const double offset = std::clamp(*heave, -limit, limit) / limit * 30.5;
    dot(cr, {264, 161.5 - offset}, 4.5, heave_limit ? s.amber : s.green);
  }
  label(cr, s, "±" + number(scale_.heave_limit_m, 1) + " m", {264, 205}, 10, s.muted);

  label(cr, s, "ROLL", {22, 242}, 11, s.muted, Align::left, true);
  const auto roll_text = reading_text(reading_.roll_deg, roll_status, 1, "°") + (roll_limit ? " LIMIT" : "");
  label(cr, s, roll_text, {136, 242}, 18, roll_limit ? s.amber : quality_color(s, roll_status),
        Align::right, true, 82);
  label(cr, s, "PITCH", {176, 242}, 11, s.muted, Align::left, true);
  const auto pitch_text = reading_text(reading_.pitch_deg, pitch_status, 1, "°") + (pitch_limit ? " LIMIT" : "");
  label(cr, s, pitch_text, {298, 242}, 18, pitch_limit ? s.amber : quality_color(s, pitch_status),
        Align::right, true, 82);
  set_accessible_readout("Roll " + roll_text + ", pitch " + pitch_text + ", heave " + heave_text,
                         DataQuality::valid);
}

WaveDirectionGauge::WaveDirectionGauge() : MarineGauge(320, 270) {
  enable_static_layer();
  set_accessible_name("Wave direction");
}

void WaveDirectionGauge::set_direction_deg(std::optional<double> from_deg, std::optional<double> confidence_percent) {
  set_direction_readings(Reading<double>::measured(from_deg), Reading<double>::measured(confidence_percent));
}

void WaveDirectionGauge::set_direction_readings(Reading<double> from_deg, Reading<double> confidence) {
  from_deg_ = bearing_reading(from_deg);
  confidence_ = percent_reading(confidence);
  data_changed();
}

void WaveDirectionGauge::draw(const Context& cr) const {
  const auto& s = theme();
  constexpr Point center{160, 134};
  const auto status = quality(from_deg_);
  const auto confidence_status = quality(confidence_);
  const auto confidence = "CONF " + reading_text(confidence_, confidence_status, 0, "%");
  label(cr, s, confidence, {304, 24}, 11,
        confidence_status == DataQuality::valid ? s.muted : quality_color(s, confidence_status),
        Align::right, false, 122);
  if (has_indicator(status)) arrow(cr, center, *from_deg_.value, 64, s.blue);
  cr->move_to(160, 123);
  cr->line_to(166, 135);
  cr->line_to(164, 144);
  cr->line_to(156, 144);
  cr->line_to(154, 135);
  cr->close_path();
  color(cr, s.text);
  cr->fill();

  static constexpr std::array sectors{"BOW", "STBD BOW", "STBD BEAM", "STBD QUARTER",
                                      "STERN", "PORT QUARTER", "PORT BEAM", "PORT BOW"};
  const int rounded = from_deg_.value ? static_cast<int>(std::lround(*from_deg_.value)) % 360 : 0;
  const auto readout = from_deg_.value ? std::to_string(rounded) + "° REL" + status_suffix(status) : quality_text(status);
  label(cr, s, readout, {16, 248}, 17, quality_color(s, status), Align::left, true, 142);
  set_accessible_readout(readout + " " + confidence, status);
  const int sector = from_deg_.value ? static_cast<int>((*from_deg_.value + 22.5) / 45.0) % 8 : 0;
  label(cr, s, has_indicator(status) ? std::string("FROM ") + sectors[sector] : "FROM —",
        {304, 248}, 12, s.blue, Align::right, true);
}

void WaveDirectionGauge::draw_static(const Context& cr) const {
  const auto& s = theme();
  constexpr Point center{160, 134};
  label(cr, s, "WAVE DIRECTION", {16, 24}, 14, s.text, Align::left, true);
  face(cr, s, center, 79);
  for (int r : {26, 52}) {
    color(cr, s.border);
    cr->arc(center.x, center.y, r, 0, turn);
    cr->set_line_width(1.1);
    cr->stroke();
  }
  line(cr, {88, 134}, {232, 134}, 1, s.border);
  line(cr, {160, 62}, {160, 206}, 1, s.border);
  for (int bearing = 0; bearing < 360; bearing += 10) {
    const bool cardinal = bearing % 90 == 0;
    line(cr, polar(center, 75, bearing), polar(center, cardinal ? 67 : 71, bearing),
         cardinal ? 1.7 : 1.0, s.tick);
  }
  label(cr, s, "BOW", {160, 44}, 10, s.muted);
  label(cr, s, "PORT", {58, 134}, 10, s.muted);
  label(cr, s, "STBD", {262, 134}, 10, s.muted);
  label(cr, s, "STERN", {160, 225}, 10, s.muted);
}

RateOfTurnGauge::RateOfTurnGauge() : MarineGauge(320, 270) {
  enable_static_layer();
  set_accessible_name("Rate of turn");
}

void RateOfTurnGauge::set_rate_deg_per_min(std::optional<double> rate) {
  set_rate_reading(Reading<double>::measured(rate));
}

void RateOfTurnGauge::set_rate_reading(Reading<double> rate) {
  rate_ = finite_reading(rate);
  data_changed();
}

void RateOfTurnGauge::set_limit_deg_per_min(double limit) {
  if (!std::isfinite(limit) || limit <= 0.0 || limit == limit_) return;
  limit_ = limit;
  invalidate_static();
}

void RateOfTurnGauge::draw_static(const Context& cr) const {
  const auto& s = theme();
  constexpr Point hub{160, 174};
  label(cr, s, "RATE OF TURN", {16, 24}, 14, s.text, Align::left, true);
  label(cr, s, "PORT", {16, 56}, 12, s.port, Align::left, true);
  label(cr, s, "STBD", {304, 56}, 12, s.starboard, Align::right, true);

  cr->begin_new_path();
  cr->arc(hub.x, hub.y, 112, std::numbers::pi, turn);
  cr->close_path();
  color(cr, s.face);
  cr->fill_preserve();
  color(cr, s.border);
  cr->set_line_width(1.4);
  cr->stroke();

  for (int tick = -15; tick <= 15; ++tick) {
    const bool major = tick % 5 == 0;
    const double angle = tick * 6.0;
    const auto& accent = tick < 0 ? s.port : tick > 0 ? s.starboard : s.text;
    line(cr, polar(hub, 109, angle), polar(hub, major ? 96 : 103, angle),
         major ? 2.2 : 1.1, major ? accent : s.tick);
    if (major) {
      const double magnitude = limit_ * (std::abs(tick) / 15.0);
      label(cr, s, number(magnitude, magnitude < 10.0 && magnitude > 0.0 ? 1 : 0),
            polar(hub, 79, angle), 11, s.muted, Align::center, false, 40);
    }
  }
}

void RateOfTurnGauge::draw(const Context& cr) const {
  const auto& s = theme();
  constexpr Point hub{160, 174};
  const auto status = quality(rate_);
  const bool limited = rate_.value && std::abs(*rate_.value) > limit_;
  if (has_indicator(status)) {
    const double angle = 90.0 * (std::clamp(*rate_.value, -limit_, limit_) / limit_);
    line(cr, hub, polar(hub, 70, angle), 4.0, limited ? s.amber : s.blue);
  }
  dot(cr, hub, 7.5, has_indicator(status) ? s.text : s.tick);
  const auto readout = reading_text(rate_, status, 2, " °/min") + (limited ? " LIMIT" : "");
  label(cr, s, readout, {160, 213}, 26, limited ? s.amber : quality_color(s, status),
        Align::center, true, 270);
  set_accessible_readout(readout, status);
  if (has_indicator(status)) {
    const char* direction = *rate_.value < -0.005 ? "TURNING PORT" :
                            *rate_.value > 0.005 ? "TURNING STBD" : "STEADY";
    label(cr, s, direction, {160, 242}, 11, s.muted, Align::center, true);
  }
}

} // namespace gtk_gauges
