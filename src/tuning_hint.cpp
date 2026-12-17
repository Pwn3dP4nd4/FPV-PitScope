#include "tuning_hint.h"

#include <cmath>

namespace tuning {

// Si r sigue la racha (run_.n > 0): sin hueco, del mismo lado y lo bastante desplazada
bool Hint::continues(const Reading &r) const {
    return r.atMs - run_.lastMs <= kMaxGapMs && std::signbit(*r.offMHz) == std::signbit(run_.sum) &&
           std::fabs(*r.offMHz) >= (run_.shown ? kHideMHz : kShowMHz);
}

std::optional<double> Hint::update(const Reading &r) {
    if (r.watchMHz != watchMHz_) {
        watchMHz_ = r.watchMHz;
        ignored_ = false;
        run_ = Run{};
    }
    if (!r.offMHz || ignored_) {
        run_ = Run{};
        return std::nullopt;
    }
    if (run_.n > 0 && !continues(r)) run_ = Run{};
    if (run_.n == 0) {
        if (std::fabs(*r.offMHz) < kShowMHz) return std::nullopt;
        run_.firstMs = r.atMs;
    }
    run_.lastMs = r.atMs;
    run_.sum += *r.offMHz;
    run_.n++;
    run_.shown = run_.shown || r.atMs - run_.firstMs >= kHoldMs;
    if (!run_.shown) return std::nullopt;
    return watchMHz_ + run_.sum / run_.n;
}

void Hint::ignore() { ignored_ = ignored_ || run_.shown; }

}  // namespace tuning
