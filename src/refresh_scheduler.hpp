#pragma once

#include <cstddef>
#include <memory>
#include <glib.h>

#include "measurement.hpp"

namespace gtk_gauges {

class GaugeWidget;

// Share one instance among the instruments in a window or dashboard. Widgets
// retain it while attached. Construct, use and release it on the GTK thread.
class RefreshScheduler {
public:
  RefreshScheduler();
  // The context is retained. Iterate it on the same GTK UI thread.
  explicit RefreshScheduler(GMainContext* context);
  ~RefreshScheduler();
  RefreshScheduler(const RefreshScheduler&) = delete;
  RefreshScheduler& operator=(const RefreshScheduler&) = delete;

  std::size_t pending_count() const;
  std::size_t wakeup_count() const;

private:
  friend class GaugeWidget;
  void update(GaugeWidget& widget, std::optional<ReadingClock::time_point> deadline);

  struct State;
  std::shared_ptr<State> state_;
};

} // namespace gtk_gauges
