#include "marine_drawing.hpp"
#include "marine_gauges.hpp"

#include <cairomm/fontface.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <numbers>
#include <sstream>

namespace gtk_gauges::drawing {

Point polar(Point center, double radius, double degrees) {
  const double radians = degrees * std::numbers::pi / 180.0;
  return {center.x + radius * std::sin(radians), center.y - radius * std::cos(radians)};
}

void color(const Context& cr, const Gdk::RGBA& rgba, double opacity) {
  cr->set_source_rgba(rgba.get_red(), rgba.get_green(), rgba.get_blue(), rgba.get_alpha() * opacity);
}

void line(const Context& cr, Point from, Point to, double width,
          const Gdk::RGBA& rgba, double opacity) {
  color(cr, rgba, opacity);
  cr->set_line_width(width);
  cr->set_line_cap(Cairo::Context::LineCap::ROUND);
  cr->move_to(from.x, from.y);
  cr->line_to(to.x, to.y);
  cr->stroke();
}

void arrow(const Context& cr, Point origin, double bearing, double length,
           const Gdk::RGBA& accent) {
  const auto tip = polar(origin, length, bearing);
  line(cr, origin, tip, 3.5, accent);
  line(cr, tip, polar(tip, 10, bearing + 150.0), 3.0, accent);
  line(cr, tip, polar(tip, 10, bearing - 150.0), 3.0, accent);
}

void dot(const Context& cr, Point center, double radius, const Gdk::RGBA& rgba) {
  color(cr, rgba);
  cr->arc(center.x, center.y, radius, 0.0, 2.0 * std::numbers::pi);
  cr->fill();
}

void rounded_rect(const Context& cr, double x, double y, double width, double height, double radius) {
  constexpr double quarter = std::numbers::pi / 2.0;
  cr->begin_new_sub_path();
  cr->arc(x + width - radius, y + radius, radius, -quarter, 0.0);
  cr->arc(x + width - radius, y + height - radius, radius, 0.0, quarter);
  cr->arc(x + radius, y + height - radius, radius, quarter, 2.0 * quarter);
  cr->arc(x + radius, y + radius, radius, 2.0 * quarter, 3.0 * quarter);
  cr->close_path();
}

void label(const Context& cr, const MarineTheme& theme, const std::string& text, Point at, double size,
           const Gdk::RGBA& rgba, Align align, bool bold, double max_width) {
  cr->save();
  cr->select_font_face(theme.font_family, Cairo::ToyFontFace::Slant::NORMAL,
                      bold ? Cairo::ToyFontFace::Weight::BOLD : Cairo::ToyFontFace::Weight::NORMAL);
  cr->set_font_size(size);
  Cairo::TextExtents bounds;
  cr->get_text_extents(text, bounds);
  if (max_width > 0.0 && bounds.width > max_width) {
    cr->set_font_size(size * max_width / bounds.width);
    cr->get_text_extents(text, bounds);
  }

  double anchor = 0.0;
  if (align == Align::center) anchor = bounds.width * 0.5;
  if (align == Align::right) anchor = bounds.width;
  color(cr, rgba);
  cr->move_to(at.x - (bounds.x_bearing + anchor), at.y - (bounds.y_bearing + bounds.height * 0.5));
  cr->show_text(text);
  cr->restore();
}

std::optional<double> finite(std::optional<double> value) {
  return value && std::isfinite(*value) ? value : std::nullopt;
}

std::optional<double> percent(std::optional<double> value) {
  value = finite(value);
  if (value) *value = std::clamp(*value, 0.0, 100.0);
  return value;
}

std::string number(double value, int decimals) {
  std::ostringstream text;
  if (std::abs(value) >= 1e6) {
    text << std::scientific << std::setprecision(2) << value;
  } else {
    if (std::abs(value) < 0.5 * std::pow(10.0, -decimals)) value = 0.0;
    text << std::fixed << std::setprecision(decimals) << value;
  }
  return text.str();
}

} // namespace gtk_gauges::drawing
