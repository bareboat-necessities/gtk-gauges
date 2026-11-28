#pragma once

#include <cairomm/context.h>
#include <gdkmm/rgba.h>

#include <optional>
#include <string>

namespace gtk_gauges { struct MarineTheme; }

namespace gtk_gauges::drawing {

using Context = Cairo::RefPtr<Cairo::Context>;

struct Point {
  double x;
  double y;
};

enum class Align { left, center, right };

Point polar(Point center, double radius, double degrees);
void color(const Context& cr, const Gdk::RGBA& rgba, double opacity = 1.0);
void line(const Context& cr, Point from, Point to, double width,
          const Gdk::RGBA& rgba, double opacity = 1.0);
void arrow(const Context& cr, Point origin, double bearing, double length,
           const Gdk::RGBA& accent);
void dot(const Context& cr, Point center, double radius, const Gdk::RGBA& rgba);
void rounded_rect(const Context& cr, double x, double y, double width, double height, double radius);
void label(const Context& cr, const MarineTheme& theme, const std::string& text, Point at, double size,
           const Gdk::RGBA& rgba, Align align = Align::center, bool bold = false,
           double max_width = 0.0);
std::optional<double> finite(std::optional<double> value);
std::optional<double> percent(std::optional<double> value);
std::string number(double value, int decimals = 0);

} // namespace gtk_gauges::drawing
