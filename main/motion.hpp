#pragma once
#include "model.hpp"

namespace dial {
struct Vector3 {
    float x = 0, y = 0, z = 0;
    Vector3 operator+(Vector3 v) const { return {x + v.x, y + v.y, z + v.z}; }
    Vector3 operator-(Vector3 v) const { return {x - v.x, y - v.y, z - v.z}; }
    Vector3 operator*(float n) const { return {x * n, y * n, z * n}; }
    float length() const;
    Vector3 cross(Vector3 v) const { return {y * v.z - z * v.y, z * v.x - x * v.z, x * v.y - y * v.x}; }
};
using Bias = std::array<int16_t, 3>; // millidegrees/s
// Persist only options and deliberate calibration, never sensor history.
struct Mount {
    uint8_t level = 1, swing = 1, quarter = 0, mirror = 0;
    Bias bias{};
    bool valid() const;
    bool operator==(const Mount &) const = default;
};
static_assert(sizeof(Mount) == 10);
struct ImuSample {
    Vector3 accel, gyro; // g and degrees/sec in right-handed QMI axes
    int64_t ms;
};
ImuSample unpackQmi(const uint8_t *bytes, int64_t ms);
struct Reading {
    int64_t ms = -1;
    bool upright = false, still = false;
    float angle = 0;             // clockwise correction relative to the display glass
    float side = 0, forward = 0; // approximate linear accelerations in g
    Bias zero{};
    bool fresh(int64_t now) const { return ms >= 0 && now >= ms && now - ms <= 200; }
};
class MotionFilter {
    Vector3 up_, bias_, stillRate_, stillUp_;
    int64_t last_ = -1, stillSince_ = -1;
    bool upright_ = false;
    float angle_ = 0, side_ = 0, forward_ = 0;

  public:
    explicit MotionFilter(Bias bias = {});
    Reading step(const ImuSample &s, bool driving);
};
// Values are quantized before comparing frames to avoid redrawing on noise.
struct Pose {
    int level = 0; // In-plane correction, clockwise in tenths of a degree.
    // Direction of the approaching rim in the leveled dial's right/down frame.
    // Vector magnitude is the physical tilt angle, in tenths of a degree.
    int tiltX = 0, tiltY = 0;
    bool enabled = false;
    bool haloPlane = false; // Retained Halo surface uses its own camera distance.
    bool tilted() const { return tiltX || tiltY; }
    bool operator==(const Pose &) const = default;
};
bool allowSwing(const Snapshot &s, const Preferences &p);
class MotionEffect {
    int64_t last_ = -1;
    int64_t sampleTime_ = -1;
    int level_ = 0, alignment_ = 0;
    float previous_ = 0, angle_ = 0, rate_ = 0;
    bool tracking_ = false;
    float x_ = 0, y_ = 0, vx_ = 0, vy_ = 0;

  public:
    Pose update(const Mount &p, const Reading &r, bool enabled, int64_t now);
};
// Explicitly simulated preview. No connection to the vehicle data path.
Reading previewG(int64_t elapsed);
} // namespace dial
