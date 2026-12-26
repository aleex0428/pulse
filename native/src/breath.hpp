// SPDX-License-Identifier: MIT
// 0.2.0: a breath. The driver asks for it (the MFD's row, a key or a wheel button) on a straight with nobody on top of
// them: the heart comes down for ten seconds, keeps it for a while, and the next one has to wait. Pure logic.
#pragma once
#include <algorithm>
#include <cmath>

namespace pulse {

class Breath {
public:
    static constexpr float kSeconds = 10, kWait = 60, kBpm = 15, kKeeps = 22, kNoSeconds = 2;
    enum class Answer { ok, corner, traffic, wait, not_now };
    struct Now {
        bool driving = false; // your car, on track, being read
        float g_lat = 0, brake = 0;
        float ahead_s = -1, behind_s = -1;
    };

    Answer ask(const Now &n)
    {
        Answer a = Answer::ok;
        if (!n.driving)
            a = Answer::not_now;
        else if (wait_ > 0)
            a = Answer::wait;
        else if (std::fabs(n.g_lat) > 1.2f || n.brake > 0.3f)
            a = Answer::corner;
        else if ((n.ahead_s >= 0 && n.ahead_s < 0.5f) || (n.behind_s >= 0 && n.behind_s < 0.5f))
            a = Answer::traffic;
        if (a == Answer::ok) {
            left_ = kSeconds;
            wait_ = kSeconds + kWait;
            used_++;
        }
        said_ = a;
        said_for_ = a == Answer::ok ? 0 : kNoSeconds;
        return a;
    }
    void step(float dt)
    {
        left_ = std::max(0.0f, left_ - dt);
        wait_ = std::max(0.0f, wait_ - dt);
        said_for_ = std::max(0.0f, said_for_ - dt);
        // eases in with the breath, and goes slowly after it: a heart does not jump back
        calm_ += ((left_ > 0 ? 1.0f : 0.0f) - calm_) * (1 - std::exp(-dt / (left_ > 0 ? 2.5f : kKeeps)));
        if (left_ <= 0 && calm_ < 0.01f)
            calm_ = 0;
    }
    void reset() { *this = Breath{}; }

    bool on() const { return left_ > 0; }
    float calm() const { return calm_; }              // 0..1: how much of kBpm it takes off now
    float done() const { return 1 - left_ / kSeconds; } // of this breath
    float wait() const { return wait_; }              // seconds until the next one
    int used() const { return used_; }
    // the last "no", for a couple of seconds
    Answer refused() const { return said_for_ > 0 ? said_ : Answer::ok; }

private:
    float left_ = 0, wait_ = 0, calm_ = 0, said_for_ = 0;
    int used_ = 0;
    Answer said_ = Answer::ok;
};

} // namespace pulse
