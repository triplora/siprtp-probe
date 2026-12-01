#pragma once
#include <algorithm>
#include <cstdint>

namespace siprtp {

// Adaptive jitter buffer smoothing factor.
// RFC 3550 A.8 uses fixed 1/16. This adapts based on jitter variance:
// - Low variance (stable network): higher alpha (faster adaptation)
// - High variance (unstable network): lower alpha (more conservative)
class AdaptiveJitter {
public:
    explicit AdaptiveJitter(double initial_alpha = 1.0 / 16.0,
                            double min_alpha = 1.0 / 64.0,
                            double max_alpha = 1.0 / 8.0)
        : alpha_(initial_alpha), min_alpha_(min_alpha), max_alpha_(max_alpha) {}

    // Update smoothing factor based on current jitter measurement.
    void update(double current_jitter) {
        // Track jitter variance over time
        const double delta = current_jitter - last_jitter_;
        variance_ = 0.9 * variance_ + 0.1 * delta * delta;  // EMA of variance
        last_jitter_ = current_jitter;

        // Adapt alpha: high variance -> lower alpha (conservative)
        if (variance_ > variance_threshold_) {
            alpha_ = std::max(min_alpha_, alpha_ * 0.9);
        } else {
            alpha_ = std::min(max_alpha_, alpha_ * 1.1);
        }
    }

    double alpha() const { return alpha_; }
    double variance() const { return variance_; }

private:
    double alpha_;
    double min_alpha_;
    double max_alpha_;
    double variance_{0.0};
    double last_jitter_{0.0};
    double variance_threshold_{0.5};  // ms^2, tune based on network
};

} // namespace siprtp
