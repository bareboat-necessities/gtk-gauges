#include "chart_decimation.hpp"
#include "environment_gauges.hpp"
#include "marine_drawing.hpp"
#include "measurement.hpp"
#include "test_support.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <vector>

using namespace gtk_gauges;
using namespace std::chrono_literals;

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
