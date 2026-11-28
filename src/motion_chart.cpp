#include "ins_gauges.hpp"

namespace gtk_gauges {
namespace {

TimeSeriesChart::Options motion_options(MotionChart::Motion motion) {
  using Scale = TimeSeriesChart::Scale;
  using Accent = TimeSeriesChart::Accent;
  switch (motion) {
    case MotionChart::Motion::heave: return {"HEAVE", " m", 0.1, 2, Scale::symmetric_zero};
    case MotionChart::Motion::yaw: return {"YAW · CONTINUOUS", "°", 5.0, 1, Scale::continuous_degrees, Accent::amber};
    case MotionChart::Motion::sway: return {"SWAY", " m", 0.1, 2, Scale::symmetric_zero, Accent::green};
    case MotionChart::Motion::surge: return {"SURGE", " m", 0.1, 2, Scale::symmetric_zero};
  }
  return {};
}

} // namespace

MotionChart::MotionChart(Motion motion) : TimeSeriesChart(motion_options(motion)) {}

} // namespace gtk_gauges
