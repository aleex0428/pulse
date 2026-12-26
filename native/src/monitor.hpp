// SPDX-License-Identifier: MIT
// PULSE on screen (the overlay, render thread): a bedside monitor (the heart rate, its zone, an ECG trace, the stamina
// left; NO SIGNAL while a session is on but the car can't be read), the card a broadcast shows when two drivers fight or
// touch, and the PULSE REPORT at the end of a session, with your heart over the whole of it. 0.2.0: drawn again from
// scratch, smaller and easier to read. Its own look: a medical monitor, black glass and one colour a zone; nothing on it
// that says nothing. Each zone has its own shape as well as its colour, and no text is under 14 px at 1080p.
#pragma once
#include <swofty/hud_slot.hpp>
#include <swofty/overlay.hpp>

#include "heart.hpp"
#include "keys.hpp"
#include "seen_line.hpp"
#include "session.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace pulse::monitor {

namespace ov = swofty::overlay;

// ---- palette (RGBA) ----
constexpr uint32_t kGlass = 0x070B0BF2; // the panels, a little of the track behind them
constexpr uint32_t kTrack = 0xFFFFFF24, kRule = 0xFFFFFF29;
constexpr uint32_t kText = 0xEEF6F2FF, kDim = 0xA3B5ADFF, kMute = 0x7C8E86FF;
constexpr uint32_t kCalm = 0x5CC8FFFF, kFocused = 0x2BE58AFF, kZoneCol = 0xDDF247FF, kRed = 0xFF5C6BFF, kRedText = 0xFF8D98FF;
constexpr uint32_t kAmber = 0xFFB020FF, kTitle = 0xFFC04DFF, kBreath = 0x9FE3FFFF;

inline uint32_t alpha(uint32_t rgba, float a)
{
    uint32_t al = static_cast<uint32_t>(std::clamp(a * static_cast<float>(rgba & 0xFF), 0.0f, 255.0f));
    return (rgba & 0xFFFFFF00u) | al;
}

inline uint32_t zone_colour(Zone z)
{
    return z == Zone::calm ? kCalm : z == Zone::focused ? kFocused : z == Zone::zone ? kZoneCol : kRed;
}

inline uint32_t stamina_colour(float left) { return left > 0.5f ? kFocused : left > 0.25f ? kAmber : kRed; }

// the zone's short name, for tight spots
inline const char *zone_short(Zone z)
{
    return z == Zone::calm ? "CALM" : z == Zone::focused ? "FOCUSED" : z == Zone::zone ? "ZONE" : "RED";
}

// ---- text ----
// the addon's own letters (data/fonts, IBM Plex Sans Condensed, SIL OFL); without them the launcher's
inline constexpr const char *kFont = "pulse-semibold", *kFontBold = "pulse-bold";
inline std::atomic<bool> g_fonts{false};

namespace at {
constexpr uint32_t left = ov::align::left | ov::align::middle, right = ov::align::right | ov::align::middle,
                   centre = ov::align::center | ov::align::middle;
}

inline ov::TextStyle ts(float size, uint32_t rgba = kText, uint32_t align = at::left, bool bold = false)
{
    ov::TextStyle s;
    s.size = size;
    s.rgba = rgba;
    s.align = align;
    if (g_fonts.load(std::memory_order_relaxed))
        s.font = bold ? kFontBold : kFont;
    return s;
}

inline float text_w(ov::Paint *p, const ov::TextStyle &s, std::string_view t)
{
    float w = 0, h = 0;
    ov::measure(p, s, t, &w, &h);
    return w;
}

// text cut to a width with "."
inline std::string fit(ov::Paint *p, const ov::TextStyle &s, std::string t, float max_w)
{
    if (text_w(p, s, t) <= max_w)
        return t;
    while (!t.empty() && (text_w(p, s, t + ".") > max_w || t.back() == '-' || t.back() == ' ')) {
        while (t.size() > 1 && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) // a letter of more than a byte, whole
            t.pop_back();
        t.pop_back();
    }
    return t + ".";
}

inline float ease_out(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return 1 - (1 - t) * (1 - t) * (1 - t);
}

// ---- settings (set by the game's thread, read here) ----
// One key each: the monitor, the screen effects, a breath; and the wheel's button, which does one of the three.
enum class Does : int { nothing = -1, monitor, effects, breathe };
inline constexpr int kDoes = 3;
struct Keys {
    keys::Binding key[kDoes];
    int wheel = -1;              // the button learnt, -1 none
    Does wheel_does = Does::nothing;
};
inline std::mutex g_keys_lock;
inline Keys g_keys;
inline void set_keys(const Keys &k)
{
    std::lock_guard lock(g_keys_lock);
    g_keys = k;
}

inline SeenLine g_seen;                         // tools/humo.py's "seen" line: marked here, logged by frame()
inline std::atomic<bool> g_shown{true};         // the monitor's key (render thread writes it)
inline std::atomic<bool> g_fx_off{false};       // the effects' key; frame() reads it
inline std::atomic<bool> g_fx_on{true};         // the "Screen effects" setting: without them their key does nothing
inline std::atomic<bool> g_breathe{false};      // a breath was asked for; frame() takes it
inline std::atomic<bool> g_learn_asked{false};  // "Set wheel button" was pressed
inline std::atomic<int> g_learnt{-1};           // the button learnt; frame() takes it
inline std::atomic<bool> g_pad{false};          // the last input came from a pad: no keys to show
// Where the report goes. Left by default: the middle of the screen is the game's own after the flag (driver of the
// day, the podium), and the report covered it.
enum class ReportAt { left, right, centre };
inline std::atomic<int> g_report_at{int(ReportAt::left)};

inline void set_report_at(std::string_view id)
{
    g_report_at = int(id == "right" ? ReportAt::right : id == "centre" ? ReportAt::centre : ReportAt::left);
}
inline Session *g_session = nullptr;

// ---- pieces ----

inline void panel(ov::Paint *p, float x, float y, float w, float h, float k) { ov::rect_rounded(p, x, y, w, h, 7 * k, kGlass); }

// A heart, centred at (cx, cy), about 2r wide.
inline void heart_glyph(ov::Paint *p, float cx, float cy, float r, uint32_t col)
{
    ov::circle(p, cx - r * 0.48f, cy - r * 0.22f, r * 0.52f, col);
    ov::circle(p, cx + r * 0.48f, cy - r * 0.22f, r * 0.52f, col);
    float pts[] = {cx - r * 0.98f, cy - r * 0.08f, cx + r * 0.98f, cy - r * 0.08f, cx, cy + r * 0.95f};
    ov::polygon(p, pts, 3, col);
}

// The zone's mark, centred at (cx, cy), about 2h wide: calm a circle, focused a square, in the zone a diamond, the
// red zone a warning triangle. Told apart by shape as well as colour.
inline void zone_mark(ov::Paint *p, float cx, float cy, float h, Zone z)
{
    const uint32_t col = zone_colour(z);
    if (z == Zone::calm) {
        ov::circle(p, cx, cy, h, col);
    } else if (z == Zone::focused) {
        ov::rect(p, cx - h * 0.9f, cy - h * 0.9f, h * 1.8f, h * 1.8f, col);
    } else if (z == Zone::zone) {
        float pts[] = {cx, cy - h * 1.2f, cx + h * 1.2f, cy, cx, cy + h * 1.2f, cx - h * 1.2f, cy};
        ov::polygon(p, pts, 4, col);
    } else {
        float pts[] = {cx, cy - h * 1.2f, cx + h * 1.2f, cy + h, cx - h * 1.2f, cy + h};
        ov::polygon(p, pts, 3, col);
    }
}

// An ECG trace sweeping left to right, as a bedside monitor draws it: the line is written at the head, which crosses in
// `window` seconds, and the last sweep fades ahead of it. Worked out from the beat's phase now and the heart rate (steady
// over a few seconds), so it needs no memory between frames. With no signal, a flat line.
inline void ecg_sweep(ov::Paint *p, float x, float y, float w, float h, float bpm, float phase, float clock, uint32_t col,
                      float thickness, float window, bool signal = true)
{
    constexpr int kN = 140, kGap = 7;
    const float head = std::fmod(std::max(clock, 0.0f), window) / window * kN; // the column the head is on
    const int head_i = int(head);
    float pts[2 * (kN + 1)];
    int n = 0;
    auto at = [&](int i) {
        const int back = (head_i - i + kN) % kN; // columns behind the head
        const float seconds = (float(back) + (head - float(head_i))) * window / kN;
        const float v = signal ? ecg(phase - seconds * bpm / 60.0f) : 0.0f;
        pts[2 * n] = x + w * float(i) / kN;
        pts[2 * n + 1] = y + h * 0.72f - v * h * 0.68f;
        n++;
    };
    for (int i = 0; i <= head_i; i++)
        at(i);
    if (n >= 2)
        ov::polyline(p, pts, uint32_t(n), thickness, col);
    const float hx = pts[2 * (n - 1)], hy = pts[2 * (n - 1) + 1];
    n = 0;
    for (int i = head_i + kGap; i < kN; i++)
        at(i);
    if (n >= 2)
        ov::polyline(p, pts, uint32_t(n), thickness, alpha(col, 0.4f));
    ov::circle(p, hx, hy, thickness * 1.3f, kText);
}

inline void bar(ov::Paint *p, float x, float y, float w, float h, float share, uint32_t col)
{
    ov::rect_rounded(p, x, y, w, h, h / 2, kTrack);
    if (share > 0.01f)
        ov::rect_rounded(p, x, y, std::max(h, w * std::clamp(share, 0.0f, 1.0f)), h, h / 2, col);
}

inline std::string number(float v)
{
    char b[16];
    std::snprintf(b, sizeof b, "%.0f", std::clamp(v, 0.0f, 999.0f));
    return b;
}

// ---- the monitor ----
inline constexpr float kMonW = 252, kMonH = 88;

inline void draw_monitor(ov::Paint *p, const View &v, float x, float y, float k)
{
    const float w = kMonW * k, h = kMonH * k;
    panel(p, x, y, w, h, k);
    const bool red = v.signal && v.zone == Zone::red;
    if (red) // the only alarm: the edge breathes with the beat, the number stays solid
        ov::rect_rounded_outline(p, x, y, w, h, 7 * k, 2 * k, alpha(kRed, 0.55f + 0.45f * beat_wave(v.phase_beat)));
    const uint32_t col = v.signal ? zone_colour(v.zone) : kAmber;
    heart_glyph(p, x + 21 * k, y + 32 * k, 9.5f * k * (v.signal ? 1.0f + 0.14f * beat_wave(v.phase_beat) : 1.0f), v.signal ? col : kMute);
    ov::text(p, x + 37 * k, y + 32 * k, ts(46 * k, v.signal ? col : kMute, at::left, true), v.signal ? number(v.bpm) : "---");

    // the zone, or for a moment what a breath is doing
    const float mx = x + 134 * k, my = y + 20 * k, tx = x + 147 * k, room = w - 157 * k;
    char wait[16];
    std::snprintf(wait, sizeof wait, "IN %.0f s", std::ceil(v.breath_wait));
    const char *no = v.breath_no == Breath::Answer::corner    ? "IN A CORNER"
                     : v.breath_no == Breath::Answer::traffic ? "CAR CLOSE"
                     : v.breath_no == Breath::Answer::wait    ? wait
                                                              : nullptr;
    if (!v.signal) {
        ov::circle(p, mx, my, 5 * k, alpha(kAmber, std::fmod(v.clock, 1.0f) < 0.5f ? 1.0f : 0.35f));
        ov::text(p, tx, my, ts(16 * k, kAmber, at::left, true), "NO SIGNAL");
    } else if (v.breathing) {
        const float full = 6.2831853f;
        ov::circle_outline(p, mx, my, 6.5f * k, 2 * k, kTrack);
        ov::arc(p, mx, my, 6.5f * k, -full / 4, -full / 4 + full * std::clamp(v.breath, 0.02f, 1.0f), 2 * k, kBreath);
        ov::text(p, tx, my, ts(16 * k, kBreath, at::left, true), "BREATHING");
    } else if (no) {
        const ov::TextStyle s = ts(16 * k, kTitle, at::left, true);
        ov::text(p, mx - 6 * k, my, s, fit(p, s, no, room + 13 * k));
    } else {
        zone_mark(p, mx, my, 6 * k, v.zone);
        const ov::TextStyle s = ts(16 * k, red ? kRedText : kText, at::left, true);
        ov::text(p, tx, my, s, fit(p, s, zone_name(v.zone), room));
    }
    ecg_sweep(p, x + 126 * k, y + 32 * k, w - 140 * k, 28 * k, v.bpm, v.phase_beat, v.clock, col, 2 * k, 2.2f, v.signal);

    // the stamina, under its name; watching another car, whose heart this is
    const float by = y + 72 * k;
    const ov::TextStyle label = ts(14 * k, v.spectating ? kText : kDim);
    const std::string name = v.signal ? fit(p, label, v.spectating && !v.subject.empty() ? v.subject : std::string("STAMINA"), 104 * k)
                                      : std::string("Waiting for the car");
    ov::text(p, x + 14 * k, by, label, name);
    if (!v.signal)
        return;
    const float left = std::clamp(1.0f - v.fatigue, 0.0f, 1.0f);
    const float bx = x + 22 * k + text_w(p, label, name), bend = x + w - 56 * k;
    bar(p, bx, by - 2.5f * k, bend - bx, 5 * k, left, stamina_colour(left));
    ov::text(p, x + w - 14 * k, by, ts(15 * k, stamina_colour(left), at::right, true), number(left * 100) + "%");
}

// ---- the DRIVER BIOMETRICS card ----
inline constexpr float kCardW = 520, kCardH = 74;

inline void card_side(ov::Paint *p, const CardSide &s, float x, float y, float w, float k, float clock, bool rival, float room)
{
    const uint32_t col = zone_colour(s.zone);
    const float d = rival ? -1.0f : 1.0f, e = rival ? x + w : x; // the side's outer edge, and which way is in
    ov::rect_rounded(p, rival ? e - 4 * k : e, y + 10 * k, 4 * k, (kCardH - 20) * k, 2 * k, col);
    const uint32_t from = rival ? at::right : at::left;
    float inner = 16 * k;
    if (s.position > 0) {
        const ov::TextStyle ps = ts(16 * k, kDim, from);
        const std::string pos = "P" + std::to_string(s.position);
        ov::text(p, e + d * inner, y + 22 * k, ps, pos);
        inner += text_w(p, ps, pos) + 9 * k;
    }
    const ov::TextStyle ns = ts(19 * k, kText, from, true);
    ov::text(p, e + d * inner, y + 22 * k, ns, fit(p, ns, s.label, room - inner));
    const ov::TextStyle bs = ts(33 * k, col, from, true);
    const std::string bpm = number(s.bpm);
    ov::text(p, e + d * 16 * k, y + 51 * k, bs, bpm);
    // the trace starts where the number ends, always three figures away: it never jumps
    const float tw = 126 * k, in = 16 * k + text_w(p, bs, "000") + 8 * k;
    ecg_sweep(p, rival ? e - in - tw : e + in, y + 35 * k, tw, 31 * k, s.bpm, s.ecg_phase, clock, col, 2 * k, 2.0f);
    zone_mark(p, e + d * (in + tw + 14 * k), y + 51 * k, 6 * k, s.zone);
}

inline void draw_card(ov::Paint *p, const Card &c, float x, float y, float k, float clock)
{
    const float a = std::min(ease_out(c.age / 0.35f), std::clamp((Session::kCardSeconds - c.age) / 0.35f, 0.0f, 1.0f));
    if (a <= 0)
        return;
    ov::OpacityScope fade(p, a);
    const float w = kCardW * k, h = kCardH * k;
    panel(p, x, y, w, h, k);
    const ov::TextStyle title = ts(15 * k, kTitle, at::centre, true);
    const float room = w / 2 - text_w(p, title, c.title) / 2 - 12 * k; // each side's, up to the title
    ov::text(p, x + w / 2, y + 22 * k, title, c.title);
    ov::rect(p, x + w / 2 - k, y + 36 * k, 2 * k, h - 48 * k, kRule);
    card_side(p, c.you, x, y, w, k, clock, false, room);
    card_side(p, c.rival, x, y, w, k, clock + 0.37f, true, room);
}

// ---- the PULSE REPORT ----
inline constexpr float kRepW = 440, kRepH = 392;
inline constexpr const char *kDot = "\xC2\xB7";

// "0:42", "47:05", "1:31:07"
inline std::string duration(float seconds)
{
    const int s = std::max(0, int(seconds));
    char b[24];
    if (s >= 3600)
        std::snprintf(b, sizeof b, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    else
        std::snprintf(b, sizeof b, "%d:%02d", s / 60, s % 60);
    return b;
}

// "HIT THE WALL" and "LAP 7 · TURN 4" as a sentence: "Peak: hit the wall, lap 7, turn 4"
inline std::string peak_line(const Report &r)
{
    std::string t = r.peak_cause;
    if (!r.peak_where.empty())
        t += (t.empty() ? "" : ", ") + r.peak_where;
    if (const size_t dot = t.find(" \xC2\xB7 "); dot != std::string::npos)
        t.replace(dot, 4, ", ");
    for (char &c : t)
        c = c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return t.empty() ? t : "Peak: " + t;
}

// Your heart from start to end, in its zones' colours, with the peak and the safety car.
inline void draw_trace(ov::Paint *p, const Report &r, float x, float y, float w, float h, float k)
{
    const std::vector<TracePoint> &t = r.trace;
    float lo = 132, peak_at = 0;
    for (const TracePoint &q : t)
        lo = std::min(lo, q.bpm - 4), peak_at = std::max(peak_at, q.bpm);
    const float hi = std::max(200.0f, (peak_at - 0.25f * lo) / 0.75f); // room over the peak for its number
    auto Y = [&](float bpm) { return y + h - (bpm - lo) / (hi - lo) * h; };
    ov::rect(p, x, y, w, Y(kRedFrom) - y, alpha(kRed, 0.10f));
    ov::rect(p, x, Y(kRedFrom), w, Y(kZoneFrom) - Y(kRedFrom), alpha(kZoneCol, 0.10f));
    const int n = int(t.size());
    if (n < 2) {
        ov::text(p, x + w / 2, y + h / 2, ts(15 * k, kDim, at::centre), "No running to show");
        return;
    }
    auto X = [&](int i) { return x + w * float(i) / float(n - 1); };
    // the safety car's stretches, and the name of the longest where it fits
    int best = -1, best_n = 0;
    for (int i = 0; i < n;) {
        int j = i;
        while (j < n && t[j].neutral == t[i].neutral)
            j++;
        if (t[i].neutral) {
            const float x1 = X(std::min(j, n - 1));
            ov::rect(p, X(i), y + h - 3 * k, std::max(2 * k, x1 - X(i)), 3 * k, kTitle);
            if (j - i > best_n)
                best = i, best_n = j - i;
        }
        i = j;
    }
    // one line a zone's stretch; each starts where the last one ended
    float pts[2 * (Trace::kPoints + 1)];
    int m = 0, top = 0;
    for (int i = 0; i < n; i++) {
        pts[2 * m] = X(i), pts[2 * m + 1] = Y(t[i].bpm), m++;
        if (t[i].bpm > t[top].bpm)
            top = i;
        if (i + 1 == n || zone_of(t[i + 1].bpm) != zone_of(t[i].bpm)) {
            if (i + 1 < n)
                pts[2 * m] = X(i + 1), pts[2 * m + 1] = Y(t[i + 1].bpm), m++;
            if (m >= 2)
                ov::polyline(p, pts, uint32_t(m), 2.2f * k, zone_colour(zone_of(t[i].bpm)));
            m = 0;
        }
    }
    const ov::TextStyle ps = ts(16 * k, kText, at::left, true);
    const std::string peak = number(t[top].bpm);
    const float pw = text_w(p, ps, peak), px = X(top), py = Y(t[top].bpm);
    ov::circle(p, px, py, 4.5f * k, kText);
    const float nx = std::clamp(px - pw / 2, x, x + w - pw), ny = py - 14 * k; // over its point, clear of the line
    ov::text(p, nx, ny, ps, peak);
    // the safety car's name, where neither the line nor the peak's number is: at the top, over its bar, or not at all
    if (best >= 0) {
        const ov::TextStyle s = ts(14 * k, kTitle, at::centre);
        const char *name = t[best].neutral == 2 ? "RED FLAG" : "SAFETY CAR";
        const float half = text_w(p, s, name) / 2;
        const float cx = std::clamp((X(best) + X(std::min(best + best_n, n - 1))) / 2, x + half, x + w - half);
        for (const float cy : {y + 10 * k, y + h - 13 * k}) {
            bool clear = cx + half + 5 * k < nx || cx - half - 5 * k > nx + pw || std::fabs(cy - ny) > 17 * k;
            for (int i = 0; i + 1 < n && clear; i++)
                if (X(i + 1) > cx - half - 3 * k && X(i) < cx + half + 3 * k)
                    clear = std::max(Y(t[i].bpm), Y(t[i + 1].bpm)) < cy - 9 * k || std::min(Y(t[i].bpm), Y(t[i + 1].bpm)) > cy + 9 * k;
            if (clear) {
                ov::text(p, cx, cy, s, name);
                break;
            }
        }
    }
    // the laps under it: the first, the last, and where two more fall
    const float ly = y + h + 13 * k;
    const ov::TextStyle first = ts(14 * k, kDim), last = ts(14 * k, kDim, at::right), mid = ts(14 * k, kDim, at::centre);
    ov::text(p, x, ly, first, "LAP " + std::to_string(t.front().lap));
    if (t.back().lap > t.front().lap)
        ov::text(p, x + w, ly, last, std::to_string(t.back().lap));
    const int laps = t.back().lap - t.front().lap;
    for (int q = 1; q <= 2 && laps >= 3; q++) {
        const int lap = t.front().lap + int(std::lround(float(laps) * float(q) / 3));
        for (int i = 1; i < n; i++)
            if (t[i].lap == lap && t[i - 1].lap < lap) {
                if (X(i) > x + 70 * k && X(i) < x + w - 40 * k)
                    ov::text(p, X(i), ly, mid, std::to_string(lap));
                break;
            }
    }
}

inline void draw_report(ov::Paint *p, const Report &r, float x, float y, float k, const std::string &key_name)
{
    const float w = kRepW * k, h = kRepH * k, l = x + 16 * k, e = x + w - 16 * k;
    panel(p, x, y, w, h, k);
    heart_glyph(p, x + 25 * k, y + 27 * k, 9 * k, kFocused);
    ov::text(p, x + 41 * k, y + 27 * k, ts(19 * k, kText, at::left, true), "PULSE REPORT");
    ov::text(p, e, y + 27 * k, ts(15 * k, kDim, at::right), std::string(kind_name(r.kind)) + " " + kDot + " " + duration(r.seconds));
    const uint32_t col = r.score >= 78 ? kFocused : r.score >= 50 ? kAmber : kRed;
    const ov::TextStyle big = ts(54 * k, col, at::left, true);
    const std::string score = number(float(r.score));
    ov::text(p, l, y + 74 * k, big, score);
    const float sx = l + text_w(p, big, score) + 10 * k;
    ov::text(p, sx, y + 64 * k, ts(19 * k, col, at::left, true), r.word);
    ov::text(p, sx, y + 85 * k, ts(15 * k, kDim), "Zone control, out of 100");
    if (!key_name.empty())
        ov::text(p, e, y + 85 * k, ts(14 * k, kDim, at::right), key_name + ": close");
    draw_trace(p, r, l, y + 110 * k, e - l, 104 * k, k);
    // the figures
    const float fy = y + 256 * k, cw = (e - l) / 4;
    struct {
        const char *name;
        std::string value;
        uint32_t col;
    } figures[] = {{"PEAK", number(r.peak), zone_colour(zone_of(r.peak))},
                   {"AVERAGE", number(r.average), zone_colour(zone_of(r.average))},
                   {"STAMINA", number(r.stamina * 100) + "%", stamina_colour(r.stamina)},
                   {"HITS", std::to_string(r.hits), kText}};
    for (int i = 0; i < 4; i++) {
        ov::text(p, l + cw * float(i), fy, ts(14 * k, kDim), figures[i].name);
        ov::text(p, l + cw * float(i), fy + 20 * k, ts(24 * k, figures[i].col, at::left, true), figures[i].value);
    }
    const ov::TextStyle ss = ts(15 * k, kText);
    ov::text(p, l, fy + 46 * k, ss, fit(p, ss, peak_line(r), e - l));
    // the time in each zone
    float zx = l;
    const float zy = y + 328 * k;
    for (int i = 0; i < 4; i++) {
        const float seg = (e - l) * std::clamp(r.zone_share[i], 0.0f, 1.0f);
        if (seg > 1)
            ov::rect_rounded(p, zx, zy, std::max(1.0f, seg - 2 * k), 8 * k, 2 * k, zone_colour(Zone(i)));
        zx += seg;
    }
    // their names, spread so that all four fit
    std::string names[4];
    float all = 0;
    for (int i = 0; i < 4; i++) {
        names[i] = std::string(zone_short(Zone(i))) + " " + number(std::round(r.zone_share[i] * 100)) + "%";
        all += 17 * k + text_w(p, ss, names[i]);
    }
    const float gap = std::max(4 * k, (e - l - all) / 3);
    zx = l;
    for (int i = 0; i < 4; i++) {
        zone_mark(p, zx + 6 * k, zy + 26 * k, 5 * k, Zone(i));
        ov::text(p, zx + 17 * k, zy + 26 * k, ss, names[i]);
        zx += 17 * k + text_w(p, ss, names[i]) + gap;
    }
    // how long it stays
    const float left = std::clamp(1 - r.age / Session::kReportSeconds, 0.0f, 1.0f);
    ov::rect_rounded(p, l, y + h - 10 * k, (e - l) * left, 3 * k, 1.5f * k, alpha(kDim, 0.7f));
}

// Where the report goes: on the left or the right of the safe area, half way down, or in the middle.
inline void report_box(ov::Paint *p, float W, float H, float *x, float *y, float *k)
{
    ov::Rect safe = ov::safe_area(p);
    if (safe.w <= 0 || safe.h <= 0)
        safe = ov::Rect{0, 0, W, H};
    *k = std::max(std::min(W / 1920, H / 1080), 0.8f); // 720p: still readable
    const float w = kRepW * *k, h = kRepH * *k;
    const ReportAt where = ReportAt(g_report_at.load());
    *x = where == ReportAt::left ? safe.x : where == ReportAt::right ? safe.x + safe.w - w : (W - w) * 0.5f;
    *y = where == ReportAt::centre ? (H - h) * 0.5f : safe.y + (safe.h - h) * 0.5f;
}

// ---- the game's HUD editor ----
// The monitor and the card are the launcher's hud.slot entries: the player moves, scales and switches them off in the
// game's own HUD editor, and the game keeps where they are. The same ids, rects and anchors as hud/slots.json.
namespace hs = swofty::hud_slot;
// bottom left, between the game's tower and its map: 252 x 88 at 1080p
inline constexpr hs::Slot kMonitorSlot{"monitor", "PULSE monitor", 0.0302f, 0.6926f, 0.13125f, 0.08148f, hs::Anchor::bottom_left};
// top centre: 520 x 74 at 1080p
inline constexpr hs::Slot kCardSlot{"card", "PULSE card", 0.36458f, 0.037f, 0.27083f, 0.06852f, hs::Anchor::top};

// the game's opacity, 0..1 (a percentage taken as one, to be safe)
inline float slot_opacity(const hs::Placement &at)
{
    float o = at.opacity > 1.5f ? at.opacity / 100.0f : at.opacity;
    return std::clamp(o, 0.0f, 1.0f);
}

struct Box {
    float x = 0, y = 0, k = 0;
    bool on = false;
};
// The drawing's place in its box: as tall as the box says, never too small to read on a short screen (the player's own
// size still counts), and always whole on the screen.
inline Box box_of(const hs::Slot &s, const hs::Placement &at, float w, float h, float W, float H)
{
    if (!at.visible || at.w <= 0 || at.h <= 0 || H <= 0)
        return {};
    const float mine = at.h / (s.h * H); // the player's own scale
    Box b;
    b.k = std::max(std::min(at.h / h, at.w / w), 0.8f * std::min(mine, 1.0f)); // the width on a 16:10 screen, the height on the rest
    const bool centred = s.anchor == hs::Anchor::top;
    b.x = centred ? at.x + (at.w - w * b.k) / 2 : at.x;
    b.y = centred ? at.y : at.y + at.h - h * b.k;
    b.x = std::clamp(b.x, 0.0f, std::max(0.0f, W - w * b.k));
    b.y = std::clamp(b.y, 0.0f, std::max(0.0f, H - h * b.k));
    b.on = true;
    return b;
}

inline void draw_monitor_in(ov::Paint *p, const View &v, const hs::Placement &at, float W, float H)
{
    const Box b = box_of(kMonitorSlot, at, kMonW, kMonH, W, H);
    if (!b.on)
        return;
    ov::OpacityScope fade(p, slot_opacity(at));
    draw_monitor(p, v, b.x, b.y, b.k);
}

inline void draw_card_in(ov::Paint *p, const Card &c, const hs::Placement &at, float W, float H, float clock)
{
    const Box b = box_of(kCardSlot, at, kCardW, kCardH, W, H);
    if (!b.on)
        return;
    ov::OpacityScope fade(p, slot_opacity(at));
    draw_card(p, c, b.x, b.y, b.k, clock);
}

// what the editor shows in the boxes while the player places them: a heart in the zone, a fight
inline View sample_view(float clock)
{
    View v;
    v.live = true;
    v.signal = true;
    v.bpm = 171;
    v.zone = zone_of(v.bpm);
    v.fatigue = 0.36f;
    v.clock = clock;
    v.phase_beat = float(std::fmod(clock * v.bpm / 60.0f, 1.0f));
    v.subject = "YOU";
    return v;
}

inline Card sample_card()
{
    Card c;
    c.show = true;
    c.age = 1.0f;
    c.title = "WHEEL TO WHEEL";
    c.mode = "ATTACKING";
    c.you.label = "YOU";
    c.you.position = 4;
    c.you.bpm = 176;
    c.you.zone = zone_of(c.you.bpm);
    c.rival.label = "RIVAL";
    c.rival.position = 3;
    c.rival.bpm = 169;
    c.rival.zone = zone_of(c.rival.bpm);
    c.rival.ecg_phase = 0.4f;
    return c;
}

// the editor rows' names, once the core knows the slots; the slots' state in the log when it changes
inline void name_slots()
{
    static std::atomic<bool> named_monitor{false}, named_card{false};
    if (!named_monitor.load() && hs::declare(kMonitorSlot) == hs::Result::ok)
        named_monitor = true;
    if (!named_card.load() && hs::declare(kCardSlot) == hs::Result::ok)
        named_card = true;
}

inline const char *slot_result(hs::Result r)
{
    return r == hs::Result::ok ? "ok" : r == hs::Result::no_slot ? "not loaded yet" : "unavailable";
}

inline hs::Placement slot_place(const hs::Slot &s, float W, float H, std::atomic<int> &last)
{
    hs::Placement at;
    hs::Result r = hs::get(s, W, H, at);
    if (int(r) != last.exchange(int(r)))
        swofty::log("[pulse] hud slot %s: %s%s", s.id, slot_result(r),
                    r == hs::Result::ok ? "" : " (its default box)");
    return at;
}

// a line in the monitor's place while the wheel's button is being learnt
inline void draw_note(ov::Paint *p, const hs::Placement &place, float W, float H, std::string_view title, std::string_view text)
{
    hs::Placement here = place;
    here.visible = true; // even with the monitor hidden: the player has just asked for this
    const Box b = box_of(kMonitorSlot, here, kMonW, kMonH, W, H);
    const float k = b.k;
    const ov::TextStyle ns = ts(15 * k, kDim);
    const float w = std::max(kMonW * k, text_w(p, ns, text) + 32 * k);
    const float x = std::clamp(b.x, 0.0f, std::max(0.0f, W - w));
    panel(p, x, b.y, w, 60 * k, k);
    ov::text(p, x + 16 * k, b.y + 20 * k, ts(17 * k, kText, at::left, true), title);
    ov::text(p, x + 16 * k, b.y + 42 * k, ns, text);
}

inline double wall_seconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The overlay's paint callback.
inline void paint(ov::Paint *p, void *)
{
    if (!g_session)
        return;
    View v = g_session->view();
    float W = 0, H = 0;
    ov::size(p, &W, &H);
    static std::atomic<int> monitor_state{-1}, card_state{-1};
    static keys::WheelLearn learn;
    static bool was_down[kDoes] = {}, learn_ok = false;
    static double learn_said = -100;
    name_slots();
    const hs::Placement mon_at = slot_place(kMonitorSlot, W, H, monitor_state);
    const hs::Placement card_box = slot_place(kCardSlot, W, H, card_state);
    // the game's HUD editor is open: a preview of both, in the boxes the player moves (paused or not)
    if (mon_at.editor_open || card_box.editor_open) {
        const float clock = float(std::fmod(wall_seconds(), 1000.0));
        draw_monitor_in(p, sample_view(clock), mon_at, W, H);
        draw_card_in(p, sample_card(), card_box, W, H, clock);
        return;
    }
    const ov::Input in = ov::input(p);
    Keys k;
    {
        std::lock_guard lock(g_keys_lock);
        k = g_keys;
    }
    // the wheel's button being learnt: from the settings, in a session or out of it
    const double now = wall_seconds();
    if (g_learn_asked.exchange(false))
        learn.start(now);
    if (learn.on()) {
        const std::optional<int> got = learn.frame(in.joy_buttons, now);
        if (got)
            g_learnt = *got;
        if (!learn.on()) {
            learn_ok = got.has_value();
            learn_said = now;
        }
    }
    if (learn.on() || now - learn_said < 3) {
        draw_note(p, mon_at, W, H, learn.on() ? "WHEEL BUTTON" : learn_ok ? "WHEEL BUTTON SET" : "NO BUTTON SET",
                  learn.on() ? "Hold the one you want for a second" : learn_ok ? "It is PULSE's now" : "Try again from the settings");
        for (bool &d : was_down)
            d = true; // the button being learnt is not a press
        return;
    }
    // which of the three keys went down
    bool hit[kDoes];
    for (int i = 0; i < kDoes; i++) {
        const bool wheel = int(k.wheel_does) == i && k.wheel >= 0;
        const bool down = k.key[i].down(in) || (wheel && in.joy_held(uint32_t(k.wheel)));
        hit[i] = k.key[i].pressed(in, was_down[i]) || (wheel && in.joy_hit(uint32_t(k.wheel)));
        was_down[i] = down;
    }
    if (v.paused)
        return;
    // a pad's buttons put the report's close hint away; a key or a click brings it back
    if (in.pad_pressed || in.pad_buttons)
        g_pad = true;
    else if (in.pressed || std::any_of(std::begin(in.keys_pressed), std::end(in.keys_pressed), [](uint8_t b) { return b != 0; }))
        g_pad = false;
    constexpr uint32_t kEscape = 0x1B;
    const bool on_track = v.live && !v.hud_hidden; // where the player sees what a key does
    static double fx_said = -100;
    if (v.report.show && (in.key_pressed(kEscape) || hit[int(Does::monitor)])) {
        g_session->dismiss_report();
        v.report.show = false;
        swofty::log("[pulse] report closed");
    } else if (hit[int(Does::monitor)] && on_track) {
        g_shown = !g_shown.load();
        swofty::log("[pulse] monitor %s", g_shown.load() ? "shown" : "hidden");
    }
    if (hit[int(Does::effects)] && on_track && g_fx_on.load()) {
        g_fx_off = !g_fx_off.load();
        fx_said = now;
        swofty::log("[pulse] screen effects %s", g_fx_off.load() ? "off (the key)" : "on (the key)");
    }
    if (hit[int(Does::breathe)] && on_track)
        g_breathe = true;
    if (v.report.show) {
        const float a = std::min(ease_out(v.report.age / 0.4f), std::clamp((Session::kReportSeconds - v.report.age) / 0.4f, 0.0f, 1.0f));
        if (a <= 0)
            return;
        float x = 0, y = 0, s = 1;
        report_box(p, W, H, &x, &y, &s);
        ov::OpacityScope fade(p, a);
        // the monitor's key closes it without the game's pause menu; Esc does both
        const keys::Binding &mine = k.key[int(Does::monitor)];
        const bool pad = mine.kind == keys::Binding::Pad || mine.kind == keys::Binding::LT || mine.kind == keys::Binding::RT;
        const std::string name = keys::key_name(mine, -1);
        draw_report(p, v.report, x, y, s, g_pad.load() ? (pad ? name : std::string()) : name.empty() ? std::string("Esc") : name);
        return;
    }
    // only while the game shows its race HUD (not in menus, replays, cutscenes or photo mode)
    if (!v.live || v.hud_hidden)
        return;
    if (now - fx_said < 1.5) {
        draw_note(p, mon_at, W, H, g_fx_off.load() ? "EFFECTS OFF" : "EFFECTS ON", g_fx_off.load() ? "The same key brings them back" : "PULSE's screen effects");
    } else if (g_shown.load()) {
        if (!v.signal)
            v.clock = float(std::fmod(now, 1000.0)); // no car, no session's clock: the wall's
        draw_monitor_in(p, v, mon_at, W, H);
        g_seen.mark();
    }
    if (v.card.show && !v.spectating) {
        draw_card_in(p, v.card, card_box, W, H, v.clock);
        g_seen.mark();
    }
}

} // namespace pulse::monitor
