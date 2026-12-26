// SPDX-License-Identifier: MIT
// Draws PULSE's overlay into SVG files without the game: the monitor in each state, the card, the PULSE REPORT (its line
// comes from made-up races played by the real session), on several screens, and the whole paint() with the game's HUD
// editor open. tools\render_svgs.py turns the SVG files into PNG.
//
//   preview.exe <out dir>
#include "svg_writer.hpp"

#include "../src/monitor.hpp"

#include <cstdio>
#include <filesystem>
#include <random>

using namespace pulse;
namespace mon = pulse::monitor;
namespace hs = swofty::hud_slot;

namespace {

std::filesystem::path g_dir;

View view_at(float bpm, float fatigue, float clock)
{
    View v;
    v.live = true;
    v.kind = Kind::race;
    v.bpm = bpm;
    v.zone = zone_of(bpm);
    v.fatigue = fatigue;
    v.clock = clock;
    v.signal = true;
    v.phase_beat = 0.35f;
    v.subject = "YOU";
    return v;
}

CardSide side(const char *label, int pos, float bpm, float phase)
{
    CardSide s;
    s.label = label;
    s.position = pos;
    s.bpm = bpm;
    s.zone = zone_of(bpm);
    s.ecg_phase = phase;
    return s;
}

Card card(const char *title, CardSide you, CardSide rival)
{
    Card c;
    c.show = true;
    c.age = 3;
    c.title = title;
    c.you = std::move(you);
    c.rival = std::move(rival);
    return c;
}

// The game's own HUD, about where its pieces sit at 16:9. Grey boxes, not the game's art.
void hud_mockup()
{
    const float w = preview::W, h = preview::H, k = std::min(w / 1920, h / 1080);
    auto box = [&](float x, float y, float bw, float bh, const char *label) {
        ov::rect_rounded(nullptr, x, y, bw, bh, 6 * k, 0x00000073);
        ov::text(nullptr, x + bw / 2, y + bh / 2, mon::ts(14 * k, 0xFFFFFF73, mon::at::centre), label);
    };
    box(58 * k, 60 * k, 250 * k, 640 * k, "TIMING TOWER");
    box(58 * k, h - 230 * k, 200 * k, 180 * k, "MAP");
    box(w - 360 * k, h - 230 * k, 300 * k, 180 * k, "DASH");
}

struct Shot {
    const char *name;
    float w = 1920, h = 1080;
    bool hud = true;
};

void save(const Shot &s)
{
    preview::save(g_dir / (std::string(s.name) + ".svg"));
    std::printf("  %s\n", s.name);
}

void begin(const Shot &s)
{
    preview::W = s.w;
    preview::H = s.h;
    preview::begin();
    if (s.hud)
        hud_mockup();
}

hs::Placement place(const hs::Slot &s, float size = 1)
{
    SwoftyHudSlotState none{};
    hs::Placement at = hs::place(s, none, preview::W, preview::H);
    at.y += at.h * (1 - size) * (s.anchor == hs::Anchor::bottom_left);
    at.w *= size, at.h *= size;
    return at;
}

void race_shot(const Shot &s, const View &v, const Card *c = nullptr, float size = 1)
{
    begin(s);
    mon::draw_monitor_in(nullptr, v, place(mon::kMonitorSlot, size), s.w, s.h);
    if (c)
        mon::draw_card_in(nullptr, *c, place(mon::kCardSlot, size), s.w, s.h, v.clock);
    save(s);
}

void report_shot(const Shot &s, const Report &r, mon::ReportAt where = mon::ReportAt::left, bool pad = false)
{
    begin(s);
    mon::g_report_at = int(where);
    float x = 0, y = 0, k = 1;
    mon::report_box(nullptr, s.w, s.h, &x, &y, &k);
    mon::draw_report(nullptr, r, x, y, k, pad ? "" : "Esc");
    save(s);
}

// A session's heart, from the model itself: `laps` of 85 s, a safety car, a crash.
Report played(Kind kind, int laps, bool crash, bool sc, unsigned seed)
{
    Heart h;
    Trace t;
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> u(0, 1);
    reset(h, kind, seed);
    if (kind == Kind::race)
        lights_out(h);
    float gap = 1, clock = 0;
    const float dt = 0.1f, total = float(laps) * 85;
    Report r;
    for (; clock < total; clock += dt) {
        const int lap = int(clock / 85);
        const bool slow = sc && lap >= laps * 6 / 10 && lap < laps * 6 / 10 + 2;
        if (crash && std::fabs(clock - total * 0.42f) < dt / 2)
            spike(h, 0.8f, Cause::wall);
        gap = std::clamp(gap + (u(rng) - 0.5f) * 0.12f, 0.25f, 1.9f);
        Inputs in;
        in.dt = dt;
        in.kind = kind;
        in.known = in.have_g = in.have_pedals = in.count = true;
        const float c = std::sin(clock * 0.7f);
        in.speed = slow ? 35 : 65 - 20 * c;
        in.g_lat = slow ? 0.5f : 2.6f * std::max(0.0f, c);
        in.position = 4;
        in.behind_s = kind == Kind::race ? gap : -1;
        in.safety_car = slow;
        const float before = h.stats.peak;
        update(h, in);
        if (h.stats.peak > before) {
            char b[40];
            std::snprintf(b, sizeof b, "LAP %d \xC2\xB7 TURN %d", lap + 1, 1 + int(std::fmod(clock, 85.0f) / 6));
            r.peak_where = b;
        }
        t.step(dt, h.bpm, lap + 1, clock, slow);
    }
    r.show = true;
    r.age = 4;
    r.kind = kind;
    r.score = composure(h.stats);
    r.word = composure_word(r.score);
    r.peak = h.stats.peak;
    r.average = float(h.stats.sum / h.stats.time);
    r.peak_cause = cause_name(h.stats.peak_cause);
    for (int i = 0; i < 4; i++)
        r.zone_share[i] = h.stats.zone_time[i] / h.stats.time;
    r.seconds = h.stats.time;
    r.stamina = 1 - h.fatigue;
    r.hits = crash ? 2 : 0;
    r.trace = t.points();
    return r;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::printf("preview <out dir>\n");
        return 2;
    }
    if (!LoadLibraryW(L"swofty_core.dll")) {
        std::printf("swofty_core.dll (the preview's stand-in) is missing next to the exe\n");
        return 1;
    }
    preview::install();
    g_dir = argv[1];
    std::filesystem::create_directories(g_dir);
    std::printf("preview: writing to %s\n", g_dir.string().c_str());
    mon::g_fonts = true;

    const Card fight = card("UNDER PRESSURE", side("YOU", 4, 176, 0.35f), side("TREMBLAY", 5, 168, 0.55f));
    const Card contact = card("CONTACT", side("YOU", 14, 189, 0.05f), side("RED BULL RACING", 13, 181, 0.4f));
    const Card longest = card("WHEEL TO WHEEL", side("YOU", 12, 131, 0.1f), side("ALEXANDER MAXIMILIAN SCHWARZENBERGER", 11, 104, 0.55f));
    race_shot({"carrera"}, view_at(171, 0.36f, 1.4f), &fight);
    race_shot({"carrera_contacto"}, view_at(189, 0.55f, 2.0f), &contact);
    race_shot({"carrera_1440p", 2560, 1440}, view_at(171, 0.36f, 1.4f), &fight);
    race_shot({"carrera_720p", 1280, 720}, view_at(186, 0.78f, 0.9f), &contact);
    race_shot({"carrera_ultrapanoramica", 3440, 1440}, view_at(171, 0.36f, 1.4f), &fight);
    race_shot({"carrera_grande"}, view_at(171, 0.36f, 1.4f), &longest, 1.6f);
    race_shot({"carrera_pequeno"}, view_at(171, 0.36f, 1.4f), &longest, 0.6f);

    // every state of the monitor and the card, at their real size
    {
        const Shot s{"piezas", 1130, 620, false};
        begin(s);
        ov::rect(nullptr, 0, 0, s.w, s.h, 0x5B6873FF);
        std::vector<View> all = {view_at(128, 0.04f, 0.3f), view_at(152, 0.19f, 1.1f), view_at(171, 0.36f, 1.6f), view_at(186, 0.78f, 2.1f)};
        View b = view_at(174, 0.4f, 0.9f), corner = view_at(181, 0.4f, 1.2f), close = view_at(171, 0.4f, 0.1f), wait = view_at(166, 0.4f, 1.9f);
        b.breathing = true, b.breath = 0.6f;
        corner.breath_no = Breath::Answer::corner;
        close.breath_no = Breath::Answer::traffic;
        wait.breath_no = Breath::Answer::wait, wait.breath_wait = 41.2f;
        View watch = view_at(158, 0.3f, 1.4f), team = view_at(163, 0.97f, 0.2f), none = view_at(0, 0, 0.3f), dead = view_at(201, 1, 1.9f);
        watch.spectating = team.spectating = true, watch.subject = "TREMBLAY", team.subject = "RED BULL RACING", none.signal = false;
        for (const View &v : {b, corner, close, wait, watch, team, none, dead})
            all.push_back(v);
        for (size_t i = 0; i < all.size(); i++)
            mon::draw_monitor(nullptr, all[i], 20 + 276 * float(i % 4), 20 + 104 * float(i / 4), 1);
        mon::draw_card(nullptr, fight, 20, 340, 1, 1.4f);
        mon::draw_card(nullptr, contact, 570, 340, 1, 0.7f);
        mon::draw_card(nullptr, longest, 20, 430, 1, 2.0f);
        Card nobody = card("CONTACT", side("YOU", 0, 99, 0.2f), side("CAR 7", 0, 200, 0.4f));
        mon::draw_card(nullptr, nobody, 570, 430, 1, 0.2f);
        hs::Placement note = hs::place(mon::kMonitorSlot, SwoftyHudSlotState{}, 1920, 1080);
        note.x = 20, note.y = 520;
        mon::draw_note(nullptr, note, 1920, 1080, "WHEEL BUTTON", "Hold the one you want for a second");
        save(s);
    }

    const Report race = played(Kind::race, 14, true, true, 4), calm = played(Kind::race, 5, false, false, 9),
                 longrace = played(Kind::race, 57, true, true, 12), quali = played(Kind::qualifying, 8, false, false, 3);
    report_shot({"informe"}, race);
    report_shot({"informe_720p", 1280, 720}, race, mon::ReportAt::right);
    report_shot({"informe_ultrapanoramica", 3440, 1440}, longrace, mon::ReportAt::centre, true);
    {
        const Shot s{"informes", 1380, 820, false};
        begin(s);
        ov::rect(nullptr, 0, 0, s.w, s.h, 0x5B6873FF);
        Report rough = race, brief = quali, nothing = quali, red = longrace;
        rough.score = 38, rough.word = composure_word(38), rough.stamina = 0.08f, rough.hits = 11, rough.peak_cause = "WHEEL TO WHEEL", rough.peak_where = "LAP 57 \xC2\xB7 TURN 12A";
        rough.zone_share[0] = 0.10f, rough.zone_share[1] = 0.10f, rough.zone_share[2] = 0.10f, rough.zone_share[3] = 0.70f;
        brief.kind = Kind::practice, brief.seconds = 42, brief.trace.resize(12);
        nothing.trace.clear(), nothing.peak_cause.clear(), nothing.kind = Kind::time_trial;
        for (TracePoint &q : red.trace)
            q.neutral = q.neutral ? 2 : 0;
        const Report *all[] = {&calm, &quali, &rough, &brief, &nothing, &red};
        for (int i = 0; i < 6; i++)
            mon::draw_report(nullptr, *all[i], 15 + 455 * float(i % 3), 12 + 404 * float(i / 3), 1, i == 4 ? "" : "Esc");
        save(s);
    }
    mon::g_fonts = false; // without the addon's letters
    race_shot({"carrera_sin_letra"}, view_at(171, 0.36f, 1.4f), &fight);
    return 0;
}
