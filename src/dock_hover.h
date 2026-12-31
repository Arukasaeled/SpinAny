#pragma once

#include <cstdint>
#include <optional>

namespace spin {

class DockHover {
    struct Position { std::int32_t x, y; };
    std::optional<Position> trigger_;
    std::optional<std::uint64_t> outsideSince_;
public:
    void revealFrom(std::int32_t x, std::int32_t y) { trigger_ = Position{x,y}; outsideSince_.reset(); }

    void sample(std::int32_t x, std::int32_t y) {
        // The card moves away from the cursor during the reveal. Allow a
        // little jitter at the point where the user actually hovered.
        constexpr int slop = 3;
        if (trigger_) {
            const auto dx = std::int64_t(x) - trigger_->x;
            const auto dy = std::int64_t(y) - trigger_->y;
            if (dx < -slop || dx > slop || dy < -slop || dy > slop) trigger_.reset();
        }
    }

    bool onTrigger() const { return trigger_.has_value(); }
    bool mayPreview(bool held) const { return !held && !onTrigger(); }
    bool mayRevealNative(bool hit, bool held) const { return !held && (hit || onTrigger()); }

    bool shouldCollapse(std::uint64_t now, std::uint64_t delay, bool engaged) {
        if (onTrigger() || engaged) {
            outsideSince_.reset();
            return false;
        }
        if (!outsideSince_) outsideSince_ = now;
        return now - *outsideSince_ >= delay;
    }
};

} // namespace spin
