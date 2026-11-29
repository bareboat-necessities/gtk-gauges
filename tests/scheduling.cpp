#include "gtk_gauges.hpp"
#include "test_support.hpp"

#include <gtkmm/application.h>
#include <gtkmm/box.h>
#include <gtkmm/window.h>

using namespace gtk_gauges;
using namespace std::chrono_literals;

namespace {

class Probe : public CircularGauge {
public:
  mutable std::optional<double> painted;
  mutable DataQuality status = DataQuality::unavailable;
  mutable unsigned frames = 0;
private:
  std::string readout_text(DataQuality quality) const override {
    ++frames;
    painted = raw_value();
    status = quality;
    return CircularGauge::readout_text(quality);
  }
};

template<class Predicate>
void dispatch_until(Predicate ready) {
  bool timed_out = false;
  const auto timer = g_timeout_add(2000, [](gpointer data) -> gboolean {
    *static_cast<bool*>(data) = true;
    return G_SOURCE_REMOVE;
  }, &timed_out);
  while (!ready() && !timed_out) g_main_context_iteration(nullptr, true);
  if (!timed_out) g_source_remove(timer);
  CHECK(ready());
}

void deliver_final_measurement() {
  Gtk::Window window;
  Probe gauge;
  window.set_child(gauge);
  gauge.set_value(10);
  window.present();
  dispatch_until([&] { return gauge.painted == 10; });
  gauge.set_refresh_interval(240ms);
  gauge.set_value(20);
  gauge.set_value(30);
  dispatch_until([&] { return gauge.painted == 30; });
}

#ifndef GTK_GAUGES_BASELINE_PROBE
void coordinate_dashboard() {
  Gtk::Window window;
  Gtk::Box box;
  auto scheduler = std::make_shared<RefreshScheduler>();
  auto independent = std::make_shared<RefreshScheduler>();
  auto first = std::make_unique<Probe>();
  Probe second;
  for (auto* gauge : {first.get(), &second}) {
    gauge->set_refresh_scheduler(scheduler);
    box.append(*gauge);
  }
  window.set_child(box);
  window.present();
  dispatch_until([&] { return first->frames && second.frames; });
  CHECK(scheduler->pending_count() == 0);
  first->set_refresh_interval(600ms);
  second.set_refresh_interval(160ms);
  first->set_value(100);
  second.set_value(25);
  CHECK(scheduler->pending_count() == 2);
  dispatch_until([&] { return second.painted == 25; });
  CHECK(first->painted != 100 && independent->wakeup_count() == 0);

  first->hide();
  CHECK(scheduler->pending_count() == 0);
  first->set_value(70);
  CHECK(scheduler->pending_count() == 0);
  first->show();
  dispatch_until([&] { return first->painted == 70; });
  first->set_value(80);
  CHECK(scheduler->pending_count() == 1);
  first.reset();
  CHECK(scheduler->pending_count() == 0);

  second.set_refresh_scheduler(independent);
  second.set_refresh_interval(0ms);
  second.set_stale_timeout(160ms);
  second.set_value(9);
  dispatch_until([&] { return second.painted == 9 && second.status == DataQuality::valid; });
  CHECK(independent->pending_count() == 1);
  dispatch_until([&] { return second.status == DataQuality::stale; });
  CHECK(independent->pending_count() == 0 && scheduler->pending_count() == 0);
  second.set_refresh_scheduler({});
  CHECK(independent.use_count() == 1);
}
#endif

} // namespace

int main() {
  auto app = Gtk::Application::create("org.gtk_gauges.scheduling");
  CHECK(app->register_application());
  deliver_final_measurement();
#ifndef GTK_GAUGES_BASELINE_PROBE
  coordinate_dashboard();
#endif
}
