#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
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
template<class Iterator, class Project, class Emit>
void decimate_trace(Iterator begin, Iterator end, double pixels_per_unit, bool bearing,
                    Project project, Emit emit) {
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

  for (; begin != end; ++begin, ++index) {
    const auto point = project(*begin);
    if (!point) {
      flush();
      if (previous) emit(std::nullopt);
      previous.reset();
      continue;
    }

    const double pixel = std::floor(point->x * pixels_per_unit);
    const bool crosses_north = bearing && previous && std::abs(point->value - *previous) > 180.0;
    previous = point->value;
    const bool spans_half_turn = bearing && occupied &&
        (point->value - bucket[1].second.value > 180.0 ||
         bucket[2].second.value - point->value > 180.0);
    if (pixel != column || crosses_north || spans_half_turn) flush();
    if (!occupied) {
      bucket.fill({index, *point});
      column = pixel;
      occupied = true;
    } else {
      if (point->value < bucket[1].second.value) bucket[1] = {index, *point};
      if (point->value > bucket[2].second.value) bucket[2] = {index, *point};
      bucket[3] = {index, *point};
    }
  }
  flush();
}

} // namespace gtk_gauges::detail
