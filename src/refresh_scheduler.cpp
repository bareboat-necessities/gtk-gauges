#include "refresh_scheduler.hpp"
#include "gauge_widget.hpp"

#include <glib.h>

#include <map>
#include <unordered_map>

namespace gtk_gauges {

struct RefreshScheduler::State {
  using Deadlines = std::multimap<ReadingClock::time_point, GaugeWidget*>;
  Deadlines deadlines;
  std::unordered_map<GaugeWidget*, Deadlines::iterator> registrations;
  GSource* source = nullptr;
  std::size_t wakeups = 0;

  ~State() {
    if (!source) return;
    g_source_destroy(source);
    g_source_unref(source);
  }

  void arm() {
    if (deadlines.empty()) {
      if (source) g_source_set_ready_time(source, -1);
      return;
    }
    if (!source) {
      static GSourceFuncs funcs{
        nullptr, nullptr,
        [](GSource*, GSourceFunc callback, gpointer data) { return callback(data); },
        nullptr, nullptr, nullptr
      };
      source = g_source_new(&funcs, sizeof(GSource));
      g_source_set_name(source, "gtk-gauges refresh deadlines");
      g_source_set_callback(source, [](gpointer data) -> gboolean {
        static_cast<State*>(data)->dispatch();
        return G_SOURCE_CONTINUE;
      }, this, nullptr);
      g_source_attach(source, g_main_context_default());
    }

    using Microseconds = std::chrono::duration<long double, std::micro>;
    const gint64 now = g_get_monotonic_time();
    const auto remaining = Microseconds(deadlines.begin()->first.time_since_epoch()) -
        Microseconds(ReadingClock::now().time_since_epoch());
    const auto delay = std::max(0.0L, std::ceil(remaining.count()));
    const gint64 ready = delay >= static_cast<long double>(G_MAXINT64 - now)
        ? G_MAXINT64 : now + static_cast<gint64>(delay);
    g_source_set_ready_time(source, ready);
  }

  void dispatch() {
    ++wakeups;
    const auto now = ReadingClock::now();
    while (!deadlines.empty() && deadlines.begin()->first <= now) {
      auto* widget = deadlines.begin()->second;
      registrations.erase(widget);
      deadlines.erase(deadlines.begin());
      widget->deadline_reached(now);
    }
    arm();
  }
};

RefreshScheduler::RefreshScheduler() : state_(std::make_unique<State>()) {}
RefreshScheduler::~RefreshScheduler() = default;

std::size_t RefreshScheduler::pending_count() const { return state_->deadlines.size(); }
std::size_t RefreshScheduler::wakeup_count() const { return state_->wakeups; }

void RefreshScheduler::update(GaugeWidget& widget, std::optional<ReadingClock::time_point> deadline) {
  auto& state = *state_;
  const auto existing = state.registrations.find(&widget);
  if (existing != state.registrations.end()) {
    if (deadline == existing->second->first) return;
    state.deadlines.erase(existing->second);
    state.registrations.erase(existing);
  } else if (!deadline) {
    return;
  }
  if (deadline) state.registrations.emplace(&widget, state.deadlines.emplace(*deadline, &widget));
  state.arm();
}

} // namespace gtk_gauges
