#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>

namespace gtk_gauges::detail {

// Full blocks contain extrema and their original positions. Partial blocks
// and blocks that cross a pixel or contain a break can be scanned directly.
class TraceIndex {
public:
  static constexpr std::size_t block_size = 32;
  using Position = std::uint64_t;

  struct Block {
    std::size_t valid = 0;
    Position minimum_at = 0;
    Position maximum_at = 0;
    double minimum = 0;
    double maximum = 0;

    void add(Position position, std::optional<double> value) {
      if (!value) return;
      if (valid == 0 || *value < minimum) {
        minimum = *value;
        minimum_at = position;
      }
      if (valid == 0 || *value > maximum) {
        maximum = *value;
        maximum_at = position;
      }
      ++valid;
    }
  };

  void append(std::size_t index, std::optional<double> value) {
    const Position position = first_ + index;
    if (blocks_.empty() || position % block_size == 0) blocks_.emplace_back();
    blocks_.back().add(position, value);
  }

  template<class Project>
  void replace_last(std::size_t size, Project project) {
    const Position last = first_ + size - 1;
    const Position start = std::max(first_, last - last % block_size);
    auto& block = blocks_.back();
    block = {};
    for (auto position = start; position <= last; ++position)
      block.add(position, project(static_cast<std::size_t>(position - first_)));
  }

  void pop_front() {
    if (++first_ % block_size == 0) blocks_.pop_front();
  }

  void clear() {
    first_ = 0;
    blocks_.clear();
  }

  template<class Summarize, class Sample>
  void visit(std::size_t begin, std::size_t end, Summarize summarize, Sample sample) const {
    auto position = first_ + begin;
    const auto stop = first_ + end;
    const auto origin = first_ / block_size;
    while (position < stop) {
      const auto index = static_cast<std::size_t>(position - first_);
      if (position % block_size == 0 && stop - position >= block_size) {
        const auto& block = blocks_[static_cast<std::size_t>(position / block_size - origin)];
        if (!summarize(block, index)) {
          for (std::size_t i = 0; i < block_size; ++i) sample(index + i);
        }
        position += block_size;
      } else {
        sample(index);
        ++position;
      }
    }
  }

  template<class Summarize, class Sample>
  void visit_decimated(std::size_t begin, std::size_t end, Summarize can_summarize, Sample sample) const {
    visit(begin, end, [&](const Block& block, std::size_t index) {
      if (block.valid == 0) {
        sample(index);
        return true;
      }
      if (block.valid != block_size || !can_summarize(index, index + block_size - 1)) return false;
      std::array<std::size_t, 4> items{index,
          static_cast<std::size_t>(block.minimum_at - first_),
          static_cast<std::size_t>(block.maximum_at - first_), index + block_size - 1};
      std::sort(items.begin(), items.end());
      for (auto it = items.begin(), last = std::unique(items.begin(), items.end()); it != last; ++it) sample(*it);
      return true;
    }, sample);
  }

private:
  Position first_ = 0;
  std::deque<Block> blocks_;
};

} // namespace gtk_gauges::detail
