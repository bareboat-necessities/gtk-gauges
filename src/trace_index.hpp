#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <utility>

namespace gtk_gauges::detail {

// Full blocks contain extrema and their original positions. Partial blocks
// and blocks that cross a pixel or contain a break can be scanned directly.
class TraceIndex {
public:
  static constexpr std::size_t block_size = 32;
  static constexpr std::size_t group_size = 16 * block_size;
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

    void merge(const Block& other) {
      if (!other.valid) return;
      if (!valid || other.minimum < minimum) {
        minimum = other.minimum;
        minimum_at = other.minimum_at;
      }
      if (!valid || other.maximum > maximum) {
        maximum = other.maximum;
        maximum_at = other.maximum_at;
      }
      valid += other.valid;
    }
  };

  void append(std::size_t index, std::optional<double> value) {
    const Position position = first_ + index;
    if (blocks_.empty() || position % block_size == 0) {
      const bool new_group = groups_.empty() || position % group_size == 0;
      if (new_group) groups_.emplace_back();
      try {
        blocks_.emplace_back();
      } catch (...) {
        if (new_group) groups_.pop_back();
        throw;
      }
    }
    blocks_.back().add(position, value);
    if ((position + 1) % block_size == 0) groups_.back().merge(blocks_.back());
  }

  template<class Project>
  void replace_last(std::size_t size, Project project) {
    const Position last = first_ + size - 1;
    const Position start = std::max(first_, last - last % block_size);
    Block block;
    for (auto position = start; position <= last; ++position)
      block.add(position, project(static_cast<std::size_t>(position - first_)));
    blocks_.back() = block;
    if ((last + 1) % block_size == 0 && last - last % group_size >= first_) {
      Block group;
      const auto begin = blocks_.end() - (last % group_size + 1) / block_size;
      for (auto it = begin; it != blocks_.end(); ++it) group.merge(*it);
      groups_.back() = group;
    }
  }

  void pop_front() {
    if (++first_ % block_size == 0) blocks_.pop_front();
    if (first_ % group_size == 0) groups_.pop_front();
  }

  void swap(TraceIndex& other) noexcept {
    std::swap(first_, other.first_);
    blocks_.swap(other.blocks_);
    groups_.swap(other.groups_);
  }

  void clear() {
    first_ = 0;
    blocks_.clear();
    groups_.clear();
  }

  template<class Summarize, class Sample>
  void visit(std::size_t begin, std::size_t end, Summarize summarize, Sample sample) const {
    auto position = first_ + begin;
    const auto stop = first_ + end;
    const auto origin = first_ / block_size;
    const auto group_origin = first_ / group_size;
    const auto summarize_range = [&](const Block& summary, std::size_t index, std::size_t count) {
      if constexpr (requires { summarize(summary, index, count); }) return summarize(summary, index, count);
      else return summarize(summary, index);
    };
    while (position < stop) {
      const auto index = static_cast<std::size_t>(position - first_);
      if (position % group_size == 0 && stop - position >= group_size &&
          summarize_range(groups_[static_cast<std::size_t>(position / group_size - group_origin)], index, group_size)) {
        position += group_size;
        continue;
      }
      if (position % block_size == 0 && stop - position >= block_size) {
        const auto& block = blocks_[static_cast<std::size_t>(position / block_size - origin)];
        if (!summarize_range(block, index, block_size)) {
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
    visit(begin, end, [&](const Block& block, std::size_t index, std::size_t count) {
      if (block.valid == 0) {
        sample(index);
        return true;
      }
      if (block.valid != count) return false;
      const auto last = index + count - 1;
      if constexpr (requires { can_summarize(index, last, block.minimum, block.maximum); }) {
        if (!can_summarize(index, last, block.minimum, block.maximum)) return false;
      } else if (!can_summarize(index, last)) {
        return false;
      }
      std::array<std::size_t, 4> items{index,
          static_cast<std::size_t>(block.minimum_at - first_),
          static_cast<std::size_t>(block.maximum_at - first_), last};
      std::sort(items.begin(), items.end());
      for (auto it = items.begin(), last = std::unique(items.begin(), items.end()); it != last; ++it) sample(*it);
      return true;
    }, sample);
  }

private:
  Position first_ = 0;
  std::deque<Block> blocks_;
  std::deque<Block> groups_;
};

} // namespace gtk_gauges::detail
