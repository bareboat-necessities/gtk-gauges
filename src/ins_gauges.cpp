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

std::string reading_text(std::optional<double> reading, int decimals, const char* unit) {
  return reading ? number(*reading, decimals) + unit : "—";
}

void face(const Context& cr, const MarineTheme& style, Point center, double radius) {
  dot(cr, center, radius + 1.0, style.border);
  dot(cr, center, radius, style.face);
}

void arrow(const Context& cr, Point origin, double bearing, double length,
           const Gdk::RGBA& accent) {
  const auto tip = polar(origin, length, bearing);
  line(cr, origin, tip, 3.5, accent);
  line(cr, tip, polar(tip, 10, bearing + 150.0), 3.0, accent);
  line(cr, tip, polar(tip, 10, bearing - 150.0), 3.0, accent);
}

} // namespace

ArtificialHorizonGauge::ArtificialHorizonGauge() : MarineGauge(320, 270) {}

void ArtificialHorizonGauge::set_attitude(AttitudeReading reading) {
  reading_ = {drawing::finite(reading.roll_deg), drawing::finite(reading.pitch_deg),
              drawing::finite(reading.heave_m)};
  queue_draw();
}

void ArtificialHorizonGauge::draw(const Context& cr) const {
  const auto& s = theme();
  constexpr Point center{135, 134};
  constexpr double radius = 82;
  label(cr, s, "ARTIFICIAL HORIZON", {16, 24}, 14, s.text, Align::left, true);
  face(cr, s, center, radius);
  const bool valid = reading_.roll_deg && reading_.pitch_deg;
  if (valid) {
    const double roll = std::remainder(*reading_.roll_deg, 360.0);
    const double pitch = std::clamp(*reading_.pitch_deg, -90.0, 90.0);
    cr->save();
    cr->arc(center.x, center.y, radius, 0, turn);
    cr->clip();
    cr->translate(center.x, center.y);
    cr->rotate(-roll * std::numbers::pi / 180.0);

    const double horizon = pitch * 2.3;
    color(cr, s.blue, 0.50);
    cr->rectangle(-radius, -radius, 2 * radius, std::clamp(horizon + radius, 0.0, 2 * radius));
    cr->fill();
    color(cr, s.panel, 0.67);
    const double lower = std::clamp(horizon, -radius, radius);
    cr->rectangle(-radius, lower, 2 * radius, radius - lower);
    cr->fill();
    line(cr, {-radius, horizon}, {radius, horizon}, 2.0, s.text);

    for (int mark = -90; mark <= 90; mark += 5) {
      const double y = horizon - 2.3 * mark;
      if (mark == 0 || std::abs(y) > radius) continue;
      const bool major = mark % 10 == 0;
      const double half_width = major ? 24.0 : 10.0;
      line(cr, {-half_width, y}, {half_width, y}, major ? 1.2 : 0.8, s.text, 0.85);
      if (major) {
        label(cr, s, std::to_string(mark), {-32, y}, 9, s.text, Align::right);
        label(cr, s, std::to_string(mark), {32, y}, 9, s.text, Align::left);
      }
    }
    cr->restore();
  }

  for (int mark = -60; mark <= 60; mark += 10) {
    const bool major = mark % 30 == 0;
    line(cr, polar(center, 94, mark), polar(center, major ? 87 : 90, mark),
         major ? 1.8 : 1.0, s.tick);
    if (major && mark != 0) {
      label(cr, s, std::to_string(mark), polar(center, 106, mark), 9, s.muted);
    }
  }
  if (valid) {
    const double mark = std::clamp(std::remainder(*reading_.roll_deg, 360.0), -60.0, 60.0);
    line(cr, polar(center, 84, mark), polar(center, 97, mark), 3, s.amber);
  }
  line(cr, {100, 134}, {123, 134}, 2.8, s.amber);
  line(cr, {147, 134}, {170, 134}, 2.8, s.amber);
  dot(cr, center, 3.2, s.amber);
  if (!valid) label(cr, s, "ATTITUDE —", {135, 156}, 11, s.muted);

  label(cr, s, "HEAVE", {264, 76}, 11, s.muted, Align::center, true);
  const auto heave = reading_.heave_m;
  label(cr, s, reading_text(heave, 2, " m"), {264, 103}, 18, s.text, Align::center, true, 90);
  line(cr, {264, 131}, {264, 192}, 2, s.border);
  line(cr, {257, 161.5}, {271, 161.5}, 1.6, s.tick);
  if (heave) {
    const double offset = std::clamp(*heave, -1.0, 1.0) * 30.5;
    dot(cr, {264, 161.5 - offset}, 4.5, s.green);
  }
  label(cr, s, "±1 m", {264, 205}, 10, s.muted);

  label(cr, s, "ROLL", {22, 242}, 11, s.muted, Align::left, true);
  label(cr, s, reading_text(reading_.roll_deg, 1, "°"), {136, 242}, 18, s.text, Align::right, true, 72);
  label(cr, s, "PITCH", {176, 242}, 11, s.muted, Align::left, true);
  label(cr, s, reading_text(reading_.pitch_deg, 1, "°"), {298, 242}, 18, s.text, Align::right, true, 72);
}

WaveDirectionGauge::WaveDirectionGauge() : MarineGauge(320, 270) {}

void WaveDirectionGauge::set_direction_deg(std::optional<double> from_deg,
                                          std::optional<double> confidence_percent) {
  from_deg_ = drawing::finite(from_deg);
  if (from_deg_) {
    *from_deg_ = std::fmod(*from_deg_, 360.0);
    if (*from_deg_ < 0.0) *from_deg_ += 360.0;
  }
  confidence_ = drawing::percent(confidence_percent);
  queue_draw();
}

void WaveDirectionGauge::draw(const Context& cr) const {
  const auto& s = theme();
  constexpr Point center{160, 134};
  label(cr, s, "WAVE DIRECTION", {16, 24}, 14, s.text, Align::left, true);
  label(cr, s, confidence_ ? "CONF " + number(*confidence_) + "%" : "CONF —",
        {304, 24}, 11, s.muted, Align::right);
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
  if (from_deg_) arrow(cr, center, *from_deg_, 64, s.blue);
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
  const int rounded = from_deg_ ? static_cast<int>(std::lround(*from_deg_)) % 360 : 0;
  label(cr, s, from_deg_ ? std::to_string(rounded) + "° REL" : "—",
        {16, 248}, 17, s.text, Align::left, true);
  const int sector = from_deg_ ? static_cast<int>((*from_deg_ + 22.5) / 45.0) % 8 : 0;
  label(cr, s, from_deg_ ? std::string("FROM ") + sectors[sector] : "FROM —",
        {304, 248}, 12, s.blue, Align::right, true);
}

RateOfTurnGauge::RateOfTurnGauge() : MarineGauge(320, 270) {}

void RateOfTurnGauge::set_rate_deg_per_min(std::optional<double> rate) {
  rate_ = drawing::finite(rate);
  queue_draw();
}

void RateOfTurnGauge::set_limit_deg_per_min(double limit) {
  if (!std::isfinite(limit) || limit <= 0.0) return;
  limit_ = limit;
  queue_draw();
}

void RateOfTurnGauge::draw(const Context& cr) const {
  const auto& s = theme();
  constexpr Point hub{160, 174};
  label(cr, s, "RATE OF TURN", {16, 24}, 14, s.text, Align::left, true);
  label(cr, s, "PORT", {16, 56}, 12, s.red, Align::left, true);
  label(cr, s, "STBD", {304, 56}, 12, s.green, Align::right, true);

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
    const auto& accent = tick < 0 ? s.red : tick > 0 ? s.green : s.text;
    line(cr, polar(hub, 109, angle), polar(hub, major ? 96 : 103, angle),
         major ? 2.2 : 1.1, major ? accent : s.tick);
    if (major) {
      const double magnitude = limit_ * (std::abs(tick) / 15.0);
      label(cr, s, number(magnitude, magnitude < 10.0 && magnitude > 0.0 ? 1 : 0),
            polar(hub, 79, angle), 11, s.muted, Align::center, false, 40);
    }
  }
  if (rate_) {
    const double angle = 90.0 * (std::clamp(*rate_, -limit_, limit_) / limit_);
    line(cr, hub, polar(hub, 70, angle), 4.0, s.blue);
  }
  dot(cr, hub, 7.5, rate_ ? s.text : s.tick);
  label(cr, s, reading_text(rate_, 2, " °/min"), {160, 213}, 26, s.text, Align::center, true, 270);
  if (rate_) {
    const char* direction = *rate_ < -0.005 ? "TURNING PORT" :
                            *rate_ > 0.005 ? "TURNING STBD" : "STEADY";
    label(cr, s, direction, {160, 242}, 11, s.muted, Align::center, true);
  }
}

} // namespace gtk_gauges
