#include "time_series_chart.hpp"
#include "marine_drawing.hpp"

#include <gdk/gdkkeysyms.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/eventcontrollerscroll.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/gesturedrag.h>
#include <gtkmm/gesturezoom.h>

#include <algorithm>
#include <cmath>

namespace gtk_gauges {
namespace {

long double seconds_between(TimeSeriesChart::TimePoint a, TimeSeriesChart::TimePoint b) {
  using Wide = std::chrono::duration<long double>;
  return (Wide(a.time_since_epoch()) - Wide(b.time_since_epoch())).count();
}

} // namespace

TimeSeriesChart::~TimeSeriesChart() { detach_controllers(); }

bool TimeSeriesChart::following_clock() const {
  return (!view_start_ && view_scale_ == 1.0) || (return_at_ && ReadingClock::now() >= *return_at_);
}

TimeSeriesChart::View TimeSeriesChart::viewport(TimePoint now) const {
  if (following_clock()) return {-window_.count(), future_window_.count()};
  const auto first = view_start_ ? seconds_between(clamp_view_start(*view_start_, now), now)
                                 : -static_cast<long double>(window_.count()) * view_scale_;
  const auto span = static_cast<long double>(window_.count()) * view_scale_ +
                    static_cast<long double>(future_window_.count()) * view_scale_;
  return first + span > first ? View{first, first + span} : View{-window_.count(), future_window_.count()};
}

TimeSeriesChart::TimePoint TimeSeriesChart::clamp_view_start(TimePoint first, TimePoint now) const {
  const auto default_start = shift_time(now, -static_cast<long double>(window_.count()) * view_scale_);
  TimePoint earliest = default_start;
  TimePoint latest = default_start;
  if (!samples_.empty()) {
    earliest = std::min(earliest, samples_.front().time);
    latest = std::max(latest, std::min(now, samples_.back().time));
  }
  const auto* issue = forecast_at(now);
  if (forecast_active(issue, now)) {
    latest = std::max(latest, std::min(issue->samples.back().time, shift_time(now, future_window_.count())));
  }
  const auto span = static_cast<long double>(window_.count()) * view_scale_ +
                    static_cast<long double>(future_window_.count()) * view_scale_;
  return std::clamp(first, earliest, std::max(default_start, shift_time(latest, -span)));
}

void TimeSeriesChart::touch_view() {
  if (return_delay_ > Seconds::zero())
    return_at_ = shift_time(ReadingClock::now(), return_delay_.count());
  else
    return_at_.reset();
  queue_draw();
}

void TimeSeriesChart::set_return_to_live_after(Seconds delay) {
  if (!std::isfinite(delay.count()) || delay < Seconds::zero()) return;
  if (following_clock()) reset_view();
  return_delay_ = delay;
  if (view_start_) touch_view();
}

bool TimeSeriesChart::zoom_view(double factor, double anchor_fraction) {
  if (!std::isfinite(factor) || factor <= 0 || !std::isfinite(anchor_fraction)) return false;
  if (following_clock()) reset_view();
  const double zoom = std::clamp(view_scale_ / factor, 1.0 / 64.0, 1.0);
  if (zoom == view_scale_) return false;
  const auto now = display_now();
  const auto view = viewport(now);
  const auto relative = std::clamp(anchor_fraction, 0.0, 1.0);
  const auto offset = view.first + view.span() * relative * (1.0 - zoom / view_scale_);
  view_scale_ = zoom;
  view_start_ = clamp_view_start(shift_time(now, offset), now);
  touch_view();
  return true;
}

bool TimeSeriesChart::pan_view(double fraction) {
  if (!std::isfinite(fraction) || fraction == 0) return false;
  if (following_clock()) reset_view();
  const auto now = display_now();
  const auto view = viewport(now);
  const auto prior = clamp_view_start(shift_time(now, view.first), now);
  const auto start = clamp_view_start(shift_time(now, view.first + view.span() * std::clamp(fraction, -1.0, 1.0)), now);
  if (start == prior) return false;
  view_start_ = start;
  touch_view();
  return true;
}

void TimeSeriesChart::reset_view() {
  if (!view_start_ && view_scale_ == 1.0 && !cursor_fraction_) return;
  view_start_.reset();
  view_scale_ = 1.0;
  return_at_.reset();
  cursor_fraction_.reset();
  queue_draw();
}

std::optional<double> TimeSeriesChart::pointer_fraction(double x, double y) const {
  const auto transform = drawing::fit_box(get_width(), get_height(), chart_width, chart_height);
  if (transform.scale <= 0.0 || !std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
  const auto point = transform.to_design({x, y});
  if (point.x < left || point.x > right || point.y < top || point.y > bottom) return std::nullopt;
  return (point.x - left) / (right - left);
}

void TimeSeriesChart::move_cursor(std::optional<double> fraction) {
  if (cursor_fraction_ == fraction) return;
  cursor_fraction_ = fraction;
  queue_draw();
}

void TimeSeriesChart::detach_controllers() {
  for (auto& connection : controller_connections_) connection.disconnect();
  controller_connections_.clear();
  for (const auto& controller : controllers_) remove_controller(controller);
  controllers_.clear();
}

void TimeSeriesChart::set_interaction_enabled(bool enabled) {
  if (enabled == !controllers_.empty()) return;
  set_focusable(enabled);
  if (!enabled) {
    detach_controllers();
    reset_view();
    return;
  }

  controller_connections_.reserve(11);
  controllers_.reserve(6);
  const auto attach = [&](const auto& controller) {
    add_controller(controller);
    controllers_.push_back(controller);
  };
  auto motion = Gtk::EventControllerMotion::create();
  controller_connections_.push_back(motion->signal_motion().connect([this](double x, double y) { move_cursor(pointer_fraction(x, y)); }));
  controller_connections_.push_back(motion->signal_leave().connect([this] { move_cursor({}); }));
  attach(motion);

  auto click = Gtk::GestureClick::create();
  controller_connections_.push_back(click->signal_pressed().connect([this](int count, double x, double y) {
    if (auto position = pointer_fraction(x, y)) {
      grab_focus();
      if (count == 2) reset_view();
      else move_cursor(position);
    }
  }));
  attach(click);

  auto drag = Gtk::GestureDrag::create();
  controller_connections_.push_back(drag->signal_drag_begin().connect([this, drag = drag.get()](double x, double y) {
    drag_offset_ = 0;
    if (!pointer_fraction(x, y)) drag->set_state(Gtk::EventSequenceState::DENIED);
  }));
  controller_connections_.push_back(drag->signal_drag_update().connect([this](double x, double) {
    const double scale = drawing::fit_box(get_width(), get_height(), chart_width, chart_height).scale;
    if (scale > 0.0) pan_view((drag_offset_ - x) / ((right - left) * scale));
    drag_offset_ = x;
  }));
  controller_connections_.push_back(drag->signal_drag_end().connect([this](double, double) { move_cursor(std::nullopt); }));
  attach(drag);

  auto scroll = Gtk::EventControllerScroll::create();
  scroll->set_flags(Gtk::EventControllerScroll::Flags::BOTH_AXES);
  controller_connections_.push_back(scroll->signal_scroll().connect([this](double dx, double dy) {
    if (dy != 0.0) return zoom_view(std::exp(-0.24 * dy), cursor_fraction_.value_or(0.5));
    return pan_view(dx * 0.12);
  }, false));
  attach(scroll);

  auto pinch = Gtk::GestureZoom::create();
  controller_connections_.push_back(pinch->signal_begin().connect([this](Gdk::EventSequence*) { pinch_scale_ = 1.0; }));
  controller_connections_.push_back(pinch->signal_scale_changed().connect([this](double scale) {
    if (scale > 0.0 && std::isfinite(scale)) {
      zoom_view(scale / pinch_scale_, cursor_fraction_.value_or(0.5));
      pinch_scale_ = scale;
    }
  }));
  attach(pinch);

  auto key = Gtk::EventControllerKey::create();
  controller_connections_.push_back(key->signal_key_pressed().connect([this](guint symbol, guint, Gdk::ModifierType) {
    switch (symbol) {
      case GDK_KEY_Home:
      case GDK_KEY_Escape: reset_view(); return true;
      case GDK_KEY_plus:
      case GDK_KEY_equal: return zoom_view(1.5);
      case GDK_KEY_minus: return zoom_view(1.0 / 1.5);
      case GDK_KEY_Left:
      case GDK_KEY_Right: {
        const double step = symbol == GDK_KEY_Left ? -0.025 : 0.025;
        move_cursor(std::clamp(cursor_fraction_.value_or(0.5) + step, 0.0, 1.0));
        return true;
      }
      default: return false;
    }
  }, false));
  attach(key);
}

} // namespace gtk_gauges
