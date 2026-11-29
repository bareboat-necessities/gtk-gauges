#include "refresh_scheduler.hpp"
#include "gauge_widget.hpp"

#include <map>
#include <unordered_map>

namespace gtk_gauges {

struct RefreshScheduler::State : std::enable_shared_from_this<State> {
  using Deadlines = std::multimap<ReadingClock::time_point, GaugeWidget*>;
  Deadlines deadlines;
  std::unordered_map<GaugeWidget*, Deadlines::iterator> registrations;
  GMainContext* const context;
  GSource* source = nullptr;
  std::size_t wakeups = 0;

  explicit State(GMainContext* context)
      : context(g_main_context_ref(context ? context : g_main_context_default())) {}

  ~State() { g_main_context_unref(context); }

  void stop() {
    registrations.clear();
    deadlines.clear();
    if (!source) return;
    g_source_destroy(source);
    g_source_unref(source);
    source = nullptr;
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
      auto binding = std::make_unique<std::weak_ptr<State>>(weak_from_this());
      source = g_source_new(&funcs, sizeof(GSource));
      g_source_set_name(source, "gtk-gauges refresh deadlines");
      g_source_set_callback(source, [](gpointer data) -> gboolean {
        const auto state = static_cast<std::weak_ptr<State>*>(data)->lock();
        if (!state) return G_SOURCE_REMOVE;
        state->dispatch();
        return state->source ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
      }, binding.release(), [](gpointer data) { delete static_cast<std::weak_ptr<State>*>(data); });
      g_source_attach(source, context);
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

RefreshScheduler::RefreshScheduler() : RefreshScheduler(nullptr) {}
RefreshScheduler::RefreshScheduler(GMainContext* context) : state_(std::make_shared<State>(context)) {}
RefreshScheduler::~RefreshScheduler() { state_->stop(); }

std::size_t RefreshScheduler::pending_count() const { return state_->deadlines.size(); }
std::size_t RefreshScheduler::wakeup_count() const { return state_->wakeups; }

void RefreshScheduler::update(GaugeWidget& widget, std::optional<ReadingClock::time_point> deadline) {
  auto& state = *state_;
  auto existing = state.registrations.find(&widget);
  if (existing != state.registrations.end()) {
    const auto prior = existing->second;
    if (deadline == prior->first) return;
    if (deadline) existing->second = state.deadlines.emplace(*deadline, &widget);
    else state.registrations.erase(existing);
    state.deadlines.erase(prior);
  } else if (deadline) {
    const auto entry = state.deadlines.emplace(*deadline, &widget);
    try {
      state.registrations.emplace(&widget, entry);
    } catch (...) {
      state.deadlines.erase(entry);
      throw;
    }
  } else {
    return;
  }
  state.arm();
}

} // namespace gtk_gauges
