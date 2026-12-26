// SPDX-License-Identifier: MIT
// 0.2.0: how hard a car was hit, and on which side. The launcher passes every contact between a car and the world
// (swofty/systems/contacts.hpp) on the game's physics threads, thousands a second in a crash: the handler only keeps the
// hardest of each car in an atomic, and the session takes it on its next tick. Plain logic, for the tests.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace pulse {

enum class Hit : uint8_t { none, touch, knock, crash };

inline const char *hit_name(Hit h)
{
    return h == Hit::touch ? "touch" : h == Hit::knock ? "knock" : h == Hit::crash ? "crash" : "none";
}

// Against the world: the speed into it, in m/s (a wall brushed at an angle closes at a few m/s, whatever the car's speed).
constexpr float kWallTouch = 1.5f, kWallKnock = 5.0f, kWallCrash = 12.0f;
// Against another car: the two cars' closing speed.
constexpr float kCarKnock = 3.0f, kCarCrash = 9.0f;

inline Hit wall_hit(float closing) { return closing >= kWallCrash ? Hit::crash : closing >= kWallKnock ? Hit::knock : closing >= kWallTouch ? Hit::touch : Hit::none; }
inline Hit car_hit(float closing) { return closing >= kCarCrash ? Hit::crash : closing >= kCarKnock ? Hit::knock : Hit::touch; }

// What it does to the heart and to the picture.
inline float hit_spike(Hit h) { return h == Hit::crash ? 0.8f : h == Hit::knock ? 0.5f : h == Hit::touch ? 0.15f : 0.0f; }
inline float hit_blur(Hit h) { return h == Hit::crash ? 1.0f : h == Hit::knock ? 0.7f : h == Hit::touch ? 0.2f : 0.0f; }
inline float hit_flash(Hit h) { return h == Hit::crash ? 1.0f : h == Hit::knock ? 0.6f : 0.0f; }

struct WallContact {
    float closing = 0;     // m/s
    float dx = 0, dz = 0;  // towards what was hit, in the world's plane, unit length
    uint32_t material = 0; // the other side's four letters
};

// One contact as the launcher gives it: the normal points to the car and the velocity is the car's over the other side's.
// Empty for the ground (its normal points up: the floor bottoming out, a kerb) and for a contact that slides or parts.
inline bool wall_contact(const float normal[3], const float velocity[3], uint32_t material, WallContact *out)
{
    const float up = std::fabs(normal[1]), flat = std::hypot(normal[0], normal[2]);
    const float closing = -(normal[0] * velocity[0] + normal[1] * velocity[1] + normal[2] * velocity[2]);
    if (!std::isfinite(closing) || !std::isfinite(flat) || !std::isfinite(up) || up > 0.6f || flat < 0.5f || closing < kWallTouch || closing > 150)
        return false;
    *out = {closing, -normal[0] / flat, -normal[2] / flat, material};
    return true;
}

// The hardest contact of each car since it was last taken. put() from any thread, without locks.
class ContactBox {
public:
    static constexpr uint32_t kCars = 64;
    void put(uint32_t car, const WallContact &c)
    {
        if (car >= kCars)
            return;
        // the speed on top (cm/s), so the hardest is the largest number; then the direction and the material
        const uint64_t speed = uint64_t(std::clamp(c.closing * 100.0f, 0.0f, 65535.0f));
        const uint64_t angle = uint16_t(int16_t(std::atan2(c.dx, c.dz) * (32767.0f / 3.14159274f)));
        const uint64_t now = speed << 48 | angle << 32 | c.material;
        uint64_t seen = box_[car].load(std::memory_order_relaxed);
        while (now > seen && !box_[car].compare_exchange_weak(seen, now, std::memory_order_relaxed)) {
        }
    }
    bool take(uint32_t car, WallContact *out)
    {
        const uint64_t v = car < kCars ? box_[car].exchange(0, std::memory_order_relaxed) : 0;
        if (!v)
            return false;
        const float angle = float(int16_t(uint16_t(v >> 32))) * (3.14159274f / 32767.0f);
        *out = {float(v >> 48) / 100.0f, std::sin(angle), std::cos(angle), uint32_t(v)};
        return true;
    }
    void clear()
    {
        for (auto &b : box_)
            b.store(0, std::memory_order_relaxed);
    }

private:
    std::atomic<uint64_t> box_[kCars] = {};
};

// How much speed a car can lose by itself in `t` seconds, in the direction of a hit: its brakes and the air. What goes over
// that, the hit took: a polystyrene board at the end of a straight takes nothing, however hard the car is braking there.
inline float own_loss(float t, float speed, bool braking, float along)
{
    const float air = 22.0f * (speed / 80) * (speed / 80);
    return (air + (braking ? 55.0f : 5.0f)) * t * std::clamp(along, 0.0f, 1.0f);
}

// Which way is right? The world's axes don't say it, but the car's own corners do: the G it reads and the way its velocity
// turns. Until a corner or two has told, side() is 0 and an impact shows on every edge alike.
class Handedness {
public:
    // the car's velocity in the plane, its lateral G as the game reads it
    void step(float vx, float vz, float g_lat, float dt)
    {
        const float speed = std::hypot(vx, vz);
        if (have_ && dt > 0 && speed > 15 && std::fabs(g_lat) > 0.8f) {
            const float turn = (lx_ * vz - lz_ * vx) / (speed * speed) / dt; // rad/s, its sign is the world's
            if (std::fabs(turn) > 0.02f && std::fabs(turn) < 3)
                sum_ = std::clamp(sum_ + (turn * g_lat > 0 ? dt : -dt), -3.0f, 3.0f);
        }
        lx_ = vx, lz_ = vz, have_ = speed > 5;
    }
    void lost() { have_ = false; }
    // -1 or +1 once it is sure, else 0
    int sign() const { return sum_ > 0.6f ? 1 : sum_ < -0.6f ? -1 : 0; }

private:
    float lx_ = 0, lz_ = 0, sum_ = 0;
    bool have_ = false;
};

// Where on the screen a hit from (dx, dz) shows for a car heading (vx, vz): x -1 the left edge .. +1 the right edge,
// y -1 behind (the bottom) .. +1 ahead (the top). Both 0 when it can't be told.
struct Side {
    float x = 0, y = 0;
};

// g_right: +1 when a positive lateral G pushes the driver to the right of the screen (session.hpp's kGSideSign)
inline Side side_of_hit(float dx, float dz, float vx, float vz, int handed, float g_right)
{
    const float speed = std::hypot(vx, vz);
    if (!(speed >= 3) || !std::isfinite(speed) || !std::isfinite(dx) || !std::isfinite(dz))
        return {};
    const float ahead = (dx * vx + dz * vz) / speed;
    // The G that pushes to the right comes with a turn to the left. sign() says how a positive G turns the velocity, so the
    // left is that turn's side.
    const float across = (vx * dz - vz * dx) / speed; // the same turn: from the heading towards the hit
    return {handed ? -across * float(handed) * g_right : 0.0f, ahead};
}

} // namespace pulse
