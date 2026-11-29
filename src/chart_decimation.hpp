#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>

namespace gtk_gauges::detail {

struct TracePoint {
  double x;
  double value;
};

struct TracePointLess {
  bool operator()(const std::pair<std::size_t, TracePoint>& a,
                  const std::pair<std::size_t, TracePoint>& b) const {
    return a.first < b.first;
  }
};

// Each contiguous pixel column emits its first, min, max and last timestamps.
template<class Visit, class Emit>
void decimate_trace(double pixels_per_unit, bool bearing, Visit visit, Emit emit,
                    std::optional<TracePoint> entry = {}, std::optional<TracePoint> exit = {}) {
  using Indexed = std::pair<std::size_t, TracePoint>;
  std::array<Indexed, 4> bucket{};
  std::size_t index = 0;
  double column = 0.0;
  std::optional<double> previous;
  bool occupied = false;
  const auto flush = [&] {
    if (!occupied) return;
    auto points = bucket;
    std::sort(points.begin(), points.end(), TracePointLess{});
    emit(points.front().second);
    for (std::size_t i = 1; i < points.size(); ++i) {
      if (points[i].first != points[i - 1].first) emit(points[i].second);
    }
    occupied = false;
  };

  const auto consume = [&](std::optional<TracePoint> point) {
    const auto sequence = index++;
    if (!point) {
      flush();
      if (previous) emit(std::nullopt);
      previous.reset();
      return;
    }

    const double pixel = std::floor(point->x * pixels_per_unit);
    const bool crosses_north = bearing && previous && std::abs(point->value - *previous) > 180.0;
    previous = point->value;
    const bool spans_half_turn = bearing && occupied &&
        (point->value - bucket[1].second.value > 180.0 ||
         bucket[2].second.value - point->value > 180.0);
    if (pixel != column || crosses_north || spans_half_turn) flush();
    if (!occupied) {
      bucket.fill({sequence, *point});
      column = pixel;
      occupied = true;
    } else {
      if (point->value < bucket[1].second.value) bucket[1] = {sequence, *point};
      if (point->value > bucket[2].second.value) bucket[2] = {sequence, *point};
      bucket[3] = {sequence, *point};
    }
  };
  if (entry) consume(entry);
  // A normalized bearing block fits a run only if neither its own range nor
  // its union with the current column's extrema can span a half turn.
  const auto fits_bearing_run = [&](double x, double low, double high) {
    if (high - low > 180.0) return false;
    if (!occupied || std::floor(x * pixels_per_unit) != column) return true;
    return std::max(high, bucket[2].second.value) - std::min(low, bucket[1].second.value) <= 180.0;
  };
  if constexpr (std::is_invocable_v<Visit, decltype(consume), decltype(fits_bearing_run)>)
    visit(consume, fits_bearing_run);
  else
    visit(consume);
  if (exit) consume(exit);
  flush();
}

template<class Iterator, class Project, class Emit>
void decimate_trace(Iterator begin, Iterator end, double pixels_per_unit, bool bearing,
                    Project project, Emit emit,
                    std::optional<TracePoint> entry = {}, std::optional<TracePoint> exit = {}) {
  decimate_trace(pixels_per_unit, bearing, [&](const auto& consume) {
    for (; begin != end; ++begin) consume(project(*begin));
  }, emit, entry, exit);
}

} // namespace gtk_gauges::detail
