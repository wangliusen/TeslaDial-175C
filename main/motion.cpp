#include "motion.hpp"
#include <cmath>
namespace dial {
namespace {
constexpr float rad = .017453292519943295f;
float normalize(float d) {
    if (d >= 180.f)
        d -= 360.f;
    if (d < -180.f)
        d += 360.f;
    return d;
}
// Gain near zero without increasing travel at hard braking or cornering.
float response(float g, float floor, float gain) {
    const float t = std::clamp((std::abs(g) - floor) / (.45f - floor), 0.f, 1.f);
    return std::copysign(gain * t / (1.f + (gain - 1.f) * t), g);
}
void spring(float target, float &pos, float &velocity, float dt) {
    // A damped spring. Limit substeps even when a long draw delays the UI.
    while (dt > 0) {
        float h = std::min(dt, .01f);
        velocity += (324.f * (target - pos) - 29.f * velocity) * h;
        pos = std::clamp(pos + h * velocity, -1.f, 1.f);
        dt -= h;
    }
}
} // namespace
float Vector3::length() const {
    return std::sqrt(x * x + y * y + z * z);
}
bool Mount::valid() const {
    return level <= 1 && swing <= 3 && quarter <= 3 && mirror <= 1 &&
           std::all_of(bias.begin(), bias.end(), [](int n) { return std::abs(n) <= 10000; });
}
ImuSample unpackQmi(const uint8_t *b, int64_t ms) {
    auto raw = [b](int i) { return int16_t(b[i] | uint16_t(b[i + 1]) << 8); };
    return {{raw(0) / 8192.f, raw(2) / 8192.f, raw(4) / 8192.f},
            {raw(6) / 32.f, raw(8) / 32.f, raw(10) / 32.f},
            ms};
}
MotionFilter::MotionFilter(Bias bias) : bias_{bias[0] * .001f, bias[1] * .001f, bias[2] * .001f} {}
Reading MotionFilter::step(const ImuSample &s, bool driving) {
    const float g = s.accel.length();
    if (!std::isfinite(g) || !std::isfinite(s.gyro.length()) || g < .15f || g > 3.9f || s.ms <= last_)
        return {};
    const bool restart = last_ < 0 || s.ms - last_ > 100;
    const float dt = restart ? 0.f : (s.ms - last_) * .001f;
    const Vector3 measured = s.accel * (1.f / g);
    const Vector3 rate = s.gyro - bias_;
    if (restart) {
        if (std::abs(g - 1.f) > .12f)
            return {};
        up_ = measured;
        stillSince_ = -1;
        side_ = forward_ = 0;
        upright_ = false;
    } else {
        // Gravity in the rotating sensor frame has derivative -omega x gravity.
        // Substeps avoid visible drift during fast rotation through +/-180 deg.
        const int n = 1 + int(dt * rate.length() / 3.f);
        const Vector3 half = rate * (.5f * dt * rad / n);
        for (int i = 0; i < n; i++) {
            auto mid = up_ + up_.cross(half);
            up_ = up_ + mid.cross(half) * 2.f;
        }
        up_ = up_ * (1.f / up_.length());
        // A lateral maneuver can look just like a roll to an accelerometer.
        // While moving, strongly downweight unexplained tilt or a non-1g vector.
        const float innovation = (measured - up_).length();
        const bool dynamic = innovation > .065f || std::abs(g - 1.f) > .04f;
        float time = driving ? (dynamic ? 90.f : 2.5f) : .16f;
        if (std::abs(g - 1.f) < (driving ? .10f : .14f)) {
            if (!driving && innovation > 1.9f)
                up_ = measured;
            else
                up_ = up_ + (measured - up_) * (dt / (time + dt));
            up_ = up_ * (1.f / up_.length());
        }
    }
    last_ = s.ms;
    // Require a stationary window. Never learn steering or yaw as gyro bias in D/R/N.
    if (driving || std::abs(g - 1.f) > .055f || s.gyro.length() > 10.f) {
        stillSince_ = -1;
    } else if (stillSince_ < 0 || (measured - stillUp_).length() > .02f ||
               (s.gyro - stillRate_).length() > 1.25f) {
        stillSince_ = s.ms;
        stillRate_ = s.gyro;
        stillUp_ = measured;
    } else {
        float a = dt / (.22f + dt);
        stillRate_ = stillRate_ + (s.gyro - stillRate_) * a;
        if (s.ms - stillSince_ >= 900)
            bias_ = bias_ + (stillRate_ - bias_) * (dt / (.25f + dt));
    }
    const float span = std::sqrt(up_.x * up_.x + up_.y * up_.y);
    upright_ = span > (upright_ ? .32f : .46f);
    if (upright_) {
        // Waveshare's 1.75C demo maps +Y to rightward falling objects, +X to down.
        // Specific force points up at rest. Project onto horizontal right and
        // away from the display glass, also compensating for installation pitch.
        const float ux = up_.x / span, uy = up_.y / span;
        angle_ = std::atan2(-uy, ux) / rad;
        const float side = uy * s.accel.x - ux * s.accel.y;
        const float forward = (ux * s.accel.x + uy * s.accel.y) * up_.z - span * s.accel.z;
        const float a = dt / (.060f + dt);
        side_ += (std::clamp(side, -1.f, 1.f) - side_) * a;
        forward_ += (std::clamp(forward, -1.f, 1.f) - forward_) * a;
    } else
        side_ = forward_ = 0;
    const bool still = upright_ && stillSince_ >= 0 && s.ms - stillSince_ >= 1000;
    auto mdps = [](float n) { return int16_t(std::lround(n * 1000.f)); };
    return {s.ms,
            upright_,
            still,
            angle_,
            side_,
            forward_,
            {mdps(stillRate_.x), mdps(stillRate_.y), mdps(stillRate_.z)}};
}
bool allowSwing(const Snapshot &s, const Preferences &p) {
    return s.stage == Stage::Live && s.drive.gear == 'D' && s.drive.speed > 0 && !s.doors.open &&
           !s.flags.mask() && !exceeds(s, p);
}
Pose MotionEffect::update(const Mount &p, const Reading &r, bool enabled, int64_t now) {
    int sign = p.mirror ? -1 : 1;
    const bool valid = r.fresh(now) && r.upright && std::isfinite(r.angle) && std::isfinite(r.side) &&
                       std::isfinite(r.forward);
    if (!p.level || !valid) {
        sampleTime_ = -1;
        tracking_ = false;
        if (!p.level) level_ = 0;
    } else {
        const float target = normalize(sign * r.angle + 90.f * p.quarter);
        const int alignment = p.quarter + 4 * p.mirror;
        const auto elapsed = r.ms - sampleTime_;
        if (sampleTime_ < 0 || elapsed < 0 || elapsed > 100 || alignment != alignment_) {
            angle_ = target;
            rate_ = 0;
            tracking_ = false;
        } else if (elapsed > 0) {
            // Compensate the changing age of 112 Hz IMU samples at display time.
            // Use the short arc even across the +/-180 degree boundary.
            const float change = normalize(target - previous_);
            rate_ += (change / elapsed - rate_) * (elapsed / (25.f + elapsed));
            const float speed = std::abs(rate_);
            const float ahead = std::min<int64_t>(now - r.ms, 12);
            const float delta = normalize(target + rate_ * ahead - angle_);
            // Hysteresis only at rest. Keep the full tenth-degree resolution
            // once moving, bypassing smoothing during fast steering.
            if (std::abs(delta) >= .12f || speed >= .004f) tracking_ = true;
            if (tracking_) {
                const float tau = std::clamp(22.f - speed * 500.f, 0.f, 22.f);
                angle_ = normalize(angle_ + delta * (std::abs(delta) > .75f ? 1.f : elapsed / (tau + elapsed)));
                if (std::abs(delta) < .045f && speed < .0015f) tracking_ = false;
            }
        }
        previous_ = target;
        sampleTime_ = r.ms;
        alignment_ = alignment;
        level_ = int(std::lround(angle_ * 10.f));
    }
    // A flat screen has no projected up direction. Keep the last correction.
    Pose pose;
    pose.level = level_;
    float dt = last_ < 0 ? 0.f : std::clamp((now - last_) * .001f, 0.f, .12f);
    last_ = now;
    if (!enabled || !valid || !p.swing) {
        x_ = y_ = vx_ = vy_ = 0;
        return pose;
    }
    // Rightward acceleration brings the right rim forward. Forward acceleration
    // brings the upper rim forward. A diagonal maneuver is a single rotation.
    spring(sign * response(r.side, .014f, 3.f), x_, vx_, dt);
    spring(-sign * response(r.forward, .009f, 9.f), y_, vy_, dt);
    static constexpr int limit[] = {0, 140, 240, 340};
    const float scale = limit[p.swing] / std::max(1.f, std::sqrt(x_ * x_ + y_ * y_));
    pose.tiltX = int(std::lround(scale * x_));
    pose.tiltY = int(std::lround(scale * y_));
    pose.enabled = true;
    return pose;
}
Reading previewG(int64_t elapsed) {
    float t = float(elapsed % 8000) * .001f;
    float side = (t < 4.f) ? -.4f * std::sin(1.570796327f * t) : 0.f;
    float fwd = (t >= 4.f) ? .42f * std::sin(1.570796327f * (t - 4.f)) : 0.f;
    return {elapsed, true, false, 0.f, side, fwd, {}};
}
} // namespace dial
