#include "gauge_widget.hpp"

#include <gtk/gtk.h>
#include <glibmm/ustring.h>

namespace gtk_gauges {

GaugeWidget::GaugeWidget(int preferred_width, int preferred_height) {
  set_content_width(preferred_width);
  set_content_height(preferred_height);
}

void GaugeWidget::set_accessible_name(const std::string& name) {
  const auto clean = Glib::ustring(name).make_valid();
  gtk_accessible_update_property(GTK_ACCESSIBLE(gobj()), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                 clean.c_str(), -1);
}

void GaugeWidget::set_accessible_readout(const std::string& value, DataQuality status) const {
  std::string description = Glib::ustring(value).make_valid().raw();
  if (status == DataQuality::unavailable) {
    description = "Unavailable";
  } else if (status != DataQuality::valid && !description.ends_with(quality_text(status))) {
    if (!description.empty()) description += " ";
    description += quality_text(status);
  }
  if (description == accessible_readout_) return;
  accessible_readout_ = description;
  gtk_accessible_update_property(GTK_ACCESSIBLE(const_cast<GtkDrawingArea*>(gobj())), GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
                                 description.c_str(), -1);
}

void GaugeWidget::set_stale_timeout(ReadingClock::duration timeout) {
  stale_timeout_ = std::max(ReadingClock::duration::zero(), timeout);
  queue_draw();
}

void GaugeWidget::set_refresh_interval(ReadingClock::duration interval) {
  refresh_interval_ = std::max(ReadingClock::duration::zero(), interval);
  if (pending_) data_changed();
}

void GaugeWidget::data_changed() {
  pending_ = true;
  if (redraw_queued_) return;
  const auto now = ReadingClock::now();
  if (refresh_interval_ == ReadingClock::duration::zero() ||
      now - last_draw_request_ >= refresh_interval_) {
    last_draw_request_ = now;
    redraw_queued_ = true;
    queue_draw();
  }
}

void GaugeWidget::refresh(ReadingClock::time_point now) {
  render_time_ = now;
  explicit_time_ = true;
  if (redraw_queued_) return;
  const auto real_now = ReadingClock::now();
  if ((pending_ || stale_timeout_ > ReadingClock::duration::zero()) &&
      real_now - last_draw_request_ >= refresh_interval_) {
    last_draw_request_ = real_now;
    redraw_queued_ = true;
    queue_draw();
  }
}

void GaugeWidget::begin_render() {
  if (!explicit_time_) render_time_ = ReadingClock::now();
  explicit_time_ = false;
  pending_ = false;
  redraw_queued_ = false;
}

void GaugeWidget::invalidate_static() {
  static_.reset();
  queue_draw();
}

bool GaugeWidget::static_matches(int width, int height) const {
  return static_at_device_scale() && cache_width_ == width && cache_height_ == height;
}

Cairo::RefPtr<Cairo::Context> GaugeWidget::build_static(int width, int height) {
  static_.reset();
  const int scale = get_scale_factor();
  constexpr int max_pixels = 1048576; // At most 4 MiB per cached widget.
  if (width <= 0 || height <= 0 || scale <= 0 || scale > 8 ||
      width > max_pixels / scale || height > max_pixels / scale ||
      max_pixels / (width * scale) < height * scale) return {};
  static_ = Cairo::ImageSurface::create(Cairo::Surface::Format::ARGB32, width * scale, height * scale);
  cairo_surface_set_device_scale(static_->cobj(), scale, scale);
  cache_width_ = width;
  cache_height_ = height;
  cache_scale_ = scale;
  return Cairo::Context::create(static_);
}

bool GaugeWidget::static_at_device_scale() const {
  return static_ && cache_scale_ == get_scale_factor();
}

void GaugeWidget::paint_static(const Context& cr, double x, double y, double scale) const {
  cr->save();
  cr->translate(x, y);
  cr->scale(scale, scale);
  cr->set_source(static_, 0, 0);
  cr->paint();
  cr->restore();
}

const char* quality_text(DataQuality quality) {
  switch (quality) {
    case DataQuality::valid: return "";
    case DataQuality::estimated: return "EST";
    case DataQuality::stale: return "STALE";
    case DataQuality::unavailable: return "—";
    case DataQuality::invalid: return "INVALID";
  }
  return "INVALID";
}

const Gdk::RGBA& quality_color(const GaugeTheme& theme, DataQuality quality) {
  switch (quality) {
    case DataQuality::valid: return theme.text;
    case DataQuality::estimated: return theme.estimated;
    case DataQuality::stale: return theme.stale;
    case DataQuality::unavailable: return theme.missing;
    case DataQuality::invalid: return theme.invalid;
  }
  return theme.invalid;
}

} // namespace gtk_gauges
