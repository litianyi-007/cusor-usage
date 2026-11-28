#pragma once

#include <algorithm>
#include <cmath>

namespace gg {

/// Critically / gently under-damped spring physics for silky 60/120fps motion
/// with automatic settling so idle CPU/GPU drops to 0%.
struct SpringValue {
    float value = 0.0f;
    float velocity = 0.0f;
    float target = 0.0f;
    float stiffness = 260.0f;
    float damping = 26.0f;
    float epsilon = 0.0015f;

    void snap(float v) {
        value = v;
        target = v;
        velocity = 0.0f;
    }

    void setTarget(float t, bool instant = false) {
        if (instant) {
            snap(t);
        } else {
            target = t;
        }
    }

    bool isSettled() const {
        return std::abs(value - target) <= epsilon && std::abs(velocity) <= epsilon * 10.0f;
    }

    bool step(float dt) {
        if (isSettled()) {
            value = target;
            velocity = 0.0f;
            return false;
        }
        dt = std::clamp(dt, 0.001f, 0.05f);
        // Sub-step twice for high-stiffness stability at low refresh rates
        int sub = (dt > 0.02f) ? 2 : 1;
        float h = dt / static_cast<float>(sub);
        for (int i = 0; i < sub; ++i) {
            float force = -stiffness * (value - target);
            float damp = -damping * velocity;
            velocity += (force + damp) * h;
            value += velocity * h;
        }
        if (isSettled()) {
            value = target;
            velocity = 0.0f;
            return false;
        }
        return true;
    }
};

/// Smooth exponential-ease rolling value for large numeric token counters & percentages.
struct RollingValue {
    double current = 0.0;
    double target = 0.0;
    double speed = 9.0;
    bool initialized = false;

    void setTarget(double t, bool instant = false) {
        if (!initialized || instant) {
            current = t;
            target = t;
            initialized = true;
            return;
        }
        target = t;
    }

    bool isSettled() const {
        double scale = std::max(1.0, std::abs(target));
        return std::abs(current - target) <= scale * 0.0008;
    }

    bool step(float dt) {
        if (!initialized || isSettled()) {
            current = target;
            return false;
        }
        dt = std::clamp(dt, 0.001f, 0.05f);
        double factor = 1.0 - std::exp(-speed * static_cast<double>(dt));
        current += (target - current) * factor;
        if (isSettled()) {
            current = target;
            return false;
        }
        return true;
    }
};

/// One-shot smooth wave [0 -> 1] over durationSec for token consumption ripples & refresh sweeps.
struct PulseWave {
    float progress = 1.0f; // 1.0 = inactive
    float duration = 1.2f;

    void trigger(float dur = 1.2f) {
        duration = std::max(0.15f, dur);
        progress = 0.0f;
    }

    bool isActive() const { return progress < 1.0f; }

    bool step(float dt) {
        if (progress >= 1.0f) return false;
        progress = std::min(1.0f, progress + std::clamp(dt, 0.001f, 0.05f) / duration);
        return progress < 1.0f;
    }

    /// Bell-like ease-out envelope peaking near 0.25 and fading gracefully to 0.
    float intensity() const {
        if (progress >= 1.0f) return 0.0f;
        float t = progress;
        float rise = std::min(1.0f, t * 4.5f);
        float fall = (1.0f - t) * (1.0f - t);
        return rise * fall;
    }
};

} // namespace gg
