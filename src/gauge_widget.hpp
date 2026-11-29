#pragma once

#include "measurement.hpp"
#include "theme.hpp"

#include <cairomm/surface.h>
#include <gtkmm/drawingarea.h>

namespace gtk_gauges {

// Construct, update, and render on the GTK main thread.
class GaugeWidget : public Gtk::DrawingArea {
public:
  void set_stale_timeout(ReadingClock::duration timeout);

  // A single dashboard callback can refresh all widgets. A zero minimum interval
  // uses GTK's normal frame coalescing. A positive interval defers data updates
  // until refresh() or a later update reaches that interval.
  void set_refresh_interval(ReadingClock::duration interval);
  void refresh(ReadingClock::time_point now = ReadingClock::now());

protected:
  using Context = Cairo::RefPtr<Cairo::Context>;

  GaugeWidget(int preferred_width, int preferred_height);
  void data_changed();
  bool tracks_freshness() const { return stale_timeout_ > ReadingClock::duration::zero(); }
  void set_accessible_name(const std::string& name);
  void set_accessible_readout(const std::string& value, DataQuality quality) const;
  template<class T>
  DataQuality quality(const Reading<T>& reading) const {
    return reading.quality_at(render_time_, stale_timeout_);
  }

  const GaugeTheme& appearance() const { return palette_; }
  void set_palette(const GaugeTheme& theme) { palette_ = theme; invalidate_static(); }
  void begin_render();
  void invalidate_static();
  const Cairo::RefPtr<Cairo::ImageSurface>& static_surface() const { return static_; }
  Cairo::RefPtr<Cairo::Context> build_static(int width, int height);
  bool static_matches(int width, int height) const;
  void paint_static(const Context& cr, double x = 0, double y = 0, double scale = 1) const;
  bool static_at_device_scale() const;
  int static_width() const { return cache_width_; }

private:
  GaugeTheme palette_;
  mutable std::string accessible_readout_;
  ReadingClock::duration stale_timeout_{};
  ReadingClock::duration refresh_interval_{};
  ReadingClock::time_point last_draw_request_{};
  ReadingClock::time_point render_time_ = ReadingClock::now();
  bool pending_ = false;
  bool redraw_queued_ = false;
  bool explicit_time_ = false;
  Cairo::RefPtr<Cairo::ImageSurface> static_;
  int cache_width_ = 0;
  int cache_height_ = 0;
  int cache_scale_ = 0;
};

const char* quality_text(DataQuality quality);
const Gdk::RGBA& quality_color(const GaugeTheme& theme, DataQuality quality);

} // namespace gtk_gauges
