#pragma once

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace onp {

class ScrollAnimation {
  public:
    static constexpr ULONGLONG durationMs = 120;

    void start(POINT from, POINT target, ULONGLONG now) {
        from_ = from;
        target_ = target;
        started_ = now;
        active_ = from.x != target.x || from.y != target.y;
    }

    POINT position(ULONGLONG now) const {
        const auto elapsed = now > started_ ? now - started_ : 0;
        const double progress = std::min(1.0, static_cast<double>(elapsed) / durationMs);
        const double remaining = 1.0 - progress;
        const double eased = 1.0 - remaining * remaining * remaining;
        const auto interpolate = [&](LONG from, LONG to) {
            return static_cast<LONG>(std::lround(from + (static_cast<double>(to) - from) * eased));
        };
        return {interpolate(from_.x, target_.x), interpolate(from_.y, target_.y)};
    }

    bool finished(ULONGLONG now) const {
        return !active_ || (now >= started_ && now - started_ >= durationMs);
    }
    bool active() const {
        return active_;
    }
    POINT target() const {
        return target_;
    }
    void stop() {
        active_ = false;
    }

  private:
    POINT from_{};
    POINT target_{};
    ULONGLONG started_ = 0;
    bool active_ = false;
};

} // namespace onp
