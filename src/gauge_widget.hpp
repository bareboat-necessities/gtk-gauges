#pragma once

#include "refresh_scheduler.hpp"
#include "theme.hpp"

#include <cairomm/surface.h>
#include <gtkmm/drawingarea.h>

namespace gtk_gauges {

// Construct, update, and render on the GTK main thread.
class GaugeWidget : public Gtk::DrawingArea {
public:
  ~GaugeWidget() override;

  void set_stale_timeout(ReadingClock::duration timeout);

  // A positive interval coalesces data-driven redraws. The final pending
  // update is delivered automatically while mapped.
  void set_refresh_interval(ReadingClock::duration interval);
  void set_refresh_scheduler(std::shared_ptr<RefreshScheduler> scheduler);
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
    const auto status = reading.quality_at(render_time_, stale_timeout_);
    if (tracks_freshness() && reading.value && has_indicator(status))
      track_freshness(reading.timestamp);
    return status;
  }

  template<class T>
  bool replace_reading(Reading<T>& current, Reading<T> next) const {
    const bool changed = current.value != next.value || current.quality != next.quality ||
        (tracks_freshness() && next.value && has_indicator(next.quality) && current.timestamp != next.timestamp);
    current = std::move(next);
    return changed;
  }

  const GaugeTheme& appearance() const { return palette_; }
  void set_palette(const GaugeTheme& theme) { palette_ = theme; invalidate_static(); }
  // Legacy custom draw handlers can use begin_render; prefer RenderScope.
  void begin_render();
  class RenderScope {
  public:
    explicit RenderScope(GaugeWidget& widget);
    ~RenderScope();
    RenderScope(const RenderScope&) = delete;
    RenderScope& operator=(const RenderScope&) = delete;
  private:
    GaugeWidget& widget_;
  };
  void set_content_deadline(ReadingClock::time_point deadline) const;
  void defer_cache_settlement(ReadingClock::duration quiet_period);
  bool cache_settling() const;
  void cancel_cache_settlement() { cache_deadline_.reset(); }
  void invalidate_static();
  const Cairo::RefPtr<Cairo::ImageSurface>& static_surface() const { return static_; }
  Cairo::RefPtr<Cairo::Context> build_static(int width, int height);
  bool static_matches(int width, int height) const;
  void paint_static(const Context& cr, double x = 0, double y = 0, double scale = 1) const;
  bool static_at_device_scale() const;
  int static_width() const { return cache_width_; }

private:
  friend class RefreshScheduler;
  void on_map() override;
  void on_unmap() override;
  void finish_render();
  void track_freshness(ReadingClock::time_point timestamp) const;
  void schedule(ReadingClock::time_point now, bool during_render = false);
  void deadline_reached(ReadingClock::time_point now);
  void request_draw(ReadingClock::time_point now);

  GaugeTheme palette_;
  mutable std::string accessible_readout_;
  ReadingClock::duration stale_timeout_{};
  ReadingClock::duration refresh_interval_{};
  std::shared_ptr<RefreshScheduler> scheduler_;
  std::optional<ReadingClock::time_point> last_draw_request_;
  mutable std::optional<ReadingClock::time_point> freshness_deadline_;
  mutable std::optional<ReadingClock::time_point> content_deadline_;
  std::optional<ReadingClock::time_point> cache_deadline_;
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
