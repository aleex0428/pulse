// SPDX-License-Identifier: MIT
// 0.2.0: your heart over the whole session, for the report's line. A sample every two seconds; a flashback takes back the
// samples after the point it goes back to, as if they had never happened. Pure logic.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

namespace pulse {

struct TracePoint {
    float bpm = 0;
    int lap = 0;         // 1-based
    uint8_t neutral = 0; // 1 the safety car, virtual or not; 2 a red flag
};

class Trace {
public:
    static constexpr float kEvery = 2.0f;
    static constexpr size_t kMost = 5400; // three hours
    static constexpr int kPoints = 180;   // what the report draws

    void clear() { *this = Trace{}; }
    void step(float dt, float bpm, int lap, float progress, uint8_t neutral)
    {
        high_ = std::max(high_, bpm);
        if ((clock_ += dt) < kEvery && !all_.empty())
            return;
        clock_ = 0;
        if (all_.size() < kMost)
            all_.push_back({{all_.empty() ? bpm : high_, lap, neutral}, progress});
        high_ = 0;
    }
    // The end: what the last two seconds had and no sample tells yet.
    void finish(int lap, float progress)
    {
        if (high_ > 0 && !all_.empty() && all_.size() < kMost)
            all_.push_back({{high_, lap, all_.back().p.neutral}, progress});
        clock_ = high_ = 0;
    }
    void back_to(float progress)
    {
        while (!all_.empty() && all_.back().progress > progress)
            all_.pop_back();
        clock_ = high_ = 0;
    }
    float last() const { return all_.empty() ? 0 : all_.back().p.bpm; }
    size_t size() const { return all_.size(); }

    // At most kPoints of them: each the highest of its share, so a short peak is never lost.
    std::vector<TracePoint> points() const
    {
        std::vector<TracePoint> out;
        const size_t n = all_.size(), m = std::min<size_t>(n, kPoints);
        for (size_t i = 0; i < m; i++) {
            const size_t from = i * n / m, to = std::max(from + 1, (i + 1) * n / m);
            TracePoint p = all_[from].p;
            for (size_t j = from; j < to; j++) {
                p.bpm = std::max(p.bpm, all_[j].p.bpm);
                p.neutral = std::max(p.neutral, all_[j].p.neutral);
            }
            out.push_back(p);
        }
        return out;
    }

private:
    struct Sample {
        TracePoint p;
        float progress;
    };
    std::vector<Sample> all_;
    float clock_ = 0, high_ = 0;
};

} // namespace pulse
