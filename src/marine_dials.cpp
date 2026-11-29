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

MarineGauge::MarineGauge(double width, double height)
    : GaugeWidget(160, 125),
      width_(std::isfinite(width) && width >= 1 && width <= 100000 ? width : 320),
      height_(250) {
  set_design_height(height);
  set_draw_func(sigc::mem_fun(*this, &MarineGauge::draw_panel));
}

void MarineGauge::apply_theme(const MarineTheme& theme) { set_palette(theme); }

void MarineGauge::set_design_height(double height) {
  if (!std::isfinite(height) || height < 1 || height > 100000 || height == height_) return;
  height_ = height;
  set_content_height(static_cast<int>(std::clamp(std::ceil(160 * height / width_), 1.0, 16384.0)));
  invalidate_static();
}

void MarineGauge::draw_background(const Context& cr, int width, int height) const {
  if (width <= 1 || height <= 1) return;
  rounded_rect(cr, 0.5, 0.5, width - 1.0, height - 1.0, theme().panel_radius);
  color(cr, theme().panel);
  cr->fill_preserve();
  color(cr, theme().border);
  cr->set_line_width(1.0);
  cr->stroke();
}

void MarineGauge::transform(const Context& cr, int width, int height) const {
  const auto fit = fit_box(width, height, width_, height_);
  cr->translate(fit.origin.x, fit.origin.y);
  cr->scale(fit.scale, fit.scale);
}

void MarineGauge::draw_panel(const Context& cr, int width, int height) {
  const RenderScope frame(*this);
  if (width <= 0 || height <= 0) return;
  if (cache_panel_ && !static_matches(width, height)) {
    if (const auto layer = build_static(width, height)) {
      draw_background(layer, width, height);
      transform(layer, width, height);
      draw_static(layer);
    }
  }
  if (static_surface()) paint_static(cr);
  else draw_background(cr, width, height);
  cr->save();
  transform(cr, width, height);
  if (!static_surface()) draw_static(cr);
  draw(cr);
  cr->restore();
}

CompassGauge::CompassGauge() : MarineGauge(320.0, 250.0) { set_accessible_name("Compass"); }

void CompassGauge::set_heading_deg(std::optional<double> heading, HeadingReference reference) {
  set_heading_reading(Reading<double>::measured(heading), reference);
}

void CompassGauge::set_heading_reading(Reading<double> heading, HeadingReference reference) {
  if (!valid_heading_reference(reference)) {
    if (replace_reading(heading_, {std::nullopt, heading.timestamp, DataQuality::invalid})) data_changed();
    return;
  }
  const bool changed = replace_reading(heading_, bearing_reading(heading)) || reference != reference_;
  reference_ = reference;
  if (changed) data_changed();
}

void CompassGauge::draw(const Context& cr) const {
  const auto& style = theme();
  label(cr, style, "COMPASS", {16, 24}, 14, style.text, Align::left, true);
  label(cr, style, reference_ == HeadingReference::true_north ? "TRUE" : "MAG",
        {304, 24}, 13, style.muted, Align::right);

  draw_dial_face(cr, style, dial_center, 94.0);
  const auto status = quality(heading_);
  const double heading = heading_.value.value_or(0.0);
  if (has_indicator(status)) {
    for (int bearing = 0; bearing < 360; bearing += 5) {
      const bool major = bearing % 30 == 0;
      const double angle = bearing - heading;
      radial_tick(cr, dial_center, angle, 88.0, major ? 76.0 : 82.0, major ? 2.0 : 1.0, style.tick);
    }

    const std::array<std::string, 4> cardinals{"N", "E", "S", "W"};
    const std::array<Gdk::RGBA, 4> accents{style.red, style.text, style.blue, style.text};
    for (std::size_t i = 0; i < cardinals.size(); ++i) {
      const auto at = polar(dial_center, 58.0, 90.0 * i - heading);
      rounded_rect(cr, at.x - 15.0, at.y - 15.0, 30.0, 30.0, 5.0);
      color(cr, accents[i], i % 2 == 0 ? 0.20 : 0.09);
      cr->fill();
      label(cr, style, cardinals[i], at, 16, accents[i], Align::center, true);
    }

  }

  std::string readout = quality_text(status);
  if (heading_.value) {
    char degrees[10];
    std::snprintf(degrees, sizeof(degrees), "%03ld°", std::lround(heading) % 360L);
    readout = degrees + status_suffix(status);
  }
  label(cr, style, readout, dial_center, 29, quality_color(style, status), Align::center, true, 145);
  set_accessible_readout(readout, status);
  line(cr, {154, 46}, {160, 52}, 2.5, style.text);
  line(cr, {160, 52}, {166, 46}, 2.5, style.text);
}

MarineAngleGauge::MarineAngleGauge(Kind kind)
    : MarineGauge(320.0, 250.0), kind_(kind) {
  set_accessible_name(kind == Kind::rudder ? "Rudder" : "Heel");
}

void MarineAngleGauge::set_angle_deg(std::optional<double> angle) {
  set_angle_reading(Reading<double>::measured(angle));
}

void MarineAngleGauge::set_angle_reading(Reading<double> angle) {
  if (replace_reading(angle_, validate_reading(angle, [](double value) { return std::abs(value) <= 180; })))
    data_changed();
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
  const auto status = quality(angle_);
  const bool limited = angle_.value && std::abs(*angle_.value) > limit_;
  const auto readout = reading_text(angle_, status, 1, "°") + (limited ? " LIMIT" : "");
  label(cr, style, readout, {304, 24}, 22, limited ? style.amber : quality_color(style, status),
        Align::right, true, 130.0);
  set_accessible_readout(readout, status);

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

  if (has_indicator(status)) {
    const double scaled = std::clamp(*angle_.value, -limit_, limit_) / limit_;
    const double visual_angle = 180.0 - 53.0 * scaled;
    line(cr, pivot, polar(pivot, 112.0, visual_angle), 5.0, accent);
  }
  dot(cr, pivot, 6.5, has_indicator(status) ? accent : style.tick);
  label(cr, style, "PORT", {16, 226}, 11, style.muted, Align::left);
  label(cr, style, "STBD", {304, 226}, 11, style.muted, Align::right);
}

RudderGauge::RudderGauge() : MarineAngleGauge(Kind::rudder) {}
HeelGauge::HeelGauge() : MarineAngleGauge(Kind::heel) {}

ClockGauge::ClockGauge() : MarineGauge(320.0, 250.0) {
  enable_static_layer();
  set_accessible_name("Clock");
}

void ClockGauge::set_time(std::optional<std::chrono::seconds> since_midnight, std::string date) {
  set_time_reading(Reading<std::chrono::seconds>::measured(since_midnight), std::move(date));
}

void ClockGauge::set_time_reading(Reading<std::chrono::seconds> since_midnight, std::string date) {
  using namespace std::chrono;
  auto reading = validate_reading(since_midnight, [](seconds time) {
    return time >= seconds::zero() && time < hours{24};
  });
  const bool changed = time_.value != reading.value || time_.quality != reading.quality || date_ != date;
  time_ = reading;
  date_ = std::move(date);
  if (changed) data_changed();
}

void ClockGauge::draw(const Context& cr) const {
  const auto& style = theme();
  label(cr, style, date_.empty() ? "CLOCK" : date_, {16, 24}, 14, style.text, Align::left, true, 155);
  const auto status = quality(time_);
  std::string readout = status == DataQuality::unavailable ? "—:—:—" : quality_text(status);
  if (time_.value) {
    const std::chrono::hh_mm_ss hms{*time_.value};
    char digital[16];
    std::snprintf(digital, sizeof(digital), "%02d:%02d:%02d",
                  static_cast<int>(hms.hours().count()), static_cast<int>(hms.minutes().count()),
                  static_cast<int>(hms.seconds().count()));
    readout = digital + status_suffix(status);
  }
  label(cr, style, readout, {304, 24}, 17, quality_color(style, status), Align::right, true, 144);
  set_accessible_readout(readout, status);
  if (has_indicator(status)) {
    const double seconds = static_cast<double>(time_.value->count());
    line(cr, dial_center, polar(dial_center, 46.0, seconds / 120.0), 6.0, style.red);
    line(cr, dial_center, polar(dial_center, 66.0, seconds / 10.0), 4.0, style.green);
    line(cr, dial_center, polar(dial_center, 79.0, seconds * 6.0), 1.6, style.tick);
    dot(cr, dial_center, 5.0, style.text);
  }
}

void ClockGauge::draw_static(const Context& cr) const {
  const auto& style = theme();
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
}

} // namespace gtk_gauges
