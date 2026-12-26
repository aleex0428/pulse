// SPDX-License-Identifier: MIT
// 0.2.0: the race engineer looks after your heart. Pure logic: each tick it is told how you are and says, now and then,
// one line; the plugin posts it on the game's radio. He speaks little (a line every 90 seconds or so, about eight a race), never the
// same line twice in a session, and never over another addon's line.
#pragma once
#include "heart.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace pulse {

enum class Say : uint8_t { grid, red, better, crash, tired, spent, neutral, safety_car, rain, hunted, flag_cool, flag_hot, count };

struct Line {
    Say say;
    const char *text;
};
inline constexpr Line kLines[] = {
#define LINE(say, text) {Say::say, text},
#include "lines.inl"
#undef LINE
};
inline constexpr int kLineCount = int(sizeof kLines / sizeof kLines[0]);
static_assert(kLineCount <= 64);

// The audio of a line: a file named after its exact words, so a clip never says anything but its text.
inline std::string clip_path(std::string_view spoken)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (const char ch : spoken)
        h = (h ^ (unsigned char)ch) * 0x100000001b3ull;
    char b[40];
    std::snprintf(b, sizeof b, "audio/%016llx.wav", (unsigned long long)h);
    return b;
}

class Engineer {
public:
    static constexpr float kGap = 90, kSoonest = 25, kRedFor = 20, kAfterHit = 4;
    static constexpr int kMost = 8, kKept = 2; // the last two are for the safety car, the last laps and an empty driver

    struct Now {
        bool race = false;     // a race; the rest only in a race or qualifying
        bool grid = false;     // before the lights
        bool racing = false;   // you are driving, on track, not finished
        bool finished = false; // you took the flag
        int neutral = 0;       // 1 the safety car, 2 the virtual one, 3 a red flag
        bool breathing = false;
        float bpm = 0, fatigue = 0, wet = 0;
        float behind_s = -1;
        int laps_left = -1;    // after this one; -1 not known
        bool late = false;     // more than half the race is done
        int score = 0;         // zone control so far
        bool quiet = false;    // somebody else is on the radio
    };

    void reset(uint32_t seed)
    {
        *this = Engineer{};
        seed_ = seed | 1;
    }
    void hit() { m_.hit_at = clock_; } // a hard one
    void unhit() { m_.hit_at = -1; }   // a flashback took it back

    // What to say now, or null.
    const char *step(float dt, const Now &n)
    {
        const Memory was = m_;
        const char *line = decide(dt, n);
        if (line)
            before_ = was;
        return line;
    }
    // The radio refused the last line, or another addon's took its place: it wasn't said, and what it was about may still
    // hold in a while.
    void not_said()
    {
        m_ = before_;
        again_at_ = clock_ + 10;
    }
    int said() const { return m_.said; }

private:
    // what he has said, put back when a line wasn't heard
    struct Memory {
        float last = -1000, hit_at = -1, asked_at = -1;
        bool flag = false, grid = false, neutral = false, hunted = false, rain = false, tired = false, spent = false;
        int said = 0;
        uint64_t used = 0;
    };
    Memory m_, before_;
    float clock_ = 0, red_for_ = 0, calm_for_ = 0, finished_for_ = 0, grid_for_ = 0, wet_slow_ = 0, again_at_ = 0;
    uint32_t seed_ = 1;

    const char *decide(float dt, const Now &n)
    {
        if (clock_ == 0)
            wet_slow_ = n.wet, m_.rain = n.wet > 0.3f; // it was already wet: no news
        clock_ += dt;
        wet_slow_ += (n.wet - wet_slow_) * std::min(1.0f, dt / 60);
        const bool spare = m_.said < kMost - kKept;
        red_for_ = n.racing && zone_of(n.bpm) == Zone::red ? red_for_ + dt : 0;
        calm_for_ = n.racing && n.bpm < 172 ? calm_for_ + dt : 0;
        if (!n.neutral)
            m_.neutral = false;
        if (m_.hit_at >= 0 && clock_ - m_.hit_at > 20)
            m_.hit_at = -1;
        if (n.quiet || clock_ < again_at_)
            return nullptr;
        // the flag: once, whatever he has said before
        if (n.finished) {
            if (n.race && !m_.flag && (finished_for_ += dt) > 6) {
                m_.flag = true;
                return pick(n.score >= 78 ? Say::flag_cool : Say::flag_hot);
            }
            return nullptr;
        }
        finished_for_ = 0;
        if (n.grid) {
            if (n.race && !m_.grid && (grid_for_ += dt) > 1) {
                m_.grid = true;
                return pick(Say::grid);
            }
            return nullptr;
        }
        if (!n.racing || m_.said >= kMost)
            return nullptr;
        // he says when it is better only after having asked, and sooner than the rest
        if (m_.asked_at >= 0) {
            if (clock_ - m_.asked_at > 75)
                m_.asked_at = -1;
            else if (spare && calm_for_ > 4 && clock_ - m_.last > kSoonest) {
                m_.asked_at = -1;
                return pick(Say::better);
            }
        }
        if (m_.hit_at >= 0 && clock_ - m_.hit_at > kAfterHit && clock_ - m_.last > kSoonest) {
            m_.hit_at = -1;
            return spare ? ask(Say::crash) : nullptr;
        }
        if (clock_ - m_.last < kGap)
            return nullptr;
        if (n.neutral)
            return !m_.neutral && n.bpm > 150 ? (m_.neutral = true, neutral_line(n.neutral)) : nullptr;
        if (n.race && !m_.hunted && n.late && n.laps_left >= 0 && n.laps_left <= 2 && n.behind_s >= 0 && n.behind_s < 1.2f)
            return m_.hunted = true, pick(Say::hunted);
        if (!m_.spent && n.fatigue > 0.75f)
            return m_.tired = m_.spent = true, pick(Say::spent);
        if (!spare)
            return nullptr;
        if (!m_.rain && n.wet > 0.3f && n.wet > wet_slow_ + 0.05f)
            return m_.rain = true, pick(Say::rain);
        if (n.wet < 0.05f)
            m_.rain = false; // it dried: the next shower is news
        if (red_for_ > kRedFor && !n.breathing)
            return ask(Say::red);
        if (!m_.tired && n.fatigue > 0.5f)
            return m_.tired = true, pick(Say::tired);
        return nullptr;
    }
    // "Safety car" and "the restart" only behind a real one
    const char *neutral_line(int kind)
    {
        const char *t = kind == 1 ? pick(Say::safety_car) : nullptr;
        return t ? t : pick(Say::neutral);
    }
    const char *ask(Say s)
    {
        const char *t = pick(s);
        if (t)
            m_.asked_at = clock_;
        return t;
    }
    const char *pick(Say s)
    {
        int free[kLineCount], n = 0;
        for (int i = 0; i < kLineCount; i++)
            if (kLines[i].say == s && !(m_.used >> i & 1))
                free[n++] = i;
        if (!n)
            return nullptr;
        seed_ = seed_ * 1664525u + 1013904223u;
        const int line = free[(seed_ >> 16) % uint32_t(n)];
        m_.used |= 1ull << line;
        m_.last = clock_;
        m_.said++;
        return kLines[line].text;
    }
};

} // namespace pulse
