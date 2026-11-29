#include "chart_decimation.hpp"
#include "environment_gauges.hpp"
#include "marine_drawing.hpp"
#include "measurement.hpp"
#include "test_support.hpp"
#include "trace_index.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <deque>
#include <random>
#include <vector>

using namespace gtk_gauges;
using namespace std::chrono_literals;

namespace {
using Point = std::optional<detail::TracePoint>;

// Reference reducer over consecutive nonmissing samples in one column.
std::vector<Point> reference(const std::deque<Point>& points, std::size_t first, std::size_t last) {
  std::vector<Point> output;
  for (std::size_t i = first; i < last;) {
    if (!points[i]) {
      if (!output.empty() && output.back()) output.push_back({});
      ++i;
      continue;
    }
    const auto pixel = std::floor(points[i]->x);
    const auto begin = i;
    auto minimum = i, maximum = i;
    while (++i < last && points[i] && std::floor(points[i]->x) == pixel) {
      if (points[i]->value < points[minimum]->value) minimum = i;
      if (points[i]->value > points[maximum]->value) maximum = i;
    }
    std::array indices{begin, minimum, maximum, i - 1};
    std::sort(indices.begin(), indices.end());
    for (auto it = indices.begin(), end = std::unique(indices.begin(), indices.end()); it != end; ++it)
      output.push_back(points[*it]);
  }
  return output;
}

void indexed_traces() {
  constexpr double extreme = std::numeric_limits<double>::max();
  std::mt19937 random(1234);
  for (const auto count : {1000, 10000, 50000, 100000, 250000}) {
    for (int dataset = 0; dataset < 5; ++dataset) {
      std::deque<Point> points;
      detail::TraceIndex index;
      double x = 0;
      const auto value_at = [&](std::size_t i) -> std::optional<double> {
        return points[i] ? std::optional{points[i]->value} : std::nullopt;
      };
      for (int i = 0; i < count + 113; ++i) {
        x += dataset == 1 ? 0.004 * (random() % 40 + 1) : dataset == 2 ? 7.0 : 100.0 / count;
        double value = dataset == 3 ? i * 1.2 : static_cast<int>(random() % 31) - 15.0;
        if (i % 1207 == 0) value = extreme;
        if (i % 1213 == 0) value = -extreme;
        const bool gap = dataset == 4 && (i % 47 == 0 || i % 1200 < 100);
        points.push_back(gap ? std::nullopt : Point{detail::TracePoint{x, value}});
        index.append(points.size() - 1, value_at(points.size() - 1));
        if (i % 317 == 0) {
          points.back() = detail::TracePoint{x, -77};
          index.replace_last(points.size(), value_at);
        }
        if (points.size() > static_cast<std::size_t>(count)) {
          points.pop_front();
          index.pop_front();
        }
      }
      for (const auto& [first, last] : std::array{
          std::pair<std::size_t, std::size_t>{0, points.size()}, std::pair{points.size() / 7, points.size() / 3}}) {
        double low = extreme, high = -extreme;
        const auto include = [&](std::optional<double> value) {
          if (value) {
            low = std::min(low, *value);
            high = std::max(high, *value);
          }
        };
        index.visit(first, last, [&](const auto& block, std::size_t) {
          if (block.valid) {
            include(block.minimum);
            include(block.maximum);
          }
          return true;
        }, [&](std::size_t i) { include(value_at(i)); });
        const auto expected = reference(points, first, last);
        double reference_low = extreme, reference_high = -extreme;
        for (const auto& point : expected) {
          if (point) {
            reference_low = std::min(reference_low, point->value);
            reference_high = std::max(reference_high, point->value);
          }
        }
        CHECK(low == reference_low && high == reference_high);
        std::vector<Point> actual;
        detail::decimate_trace(1.0, false, [&](const auto& consume) {
          index.visit_decimated(first, last,
              [&](std::size_t a, std::size_t b) {
                return points[a] && points[b] && std::floor(points[a]->x) == std::floor(points[b]->x);
              }, [&](std::size_t i) { consume(points[i]); });
        }, [&](Point point) { actual.push_back(point); });
        CHECK(actual.size() == expected.size());
        for (std::size_t i = 0; i < actual.size(); ++i) {
          CHECK(actual[i].has_value() == expected[i].has_value());
          if (actual[i]) CHECK(actual[i]->x == expected[i]->x && actual[i]->value == expected[i]->value);
        }
      }
    }
  }
}

void indexed_bearings() {
  std::mt19937 random(885);
  for (int pattern = 0; pattern < 6; ++pattern) {
    detail::TraceIndex index;
    std::deque<Point> points;
    for (std::size_t i = 0; i < 251135; ++i) {
      const auto x = pattern == 0 ? 0.75 : i / 700.0 + (i % 15) * 0.00001;
      const auto value = pattern == 1 ? (i % 2 ? 359.0 : 0.0) :
          pattern == 2 ? (i % 7 ? i % 180 : 270.0) :
          pattern == 3 ? std::fmod(i / 550.0 + 350.0, 360.0) :
          pattern == 4 ? (i % 3300 < 100 ? 250.0 : random() % 180) : random() % 31 + 35.0;
      const auto sample = (pattern == 4 && i % 1234 < 4) ? Point{} : detail::TracePoint{x, value};
      index.append(points.size(), sample ? std::optional(sample->value) : std::nullopt);
      points.push_back(sample);
      if (i % 512 == 511) {
        points.back() = detail::TracePoint{x, 181};
        index.replace_last(points.size(), [&](std::size_t k) {
          return points[k] ? std::optional(points[k]->value) : std::nullopt;
        });
      }
      if (points.size() > 250000) {
        points.pop_front();
        index.pop_front();
      }
    }

    for (const auto scale : {1.0, 2.0}) {
      const std::size_t first = 117, end = points.size() - 313;
      std::vector<Point> expected, actual;
      const detail::TracePoint entry{points[first]->x, 359}, exit{points[end - 1]->x, 1};
      detail::decimate_trace(points.begin() + first, points.begin() + end, scale, true,
          [](Point p) { return p; }, [&](Point p) { expected.push_back(p); }, entry, exit);
      detail::decimate_trace(scale, true, [&](const auto& consume, const auto& fits) {
        index.visit_decimated(first, end, [&](std::size_t a, std::size_t b, double low, double high) {
          return std::floor(points[a]->x * scale) == std::floor(points[b]->x * scale) &&
              fits(points[a]->x, low, high);
        }, [&](std::size_t i) { consume(points[i]); });
      }, [&](Point p) { actual.push_back(p); }, entry, exit);
      CHECK(actual.size() == expected.size());
      for (std::size_t i = 0; i < actual.size(); ++i) {
        CHECK(actual[i].has_value() == expected[i].has_value());
        if (actual[i]) CHECK(actual[i]->x == expected[i]->x && actual[i]->value == expected[i]->value);
      }
    }
  }
}

} // namespace

int main() {
  constexpr auto maximum = std::numeric_limits<double>::max();
  constexpr auto infinity = std::numeric_limits<double>::infinity();
  constexpr auto nan = std::numeric_limits<double>::quiet_NaN();
  CHECK(!normalize_bearing(nan) && !normalize_bearing(infinity) && !normalize_relative(-infinity));
  CHECK(normalize_bearing(-720) == 0 && normalize_bearing(1441) == 1);
  CHECK(normalize_bearing(-15) == 345 && normalize_relative(345) == -15);
  CHECK(normalize_relative(-180) == 180 && normalize_relative(540) == 180);
  CHECK(normalize_relative(-181) == 179 && normalize_relative(181) == -179);
  CHECK(normalize_bearing(maximum) && !std::signbit(*normalize_bearing(-0.0)));
  CHECK(valid_range(-maximum, maximum) && !valid_range(5, 5) && !valid_range(5, 4));
  CHECK(!valid_range(0, infinity) && !valid_range(nan, 0));
  CHECK(scale_fraction(0, -maximum, maximum) == 0.5);
  CHECK(scale_fraction(-maximum, -maximum, maximum) == 0);
  CHECK(scale_fraction(maximum, -maximum, maximum) == 1);
  CHECK(scale_fraction(10, 11, 15) == 0 && scale_fraction(100, 11, 15) == 1);
  CHECK(scale_fraction(std::nextafter(maximum, 0), std::nextafter(maximum, 0), maximum) == 0);
  CHECK(drawing::number(-0.00005, 2) == "0.00");
  CHECK(drawing::number(nan) == "—" && drawing::number(infinity) == "—");
  CHECK(drawing::number(maximum).find("e+308") != std::string::npos);

  const auto now = ReadingClock::time_point{} + 4s;
  const Reading<double> zero{0, now, DataQuality::valid};
  CHECK(zero.quality_at(now + 999ms, 1s) == DataQuality::valid);
  CHECK(zero.quality_at(now + 1s, 1s) == DataQuality::stale);
  CHECK(zero.quality_at(ReadingClock::time_point::max(), 0ms) == DataQuality::valid);
  CHECK(Reading<double>{}.quality_at(now, 1s) == DataQuality::unavailable);
  CHECK(finite_reading({nan, now, DataQuality::valid}).quality == DataQuality::invalid);
  CHECK(!finite_reading({-infinity, now, DataQuality::estimated}).value);
  CHECK(!percent_reading({101, now, DataQuality::valid}).value);
  CHECK(!nonnegative_reading({-1, now, DataQuality::valid}).value);
  CHECK(Reading<double>{7, now, DataQuality::estimated}.quality_at(now, 1s) == DataQuality::estimated);

  using Metric = EnvironmentalMetric;
  using Unit = EnvironmentalUnit;
  CHECK(convert_environmental_value(Metric::air_temperature, Unit::fahrenheit, 0) == 32);
  CHECK(convert_environmental_value(Metric::sea_temperature, Unit::fahrenheit, -40) == -40);
  CHECK(convert_environmental_value(Metric::pressure, Unit::kilopascals, 1010) == 101);
  CHECK(std::abs(convert_environmental_value(Metric::depth, Unit::feet, 0.3048).value() - 1.0) < 1e-12);
  CHECK(convert_environmental_value(Metric::wind_speed, Unit::kilometers_per_hour, 1) == 1.852);
  CHECK(!convert_environmental_value(Metric::humidity, Unit::feet, 15));
  CHECK(!convert_environmental_value(Metric::tide_elevation, Unit::feet, maximum));
  CHECK(!convert_environmental_value(Metric::pressure, Unit::native, 0));
  CHECK(convert_environmental_value(Metric::current_direction, Unit::native, -1) == 359);

  CHECK(finite_reading({5, now, static_cast<DataQuality>(100)}).quality == DataQuality::invalid);
  CHECK(drawing::fit_box(600, 200, 420, 200).to_design({90, 50}).x == 0);
  CHECK(drawing::fit_box(nan, 200, 420, 200).scale == 0);
  indexed_traces();
  indexed_bearings();

  const auto north = drawing::polar({0, 0}, 10, 0);
  const auto starboard = drawing::polar({0, 0}, 10, 90);
  const auto port = drawing::polar({0, 0}, 10, -90);
  CHECK(north.x == 0 && north.y == -10 && starboard.x == 10 && port.x == -10);

  using Point = std::optional<detail::TracePoint>;
  const auto reduce = [](const auto& input, bool bearing) {
    std::vector<Point> output;
    detail::decimate_trace(input.begin(), input.end(), 1, bearing,
        [](Point point) { return point; }, [&](Point point) { output.push_back(point); });
    return output;
  };
  const std::vector<Point> waveform{{{0.01, 0}}, {{0.02, 1}}, {{0.03, 12}},
      {{0.04, -7}}, {{0.05, 1}}, {{0.06, 3}}, {}, {{0.07, 5}}, {{0.08, 2}}};
  const auto reduced = reduce(waveform, false);
  CHECK(reduced.size() == 7 && reduced[1]->value == 12 && reduced[2]->value == -7);
  CHECK(!reduced[4] && reduced[5]->value == 5 && reduced[6]->value == 2);
  const std::vector<Point> bearing{{{0.01, 355}}, {{0.02, 359}}, {{0.03, 0}}, {{0.04, 5}}};
  const auto wrapped = reduce(bearing, true);
  CHECK(wrapped.size() == 4 && wrapped[1]->value == 359 && wrapped[2]->value == 0);
  const std::vector<Point> gradual{{{0.01, 10}}, {{0.02, 130}}, {{0.03, 270}}, {{0.04, 320}}};
  const auto unwrapped = reduce(gradual, true);
  for (std::size_t i = 1; i < unwrapped.size(); ++i)
    CHECK(std::abs(unwrapped[i]->value - unwrapped[i - 1]->value) <= 180);
}
