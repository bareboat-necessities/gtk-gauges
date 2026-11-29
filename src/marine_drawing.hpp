#pragma once

#include <cairomm/context.h>
#include "theme.hpp"
#include "measurement.hpp"

#include <optional>
#include <string>

namespace gtk_gauges::drawing {

using Context = Cairo::RefPtr<Cairo::Context>;

struct Point {
  double x;
  double y;
};

struct FitTransform {
  Point origin;
  double scale;
  Point to_design(Point pixel) const;
};
FitTransform fit_box(double width, double height, double design_width, double design_height);

enum class Align { left, center, right };

Point polar(Point center, double radius, double degrees);
void color(const Context& cr, const Gdk::RGBA& rgba, double opacity = 1.0);
void line(const Context& cr, Point from, Point to, double width,
          const Gdk::RGBA& rgba, double opacity = 1.0);
void radial_tick(const Context& cr, Point center, double bearing, double outside, double inside,
                 double width, const Gdk::RGBA& rgba);
void arrow(const Context& cr, Point origin, double bearing, double length,
           const Gdk::RGBA& accent);
void dot(const Context& cr, Point center, double radius, const Gdk::RGBA& rgba);
void rounded_rect(const Context& cr, double x, double y, double width, double height, double radius);
void label(const Context& cr, const MarineTheme& theme, const std::string& text, Point at, double size,
           const Gdk::RGBA& rgba, Align align = Align::center, bool bold = false,
           double max_width = 0.0);
double font_scale(const GaugeTheme& theme);
void baseline_label(const Context& cr, const std::string& text, Point at, double size,
                    const Gdk::RGBA& ink, double max_width, bool centered_vertically = false,
                    const char* family = "Sans", bool bold = false);
std::optional<double> finite(std::optional<double> value);
std::string number(double value, int decimals = 0);
std::string reading_text(const Reading<double>& reading, DataQuality quality, int decimals, const char* unit);
std::string status_suffix(DataQuality quality);

} // namespace gtk_gauges::drawing
