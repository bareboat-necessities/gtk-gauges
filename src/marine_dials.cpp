#include "marine_gauges.hpp"
#include "marine_drawing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <utility>

namespace gtk_gauges {
namespace {

using namespace drawing;

constexpr Point dial_center{160.0, 145.0};

void draw_dial_face(const Context& cr, const MarineTheme& theme, Point center, double radius) {
  dot(cr, center, radius, theme.border);
  dot(cr, center, radius - 1.0, theme.face);
}

} // namespace

MarineGauge::MarineGauge(double width, double height) : width_(width), height_(height) {
  set_content_width(160);
  set_design_height(height);
  set_draw_func(sigc::mem_fun(*this, &MarineGauge::draw_panel));
}

void MarineGauge::apply_theme(const MarineTheme& theme) {
  theme_ = theme;
  queue_draw();
}

void MarineGauge::set_design_height(double height) {
  height_ = height;
  set_content_height(static_cast<int>(std::ceil(get_content_width() * height / width_)));
}

void MarineGauge::draw_panel(const Context& cr, int width, int height) const {
  if (width <= 0 || height <= 0) return;

  const double scale = std::min(width / width_, height / height_);
  cr->save();
  drawing::rounded_rect(cr, 0.5, 0.5, width - 1.0, height - 1.0,
                        std::min({10.0, (width - 1.0) / 2.0, (height - 1.0) / 2.0}));
  drawing::color(cr, theme_.panel);
  cr->fill_preserve();
  drawing::color(cr, theme_.border);
  cr->set_line_width(1.0);
  cr->stroke();
  cr->translate((width - width_ * scale) / 2.0, (height - height_ * scale) / 2.0);
  cr->scale(scale, scale);
  draw(cr);
  cr->restore();
}

CompassGauge::CompassGauge() : MarineGauge(320.0, 250.0) {}

void CompassGauge::set_heading_deg(std::optional<double> heading, HeadingReference reference) {
  heading_ = drawing::finite(heading);
  if (heading_) {
    *heading_ = std::fmod(*heading_, 360.0);
    if (*heading_ < 0.0) *heading_ += 360.0;
  }
  reference_ = reference;
  queue_draw();
}

void CompassGauge::draw(const Context& cr) const {
  const auto& style = theme();
  label(cr, style, "COMPASS", {16, 24}, 14, style.text, Align::left, true);
  label(cr, style, reference_ == HeadingReference::true_north ? "TRUE" : "MAG",
        {304, 24}, 13, style.muted, Align::right);

  draw_dial_face(cr, style, dial_center, 94.0);
  const double heading = heading_.value_or(0.0);
  for (int bearing = 0; bearing < 360; bearing += 5) {
    const bool major = bearing % 30 == 0;
    const double angle = bearing - heading;
    line(cr, polar(dial_center, 88.0, angle),
         polar(dial_center, major ? 76.0 : 82.0, angle),
         major ? 2.0 : 1.0, style.tick, heading_ ? 1.0 : 0.55);
  }

  const std::array<std::string, 4> cardinals{"N", "E", "S", "W"};
  const std::array<Gdk::RGBA, 4> accents{style.red, style.text, style.blue, style.text};
  for (std::size_t i = 0; i < cardinals.size(); ++i) {
    const auto at = polar(dial_center, 58.0, 90.0 * i - heading);
    rounded_rect(cr, at.x - 15.0, at.y - 15.0, 30.0, 30.0, 5.0);
    color(cr, accents[i], i % 2 == 0 ? 0.20 : 0.09);
    cr->fill();
    label(cr, style, cardinals[i], at, 16, heading_ ? accents[i] : style.muted, Align::center, true);
  }

  std::string readout = "—";
  if (heading_) {
    char degrees[10];
    std::snprintf(degrees, sizeof(degrees), "%03ld°", std::lround(heading) % 360L);
    readout = degrees;
  }
  label(cr, style, readout, dial_center, 29, style.text, Align::center, true);
  line(cr, {154, 46}, {160, 52}, 2.5, style.text);
  line(cr, {160, 52}, {166, 46}, 2.5, style.text);
}

MarineAngleGauge::MarineAngleGauge(Kind kind)
    : MarineGauge(320.0, 250.0), kind_(kind) {}

void MarineAngleGauge::set_angle_deg(std::optional<double> angle) {
  angle_ = drawing::finite(angle);
  queue_draw();
}

void MarineAngleGauge::set_limit_deg(double limit) {
  if (!std::isfinite(limit) || limit <= 0.0 || limit > 180.0) return;
  limit_ = limit;
  queue_draw();
}

void MarineAngleGauge::draw(const Context& cr) const {
  const auto& style = theme();
  const bool rudder = kind_ == Kind::rudder;
  const auto& accent = rudder ? style.blue : style.amber;
  constexpr Point pivot{160.0, 86.0};

  label(cr, style, rudder ? "RUDDER" : "HEEL", {16, 24}, 14, style.text, Align::left, true);
  const auto readout = angle_ ? number(*angle_, 1) + "°" : "—";
  label(cr, style, readout, {304, 24}, 22, style.text, Align::right, true, 130.0);

  for (int tick = -9; tick <= 9; ++tick) {
    const bool major = tick % 3 == 0;
    const double visual_angle = 180.0 - tick * (53.0 / 9.0);
    line(cr, polar(pivot, 128.0, visual_angle),
         polar(pivot, major ? 113.0 : 121.0, visual_angle), major ? 2.4 : 1.5, style.tick);
    if (major && tick != 0) {
      const auto at = polar(pivot, 148.0, visual_angle);
      const double value = limit_ * tick / 9.0;
      int decimals = 0;
      while (decimals < 3 && std::abs(value) * std::pow(10.0, decimals) < 1.0) ++decimals;
      if (decimals == 0 && std::abs(value - std::round(value)) > 0.01) decimals = 1;
      const auto scale_label = value > 0.0 ? "+" + number(value, decimals) : number(value, decimals);
      label(cr, style, scale_label, at, 12, style.muted, Align::center, false, 41.0);
    }
  }

  if (angle_) {
    const double scaled = std::clamp(*angle_, -limit_, limit_) / limit_;
    const double visual_angle = 180.0 - 53.0 * scaled;
    line(cr, pivot, polar(pivot, 112.0, visual_angle), 5.0, accent);
  }
  dot(cr, pivot, 6.5, angle_ ? accent : style.tick);
  label(cr, style, "PORT", {16, 226}, 11, style.muted, Align::left);
  label(cr, style, "STBD", {304, 226}, 11, style.muted, Align::right);
}

RudderGauge::RudderGauge() : MarineAngleGauge(Kind::rudder) {}
HeelGauge::HeelGauge() : MarineAngleGauge(Kind::heel) {}

ClockGauge::ClockGauge() : MarineGauge(320.0, 250.0) {}

void ClockGauge::set_time(std::optional<std::chrono::seconds> since_midnight, std::string date) {
  using namespace std::chrono;
  if (since_midnight && (*since_midnight < seconds{0} || *since_midnight >= hours{24})) {
    since_midnight.reset();
  }
  if (time_ == since_midnight && date_ == date) return;
  time_ = since_midnight;
  date_ = std::move(date);
  queue_draw();
}

void ClockGauge::draw(const Context& cr) const {
  const auto& style = theme();
  label(cr, style, date_.empty() ? "CLOCK" : date_, {16, 24}, 14, style.text, Align::left, true, 155);
  std::string readout = "—:—:—";
  if (time_) {
    const std::chrono::hh_mm_ss hms{*time_};
    char digital[16];
    std::snprintf(digital, sizeof(digital), "%02d:%02d:%02d",
                  static_cast<int>(hms.hours().count()), static_cast<int>(hms.minutes().count()),
                  static_cast<int>(hms.seconds().count()));
    readout = digital;
  }
  label(cr, style, readout, {304, 24}, 17, style.text, Align::right, true);
  draw_dial_face(cr, style, dial_center, 94.0);

  for (int tick = 0; tick < 60; ++tick) {
    const double angle = tick * 6.0;
    const bool hour = tick % 5 == 0;
    line(cr, polar(dial_center, 85.0, angle),
         polar(dial_center, hour ? 75.0 : 80.0, angle),
         hour ? 2.0 : 1.0, style.tick);
    if (hour) {
      label(cr, style, std::to_string(tick == 0 ? 12 : tick / 5),
            polar(dial_center, 62.0, angle), 14, style.text);
    }
  }

  if (time_) {
    const double seconds = static_cast<double>(time_->count());
    line(cr, dial_center, polar(dial_center, 46.0, seconds / 120.0), 6.0, style.red);
    line(cr, dial_center, polar(dial_center, 66.0, seconds / 10.0), 4.0, style.green);
    line(cr, dial_center, polar(dial_center, 79.0, seconds * 6.0), 1.6, style.tick);
    dot(cr, dial_center, 5.0, style.text);
  }
}

} // namespace gtk_gauges
