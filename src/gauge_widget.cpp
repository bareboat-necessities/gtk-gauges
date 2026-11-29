#include "gauge_widget.hpp"

#include <gtk/gtk.h>
#include <glibmm/ustring.h>

namespace gtk_gauges {

GaugeWidget::GaugeWidget(int preferred_width, int preferred_height) {
  set_content_width(preferred_width);
  set_content_height(preferred_height);
  property_scale_factor().signal_changed().connect(sigc::mem_fun(*this, &GaugeWidget::invalidate_static));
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

namespace {
using Time = ReadingClock::time_point;
using Duration = ReadingClock::duration;

Time add_delay(Time time, Duration delay) {
  return time > Time::max() - delay ? Time::max() : time + delay;
}
} // namespace

GaugeWidget::~GaugeWidget() {
  if (scheduler_) scheduler_->update(*this, {});
}

void GaugeWidget::on_map() {
  Gtk::DrawingArea::on_map();
  request_draw(ReadingClock::now());
}

void GaugeWidget::on_unmap() {
  if (scheduler_) scheduler_->update(*this, {});
  redraw_queued_ = false;
  Gtk::DrawingArea::on_unmap();
}

void GaugeWidget::set_stale_timeout(Duration timeout) {
  timeout = std::max(Duration::zero(), timeout);
  if (timeout == stale_timeout_) return;
  stale_timeout_ = timeout;
  freshness_deadline_.reset();
  queue_draw();
}

void GaugeWidget::set_refresh_interval(Duration interval) {
  refresh_interval_ = std::max(Duration::zero(), interval);
  schedule(ReadingClock::now());
}

void GaugeWidget::set_refresh_scheduler(std::shared_ptr<RefreshScheduler> scheduler) {
  if (scheduler == scheduler_) return;
  if (scheduler_) scheduler_->update(*this, {});
  scheduler_ = std::move(scheduler);
  schedule(ReadingClock::now());
}

void GaugeWidget::data_changed() {
  if (pending_) return;
  pending_ = true;
  schedule(ReadingClock::now());
}

void GaugeWidget::refresh(Time now) {
  render_time_ = now;
  explicit_time_ = true;
  if (pending_ || tracks_freshness()) {
    pending_ = true;
    schedule(ReadingClock::now());
  }
}

GaugeWidget::RenderScope::RenderScope(GaugeWidget& widget) : widget_(widget) { widget_.begin_render(); }
GaugeWidget::RenderScope::~RenderScope() { widget_.finish_render(); }

void GaugeWidget::begin_render() {
  if (!explicit_time_) render_time_ = ReadingClock::now();
  pending_ = false;
  redraw_queued_ = false;
  freshness_deadline_.reset();
  content_deadline_.reset();
}

void GaugeWidget::finish_render() {
  explicit_time_ = false;
  if (get_mapped() || scheduler_) schedule(ReadingClock::now(), true);
}

void GaugeWidget::track_freshness(Time timestamp) const {
  // An explicitly timed frame is a one-shot snapshot. Resume from real
  // reception time on the next frame, even if the explicit cursor was earlier.
  const auto deadline = add_delay(timestamp, stale_timeout_);
  if (!freshness_deadline_ || deadline < *freshness_deadline_)
    freshness_deadline_ = deadline;
}

void GaugeWidget::set_content_deadline(Time deadline) const {
  if (!content_deadline_ || deadline < *content_deadline_) content_deadline_ = deadline;
}

void GaugeWidget::defer_cache_settlement(Duration quiet_period) {
  cache_deadline_ = add_delay(ReadingClock::now(), quiet_period);
}

bool GaugeWidget::cache_settling() const {
  return cache_deadline_ && ReadingClock::now() < *cache_deadline_;
}

void GaugeWidget::schedule(Time now, bool during_render) {
  std::optional<Time> deadline;
  if (get_mapped() && !redraw_queued_) {
    const Time earliest = last_draw_request_ ? add_delay(*last_draw_request_, refresh_interval_) : now;
    const auto consider = [&](std::optional<Time> candidate) {
      if (candidate && (!deadline || *candidate < *deadline)) deadline = candidate;
    };
    if (pending_) consider(earliest);
    if (freshness_deadline_) consider(std::max(earliest, *freshness_deadline_));
    if (content_deadline_) consider(std::max(earliest, *content_deadline_));
    consider(cache_deadline_);
    if (!during_render && deadline && *deadline <= now) {
      request_draw(now);
      return;
    }
  }
  if (deadline && !scheduler_) scheduler_ = std::make_shared<RefreshScheduler>();
  if (scheduler_) scheduler_->update(*this, deadline);
}

void GaugeWidget::deadline_reached(Time now) { request_draw(now); }

void GaugeWidget::request_draw(Time now) {
  if (scheduler_) scheduler_->update(*this, {});
  last_draw_request_ = now;
  redraw_queued_ = true;
  queue_draw();
}

void GaugeWidget::invalidate_static() {
  static_.reset();
  cache_deadline_.reset();
  queue_draw();
}

bool GaugeWidget::static_matches(int width, int height) const {
  return static_at_device_scale() && cache_width_ == width && cache_height_ == height;
}

Cairo::RefPtr<Cairo::Context> GaugeWidget::build_static(int width, int height) {
  static_.reset();
  cache_deadline_.reset();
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
