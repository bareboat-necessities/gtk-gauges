#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

namespace gtk_gauges {

enum class DataQuality { valid, estimated, stale, unavailable, invalid };
inline DataQuality checked_quality(DataQuality quality) {
  switch (quality) {
    case DataQuality::valid:
    case DataQuality::estimated:
    case DataQuality::stale:
    case DataQuality::unavailable:
    case DataQuality::invalid: return quality;
  }
  return DataQuality::invalid;
}

using ReadingClock = std::chrono::steady_clock;

template<class T>
struct Reading {
  std::optional<T> value;
  ReadingClock::time_point timestamp{};
  DataQuality quality = DataQuality::unavailable;

  static Reading measured(std::optional<T> value) {
    const auto quality = value ? DataQuality::valid : DataQuality::unavailable;
    return {std::move(value), ReadingClock::now(), quality};
  }

  DataQuality quality_at(ReadingClock::time_point now, ReadingClock::duration timeout) const {
    const auto quality = checked_quality(this->quality);
    if (quality == DataQuality::invalid || quality == DataQuality::unavailable) return quality;
    if (!value) return DataQuality::unavailable;
    using Seconds = std::chrono::duration<long double>;
    if (timeout > ReadingClock::duration::zero() &&
        Seconds(now.time_since_epoch()) - Seconds(timestamp.time_since_epoch()) >= Seconds(timeout))
      return DataQuality::stale;
    return quality;
  }
};

template<class T, class Predicate>
Reading<T> validate_reading(Reading<T> reading, Predicate valid) {
  reading.quality = checked_quality(reading.quality);
  if (reading.quality == DataQuality::invalid || reading.quality == DataQuality::unavailable) {
    reading.value.reset();
  } else if (!reading.value) {
    reading.quality = DataQuality::unavailable;
  } else if (!valid(*reading.value)) {
    reading.value.reset();
    reading.quality = DataQuality::invalid;
  }
  return reading;
}

inline Reading<double> finite_reading(Reading<double> reading) {
  return validate_reading(reading, [](double value) { return std::isfinite(value); });
}

// Clockwise from north or the bow. Both 360° and signed zero become +0°.
inline std::optional<double> normalize_bearing(double degrees) {
  if (!std::isfinite(degrees)) return std::nullopt;
  double result = std::fmod(degrees, 360.0);
  if (result < 0) result += 360.0;
  return result == 0 || result == 360.0 ? 0.0 : result;
}

// Negative to port, positive to starboard. The stern is represented as +180°.
inline std::optional<double> normalize_relative(double degrees) {
  const auto bearing = normalize_bearing(degrees);
  if (!bearing) return std::nullopt;
  return *bearing > 180.0 ? *bearing - 360.0 : *bearing;
}

inline Reading<double> bearing_reading(Reading<double> reading) {
  reading = finite_reading(reading);
  if (reading.value) reading.value = normalize_bearing(*reading.value);
  return reading;
}

inline Reading<double> percent_reading(Reading<double> reading) {
  return validate_reading(reading, [](double value) { return value >= 0 && value <= 100; });
}

inline Reading<double> nonnegative_reading(Reading<double> reading) {
  return validate_reading(reading, [](double value) { return std::isfinite(value) && value >= 0; });
}

inline bool has_indicator(DataQuality quality) {
  return quality == DataQuality::valid || quality == DataQuality::estimated;
}

inline bool valid_range(double low, double high) {
  return std::isfinite(low) && std::isfinite(high) && low < high;
}

// Scaling first avoids overflow for finite endpoints on either side of zero.
inline double scale_fraction(double value, double low, double high) {
  if (!valid_range(low, high) || !std::isfinite(value)) return 0.0;
  value = std::clamp(value, low, high);
  if (low < 0 && high > 0) {
    const double scale = std::max(-low, high);
    return (value / scale - low / scale) / (high / scale - low / scale);
  }
  return (value - low) / (high - low);
}

} // namespace gtk_gauges
