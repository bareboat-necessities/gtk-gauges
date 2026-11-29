#include "circular_gauge.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <utility>

// cairomm 1.16+: toy font enums live here
#include <cairomm/fontface.h>

#include "marine_drawing.hpp"

#include <numeric>

namespace gtk_gauges {
namespace {

double bounded(double value, double low, double high, double fallback) {
  return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

CircularGauge::Style safe_style(CircularGauge::Style style) {
  const CircularGauge::Style defaults;
  if (!std::isfinite(style.start_deg) || !std::isfinite(style.end_deg) ||
      std::abs(style.start_deg) > 3600 || std::abs(style.end_deg) > 3600 ||
      style.start_deg == style.end_deg ||
      std::abs(style.start_deg - style.end_deg) > 360.0) {
    style.start_deg = defaults.start_deg;
    style.end_deg = defaults.end_deg;
  }
  style.major_ticks = std::clamp(style.major_ticks, 2, 73);
  style.minor_ticks = std::clamp(style.minor_ticks, 0, 16);
  style.value_precision = bounded(style.value_precision, 0, 6, 0);
  style.ring_width_frac = bounded(style.ring_width_frac, 0.001, 1, defaults.ring_width_frac);
  style.tick_len_major_frac = bounded(style.tick_len_major_frac, 0, 0.35, defaults.tick_len_major_frac);
  style.tick_len_minor_frac = bounded(style.tick_len_minor_frac, 0, 0.35, defaults.tick_len_minor_frac);
  style.label_radius_frac = bounded(style.label_radius_frac, 0, 1, defaults.label_radius_frac);
  style.value_radius_frac = bounded(style.value_radius_frac, -0.85, 0.85, defaults.value_radius_frac);
  style.title_radius_frac = bounded(style.title_radius_frac, -0.85, 0.85, defaults.title_radius_frac);
  style.zone_width_mul = bounded(style.zone_width_mul, 0, 1, defaults.zone_width_mul);
  style.zone_radius_mul = bounded(style.zone_radius_mul, 0, 1, defaults.zone_radius_mul);
  style.needle_radius_frac = bounded(style.needle_radius_frac, 0, 1, defaults.needle_radius_frac);
  style.hub_radius_frac = bounded(style.hub_radius_frac, 0, 0.5, defaults.hub_radius_frac);
  if (!g_utf8_validate(style.font_family.c_str(), -1, nullptr) || style.font_family.empty())
    style.font_family = defaults.font_family;
  return style;
}

} // namespace

CircularGauge::CircularGauge() : GaugeWidget(260, 260) {
  set_accessible_name(title_);
  set_draw_func(sigc::mem_fun(*this, &CircularGauge::on_draw_gauge));
}

void CircularGauge::set_range(double min_v, double max_v) {
  if (!valid_range(min_v, max_v) || (min_v == min_v_ && max_v == max_v_)) return;
  min_v_ = min_v;
  max_v_ = max_v;
  value_ = std::clamp(reading_.value.value_or(min_v_), min_v_, max_v_);
  invalidate_face();
}

bool CircularGauge::accepts_value(double value) const { return std::isfinite(value); }

void CircularGauge::set_value(double value) { set_reading(Reading<double>::measured(value)); }

void CircularGauge::set_reading(Reading<double> reading) {
  reading = validate_reading(std::move(reading), [this](double value) { return accepts_value(value); });
  const bool changed = reading.value != reading_.value || reading.quality != reading_.quality;
  reading_ = reading;
  if (reading_.value) value_ = std::clamp(*reading_.value, min_v_, max_v_);
  if (changed || tracks_freshness() || legacy_style_access_) data_changed();
}

void CircularGauge::clear_value() { set_reading({}); }

bool CircularGauge::over_range() const {
  return reading_.value && (*reading_.value < min_v_ || *reading_.value > max_v_);
}

std::optional<double> CircularGauge::displayed_value() const {
  if (reading_.value && !style_.show_unclamped_readout) return value_;
  return reading_.value;
}

void CircularGauge::set_title(std::string title) {
  if (title == title_) return;
  title_ = std::move(title);
  set_accessible_name(title_);
  invalidate_face();
}

void CircularGauge::set_unit(std::string unit) {
  if (unit == unit_) return;
  unit_ = std::move(unit);
  invalidate_face();
}

void CircularGauge::set_major_labels(std::vector<std::string> labels) {
  major_labels_override_ = std::move(labels);
  invalidate_face();
}

void CircularGauge::set_zones(std::vector<Zone> zones) {
  std::erase_if(zones, [](const Zone& zone) {
    return !valid_range(zone.from_value, zone.to_value) || !std::isfinite(zone.alpha) ||
           zone.alpha < 0.0 || zone.alpha > 1.0;
  });
  zones_ = std::move(zones);
  invalidate_face();
}

void CircularGauge::apply_theme(const Theme& theme) { set_scale_style(theme.style); }

void CircularGauge::set_scale_style(const Style& style) {
  style_ = safe_style(style);
  invalidate_face();
}

void CircularGauge::apply_theme(const GaugeTheme& theme) {
  auto dial = style_;
  dial.ring = theme.border;
  dial.face = theme.face;
  dial.tick = theme.tick;
  dial.text = theme.text;
  dial.subtext = theme.muted;
  dial.needle = theme.needle;
  dial.hub = theme.text;
  dial.font_family = theme.font_family;
  set_palette(theme);
  set_scale_style(dial);
}

void CircularGauge::set_source_rgba(const Context& cr, const Gdk::RGBA& color, double alpha) {
  drawing::color(cr, color, alpha);
}

double CircularGauge::value_to_angle_rad(double value) const {
  return std::lerp(deg_to_rad(style_.start_deg), deg_to_rad(style_.end_deg),
                   scale_fraction(value, min_v_, max_v_));
}

std::string CircularGauge::format_major_label(int index, double value) const {
  if (index >= 0 && static_cast<std::size_t>(index) < major_labels_override_.size())
    return major_labels_override_[index];
  return drawing::number(value, static_cast<int>(style_.value_precision));
}

std::string CircularGauge::format_value_readout(double value) const {
  return drawing::number(value, static_cast<int>(style_.value_precision));
}

DataQuality CircularGauge::readout_quality() const { return quality(reading_); }

std::string CircularGauge::readout_text(DataQuality) const {
  const auto value = displayed_value();
  return value ? format_value_readout(*value) : "";
}

static void cairo_arc_visual(const Cairo::RefPtr<Cairo::Context>& cr,
                             double cx, double cy, double rad,
                             double a0, double a1) {
  // Cairo draws increasing angles with arc() and decreasing with arc_negative().
  if (a1 >= a0) cr->arc(cx, cy, rad, a0, a1);
  else         cr->arc_negative(cx, cy, rad, a0, a1);
}

void CircularGauge::draw_zone_arc(const Cairo::RefPtr<Cairo::Context>& cr,
                                  double cx, double cy, double r, double ring_w,
                                  const Zone& zone) const {
  const double v0 = std::clamp(zone.from_value, min_v_, max_v_);
  const double v1 = std::clamp(zone.to_value,   min_v_, max_v_);

  if (v0 >= v1 || style_.zone_width_mul == 0) return;
  const double a0 = value_to_angle_rad(v0);
  const double a1 = value_to_angle_rad(v1);
  if (!std::isfinite(a0) || !std::isfinite(a1) || std::abs(a0) > 64 || std::abs(a1) > 64 ||
      std::abs(a1 - a0) > 2 * std::numbers::pi + 1e-12) return;

  const double rad = (r - ring_w * 0.5) * style_.zone_radius_mul;
  const double w   = ring_w * style_.zone_width_mul;

  set_source_rgba(cr, zone.color, zone.alpha);
  cr->set_line_width(std::max(r / 123.5, w));
  cr->set_line_cap(Cairo::Context::LineCap::BUTT);

  cr->begin_new_path();
  cairo_arc_visual(cr, cx, cy, rad, a0, a1);
  cr->stroke();
}

void CircularGauge::draw_face(const Context& cr, double cx, double cy, double r) const {
  constexpr double two_pi = 2.0 * std::numbers::pi;
  // Face
  set_source_rgba(cr, style_.face);
  cr->arc(cx, cy, r, 0, two_pi);
  cr->fill();

  // Ring
  const double ring_w = r * style_.ring_width_frac;
  set_source_rgba(cr, style_.ring);
  cr->set_line_width(ring_w);
  cr->arc(cx, cy, r - ring_w * 0.5, 0, two_pi);
  cr->stroke();

  // Zones (over ring, under ticks/labels)
  for (const auto& z : zones_) {
    draw_zone_arc(cr, cx, cy, r, ring_w, z);
  }

  // Ticks and labels are drawn along [start_deg..end_deg] (generic arc gauge)
  const int majors = std::max(2, style_.major_ticks);
  const int minors = std::max(0, style_.minor_ticks);

  const double a0 = deg_to_rad(style_.start_deg);
  const double a1 = deg_to_rad(style_.end_deg);

  const double tick_r_outer   = r - ring_w * 0.65;
  const double tick_major_len = r * style_.tick_len_major_frac;
  const double tick_minor_len = r * style_.tick_len_minor_frac;

  auto draw_tick = [&](double ang, double len, double lw, double alpha) {
    const double x0 = cx + std::cos(ang) * tick_r_outer;
    const double y0 = cy + std::sin(ang) * tick_r_outer;
    const double x1 = cx + std::cos(ang) * (tick_r_outer - len);
    const double y1 = cy + std::sin(ang) * (tick_r_outer - len);

    set_source_rgba(cr, style_.tick, alpha);
    cr->set_line_width(lw);
    cr->set_line_cap(Cairo::Context::LineCap::ROUND);
    cr->move_to(x0, y0);
    cr->line_to(x1, y1);
    cr->stroke();
  };

  // Major labels + ticks
  cr->save();
  set_source_rgba(cr, style_.text);
  cr->select_font_face(style_.font_family,
                       Cairo::ToyFontFace::Slant::NORMAL,
                       Cairo::ToyFontFace::Weight::BOLD);

  for (int i = 0; i < majors; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(majors - 1);
    const double ang = a0 + t * (a1 - a0);

    // major tick
    draw_tick(ang, tick_major_len, std::max(r * 0.012, r * (1.5 / 123.5)), 1.0);

    // minor ticks between majors
    if (i < majors - 1 && minors > 0) {
      for (int m = 1; m <= minors; ++m) {
        const double tt =
            (static_cast<double>(i) + (static_cast<double>(m) / (minors + 1.0))) /
            static_cast<double>(majors - 1);
        const double angm = a0 + tt * (a1 - a0);
        draw_tick(angm, tick_minor_len, std::max(r * 0.008, r / 123.5), 0.8);
      }
    }

    // label
    const double major_value = std::lerp(min_v_, max_v_, t);
    const std::string label = format_major_label(i, major_value);

    if (!label.empty()) {
      set_source_rgba(cr, style_.text);
      const double lr = r * style_.label_radius_frac;
      const double lx = cx + std::cos(ang) * lr;
      const double ly = cy + std::sin(ang) * lr;

      drawing::baseline_label(cr, label, {lx, ly}, r * 0.085 * drawing::font_scale(appearance()),
                              style_.text, r * 0.46, true, style_.font_family.c_str(), true);
    }
  }
  cr->restore();

  cr->save();
  cr->select_font_face(style_.font_family, Cairo::ToyFontFace::Slant::NORMAL,
                       Cairo::ToyFontFace::Weight::NORMAL);
  const double size = r * 0.081 * drawing::font_scale(appearance());
  drawing::baseline_label(cr, title_, {cx, cy + r * style_.title_radius_frac},
                          size, style_.subtext, r * 1.5, false, style_.font_family.c_str());
  drawing::baseline_label(cr, unit_, {cx, cy + r * 0.23},
                          size, style_.subtext, r * 1.5, false, style_.font_family.c_str());
  cr->restore();
}

void CircularGauge::on_draw_gauge(const Context& cr, int width, int height) {
  const RenderScope frame(*this);
  if (width <= 0 || height <= 0) return;
  if (legacy_style_access_) style_ = safe_style(style_);
  const double cx = width * 0.5;
  const double cy = height * 0.5;
  const int side = std::min(width, height);
  const double r = side * 0.475;
  if (style_.bg.get_alpha() > 0.0) {
    set_source_rgba(cr, style_.bg);
    cr->rectangle(0, 0, width, height);
    cr->fill();
  }

  // The transparent face is square and can follow a changing allocation
  // without a new image on every size event. Rebuild once the size settles.
  const bool resizing = last_side_ != 0 && last_side_ != side;
  last_side_ = side;
  const double scale = static_surface() ? static_cast<double>(side) / static_width() : 1.0;
  const bool scalable_face = !static_matches(side, side) && static_at_device_scale() &&
      scale >= 0.84 && scale <= 1.16 && cached_style_ == style_;
  if (scalable_face && resizing) defer_cache_settlement(std::chrono::milliseconds(90));
  if (scalable_face && cache_settling()) {
    paint_static(cr, cx - side * 0.5, cy - side * 0.5, scale);
  } else {
    if (static_matches(side, side) && cached_style_ == style_) cancel_cache_settlement();
    if (!static_matches(side, side) || cached_style_ != style_) {
      if (const auto face = build_static(side, side)) {
        draw_face(face, side * 0.5, side * 0.5, r);
        cached_style_ = style_;
      }
    }
    if (static_surface()) paint_static(cr, cx - side * 0.5, cy - side * 0.5);
    else draw_face(cr, cx, cy, r);
  }

  const auto status = readout_quality();
  auto readout = readout_text(status);
  if (readout.empty()) readout = quality_text(status);
  const bool limited = over_range();
  const auto& palette = appearance();
  const auto& ink = status != DataQuality::valid ? quality_color(palette, status)
      : limited ? palette.amber : style_.text;
  cr->save();
  cr->select_font_face(style_.font_family, Cairo::ToyFontFace::Slant::NORMAL,
                       Cairo::ToyFontFace::Weight::BOLD);
  const double font = drawing::font_scale(palette);
  drawing::baseline_label(cr, readout, {cx, cy + r * style_.value_radius_frac},
                          r * 0.17 * font, ink, r * 1.48, false, style_.font_family.c_str(), true);
  if (limited || (status == DataQuality::estimated || status == DataQuality::stale)) {
    const char* flag = status == DataQuality::estimated || status == DataQuality::stale
        ? quality_text(status) : *reading_.value < min_v_ ? "LOW" : "HIGH";
    drawing::baseline_label(cr, flag, {cx, cy + r * 0.81}, r * 0.085 * font, ink, r);
  }
  cr->restore();

  const auto needle_status = quality(reading_);
  if (needle_status != status && needle_status != DataQuality::valid) {
    cr->save();
    drawing::baseline_label(cr, std::string("DIRECTION ") + quality_text(needle_status),
        {cx, cy - r * 0.34}, r * 0.09 * font, quality_color(palette, needle_status), r * 1.3);
    cr->restore();
  }
  if (has_indicator(needle_status)) {
    const double angle = value_to_angle_rad(value_);
    if (std::isfinite(angle) && std::abs(angle) <= 64.0) {
      drawing::line(cr, {cx, cy},
                    {cx + std::cos(angle) * r * style_.needle_radius_frac,
                     cy + std::sin(angle) * r * style_.needle_radius_frac},
                    r * 0.02, limited ? palette.amber : style_.needle);
      drawing::dot(cr, {cx, cy}, r * style_.hub_radius_frac, style_.hub);
    }
  }
  set_accessible_readout(readout + (limited ? " (outside scale)" : ""), status);
}

} // namespace gtk_gauges
