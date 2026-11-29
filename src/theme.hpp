#pragma once

#include <gdkmm/rgba.h>
#include <string>

namespace gtk_gauges {

struct GaugeTheme {
  Gdk::RGBA panel{"#12171c"};
  Gdk::RGBA face{"#232a32"};
  Gdk::RGBA border{"#343e49"};
  Gdk::RGBA tick{"#9ba9b5"};
  Gdk::RGBA text{"#f1f5f9"};
  Gdk::RGBA muted{"#a9b7c5"};
  Gdk::RGBA blue{"#38a9fa"};
  Gdk::RGBA green{"#60ca86"};
  Gdk::RGBA amber{"#ffb347"};
  Gdk::RGBA red{"#ff6464"};
  std::string font_family = "Sans";
  Gdk::RGBA needle{"#ff4d4d"};
  Gdk::RGBA port{"#ff6464"};
  Gdk::RGBA starboard{"#60ca86"};
  Gdk::RGBA missing{"#a9b7c5"};
  Gdk::RGBA stale{"#ffb347"};
  Gdk::RGBA invalid{"#ff6464"};
  Gdk::RGBA estimated{"#38a9fa"};
  Gdk::RGBA forecast{"#38a9fa"};
  double font_scale = 1.0;
  double panel_radius = 10.0;
  double forecast_opacity = 0.08;
};

using MarineTheme = GaugeTheme;

} // namespace gtk_gauges
