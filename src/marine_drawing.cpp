#include "marine_drawing.hpp"
#include "gauge_widget.hpp"

#include <glibmm/ustring.h>
#include <pango/pangocairo.h>

#include <cairomm/fontface.h>

#include <algorithm>
#include <cmath>
#include <charconv>
#include <numbers>


namespace gtk_gauges::drawing {
namespace {

double channel(double value) {
  return std::isfinite(value) ? std::clamp(value, 0.0, 1.0) : 0.0;
}

class DrawingPath {
public:
  explicit DrawingPath(const Context& cr) : cr_(cr->cobj()) {
    if (cairo_has_current_point(cr_)) {
      path_ = cairo_copy_path(cr_);
      cairo_new_path(cr_);
    }
  }
  ~DrawingPath() {
    cairo_new_path(cr_);
    if (path_) {
      cairo_append_path(cr_, path_);
      cairo_path_destroy(path_);
    }
  }
  DrawingPath(const DrawingPath&) = delete;
  DrawingPath& operator=(const DrawingPath&) = delete;
private:
  cairo_t* cr_;
  cairo_path_t* path_ = nullptr;
};

} // namespace

Point FitTransform::to_design(Point pixel) const {
  if (scale <= 0.0) return {};
  return {(pixel.x - origin.x) / scale, (pixel.y - origin.y) / scale};
}

FitTransform fit_box(double width, double height, double design_width, double design_height) {
  if (!(width > 0 && height > 0 && design_width > 0 && design_height > 0) ||
      !std::isfinite(width) || !std::isfinite(height) ||
      !std::isfinite(design_width) || !std::isfinite(design_height)) return {};
  const double scale = std::min(width / design_width, height / design_height);
  if (!std::isfinite(scale)) return {};
  return {{(width - design_width * scale) * 0.5, (height - design_height * scale) * 0.5}, scale};
}

Point polar(Point center, double radius, double degrees) {
  const double radians = degrees * (std::numbers::pi / 180.0);
  return {center.x + radius * std::sin(radians), center.y - radius * std::cos(radians)};
}

void color(const Context& cr, const Gdk::RGBA& rgba, double opacity) {
  cr->set_source_rgba(channel(rgba.get_red()), channel(rgba.get_green()),
                      channel(rgba.get_blue()), channel(rgba.get_alpha()) * channel(opacity));
}

void line(const Context& cr, Point from, Point to, double width,
          const Gdk::RGBA& rgba, double opacity) {
  if (!(width > 0.0) || !std::isfinite(width) || !std::isfinite(from.x) || !std::isfinite(from.y) ||
      !std::isfinite(to.x) || !std::isfinite(to.y)) return;
  const DrawingPath path(cr);
  cr->save();
  color(cr, rgba, opacity);
  cr->set_line_width(width);
  cr->set_line_cap(Cairo::Context::LineCap::ROUND);
  cr->move_to(from.x, from.y);
  cr->line_to(to.x, to.y);
  cr->stroke();
  cr->restore();
}

void radial_tick(const Context& cr, Point center, double bearing, double outside, double inside,
                 double width, const Gdk::RGBA& rgba) {
  line(cr, polar(center, outside, bearing), polar(center, inside, bearing), width, rgba);
}

void arrow(const Context& cr, Point origin, double bearing, double length,
           const Gdk::RGBA& accent) {
  const auto tip = polar(origin, length, bearing);
  line(cr, origin, tip, 3.5, accent);
  line(cr, tip, polar(tip, 10, bearing + 150.0), 3.0, accent);
  line(cr, tip, polar(tip, 10, bearing - 150.0), 3.0, accent);
}

void dot(const Context& cr, Point center, double radius, const Gdk::RGBA& rgba) {
  if (!(radius > 0.0) || !std::isfinite(radius) || !std::isfinite(center.x) || !std::isfinite(center.y)) return;
  const DrawingPath path(cr);
  cr->save();
  color(cr, rgba);
  cr->arc(center.x, center.y, radius, 0.0, 2.0 * std::numbers::pi);
  cr->fill();
  cr->restore();
}

void rounded_rect(const Context& cr, double x, double y, double width, double height, double radius) {
  if (!(width > 0 && height > 0) || !std::isfinite(x + width) || !std::isfinite(y + height)) return;
  radius = std::isfinite(radius) ? std::clamp(radius, 0.0, std::min(width, height) / 2.0) : 0.0;
  if (radius == 0.0) {
    cr->rectangle(x, y, width, height);
    return;
  }
  constexpr double quarter = std::numbers::pi / 2.0;
  cr->begin_new_sub_path();
  cr->arc(x + width - radius, y + radius, radius, -quarter, 0.0);
  cr->arc(x + width - radius, y + height - radius, radius, 0.0, quarter);
  cr->arc(x + radius, y + height - radius, radius, quarter, 2.0 * quarter);
  cr->arc(x + radius, y + radius, radius, 2.0 * quarter, 3.0 * quarter);
  cr->close_path();
}

double font_scale(const GaugeTheme& theme) {
  return std::isfinite(theme.font_scale) ? std::clamp(theme.font_scale, 0.5, 2.0) : 1.0;
}

namespace {

void text_at(const Context& cr, const std::string& text, Point at, double size,
             const Gdk::RGBA& ink, Align align, double width, bool centered_vertically,
             const char* family = "Sans", bool bold = false) {
  if (text.empty() || !(size > 0)) return;
  const DrawingPath path(cr);
  const auto valid = g_utf8_validate(text.c_str(), -1, nullptr);
  const auto clean = valid ? Glib::ustring{} : Glib::ustring(text).make_valid();
  const char* data = valid ? text.c_str() : clean.c_str();
  color(cr, ink);

  // Keep the default Latin appearance. Use shaping and fallback for other scripts.
  for (auto* character = data; *character; character = g_utf8_next_char(character)) {
    const auto codepoint = g_utf8_get_char(character);
    if (codepoint < 0x300 || codepoint == 0x2014 || codepoint == 0x2212) continue;
    auto* layout = pango_cairo_create_layout(cr->cobj());
    auto* font = pango_font_description_new();
    pango_font_description_set_family(font, family);
    pango_font_description_set_weight(font, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, data, -1);
    pango_layout_set_single_paragraph_mode(layout, true);
    PangoRectangle box;
    pango_layout_get_extents(layout, &box, nullptr);
    if (width > 0 && box.width > width * PANGO_SCALE) {
      pango_font_description_set_absolute_size(font, size * width / box.width * PANGO_SCALE * PANGO_SCALE);
      pango_layout_set_font_description(layout, font);
      pango_layout_get_extents(layout, &box, nullptr);
    }
    const double anchor = align == Align::center ? box.width * 0.5 : align == Align::right ? box.width : 0;
    const double vertical = centered_vertically ? box.y + box.height * 0.5 : pango_layout_get_baseline(layout);
    cr->move_to(at.x - (box.x + anchor) / PANGO_SCALE, at.y - vertical / PANGO_SCALE);
    pango_cairo_show_layout(cr->cobj(), layout);
    pango_font_description_free(font);
    g_object_unref(layout);
    return;
  }

  cr->set_font_size(size);
  Cairo::TextExtents bounds;
  cr->get_text_extents(data, bounds);
  if (width > 0.0 && bounds.width > width) {
    cr->set_font_size(size * width / bounds.width);
    cr->get_text_extents(data, bounds);
  }
  const double anchor = align == Align::center ? bounds.width * 0.5 : align == Align::right ? bounds.width : 0;
  const double vertical = centered_vertically ? bounds.y_bearing + bounds.height * 0.5 : 0.0;
  cr->move_to(at.x - bounds.x_bearing - anchor, at.y - vertical);
  cr->show_text(data);
}

} // namespace

void label(const Context& cr, const MarineTheme& theme, const std::string& text, Point at, double size,
           const Gdk::RGBA& rgba, Align align, bool bold, double max_width) {
  cr->save();
  const char* family = !theme.font_family.empty() && g_utf8_validate(theme.font_family.c_str(), -1, nullptr)
      ? theme.font_family.c_str() : "Sans";
  cr->select_font_face(family, Cairo::ToyFontFace::Slant::NORMAL,
                      bold ? Cairo::ToyFontFace::Weight::BOLD : Cairo::ToyFontFace::Weight::NORMAL);
  text_at(cr, text, at, size * font_scale(theme), rgba, align, max_width, true, family, bold);
  cr->restore();
}

void baseline_label(const Context& cr, const std::string& text, Point at, double size,
                    const Gdk::RGBA& ink, double max_width, bool centered_vertically,
                    const char* family, bool bold) {
  text_at(cr, text, at, size, ink, Align::center, max_width, centered_vertically, family, bold);
}

std::optional<double> finite(std::optional<double> value) {
  return value && std::isfinite(*value) ? value : std::nullopt;
}

std::string number(double value, int decimals) {
  if (!std::isfinite(value)) return "—";
  constexpr double half_steps[]{0.5, 0.05, 0.005, 0.0005, 0.00005, 0.000005, 0.0000005};
  decimals = std::clamp(decimals, 0, 6);
  if (std::abs(value) < half_steps[decimals]) value = 0.0;
  const bool scientific = std::abs(value) >= 1e6;
  char buffer[48];
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
      scientific ? std::chars_format::scientific : std::chars_format::fixed,
      scientific ? 2 : decimals);
  return result.ec == std::errc{} ? std::string(buffer, result.ptr) : "—";
}

std::string status_suffix(DataQuality status) {
  if (status == DataQuality::estimated) return " EST";
  if (status == DataQuality::stale) return " STALE";
  return {};
}

std::string reading_text(const Reading<double>& reading, DataQuality status, int decimals, const char* unit) {
  if (!reading.value || status == DataQuality::invalid || status == DataQuality::unavailable) return quality_text(status);
  return number(*reading.value, decimals) + unit + status_suffix(status);
}

} // namespace gtk_gauges::drawing
