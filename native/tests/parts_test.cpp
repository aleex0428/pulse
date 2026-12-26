// SPDX-License-Identifier: MIT
// 0.2.0's pieces on their own: the hits (what counts as one, how hard, on which side), the breath, the report's line, the
// engineer's rules on made-up races, and the keys.
//
//   parts_test.exe            the checks
//   parts_test.exe --lines    every line of the engineer's with its audio file (tools/voz_sb.py reads it)
#include "../src/breath.hpp"
#include "../src/engineer.hpp"
#include "../src/impacts.hpp"
#include "../src/keys.hpp"
#include "../src/playback.hpp"
#include "../src/trace.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace pulse;

namespace {

int g_checks = 0, g_failed = 0;
void check(bool ok, const char *what, double got = NAN)
{
    g_checks++;
    if (ok)
        return;
    g_failed++;
    if (std::isnan(got))
        std::printf("FAIL: %s\n", what);
    else
        std::printf("FAIL: %s (got %.3f)\n", what, got);
}
bool near_(float a, float b, float e = 0.02f) { return std::fabs(a - b) <= e; }

void hits()
{
    WallContact c;
    const float wall[3] = {-1, 0, 0}, floor[3] = {0, 1, 0}, kerb[3] = {-0.55f, 0.83f, 0};
    const float into[3] = {14, 0, 40}, along[3] = {0.5f, 0, 60}, away[3] = {-8, 0, 40}, down[3] = {0, -6, 70};
    check(wall_contact(wall, into, 7, &c) && near_(c.closing, 14) && near_(c.dx, 1) && near_(c.dz, 0) && c.material == 7,
          "into a wall on the right: its speed into it, and where it is");
    check(!wall_contact(wall, along, 7, &c), "sliding along a wall: no hit");
    check(!wall_contact(wall, away, 7, &c), "parting from a wall: no hit");
    check(!wall_contact(floor, down, 7, &c), "the floor bottoming out: no hit");
    check(!wall_contact(kerb, into, 7, &c), "a kerb: no hit");
    const float bad[3] = {NAN, 0, 0};
    check(!wall_contact(bad, into, 7, &c) && !wall_contact(wall, bad, 7, &c), "not a number: no hit");
    check(wall_hit(1) == Hit::none && wall_hit(3) == Hit::touch && wall_hit(8) == Hit::knock && wall_hit(20) == Hit::crash, "the levels against a wall");
    check(car_hit(1) == Hit::touch && car_hit(5) == Hit::knock && car_hit(15) == Hit::crash, "the levels against a car");
    check(hit_spike(Hit::touch) < hit_spike(Hit::knock) && hit_spike(Hit::knock) < hit_spike(Hit::crash) && hit_flash(Hit::touch) == 0, "a harder hit, a bigger fright; a touch has no flash");

    ContactBox box;
    WallContact got;
    check(!box.take(3, &got), "the box: empty");
    box.put(3, {5, 0, 1, SWOFTY_MATERIAL('S', 'C', 'O', 'N')});
    box.put(3, {22.5f, -0.6f, 0.8f, SWOFTY_MATERIAL('T', 'Y', 'R', 'W')});
    box.put(3, {9, 1, 0, 1});
    check(box.take(3, &got) && near_(got.closing, 22.5f) && near_(got.dx, -0.6f) && near_(got.dz, 0.8f) && got.material == SWOFTY_MATERIAL('T', 'Y', 'R', 'W'), "the box keeps the hardest, whole");
    check(!box.take(3, &got), "taken once");
    box.put(64, {5, 0, 1, 1});
    box.put(1000000, {5, 0, 1, 1});
    check(!box.take(64, &got), "a car out of range is nobody");
    // eight threads at once: the hardest wins, never a mix of two
    std::vector<std::thread> crowd;
    for (int t = 0; t < 8; t++)
        crowd.emplace_back([&box, t] {
            for (int i = 0; i < 20000; i++) {
                const float v = float((i * 7 + t * 13) % 500) / 10 + 2;
                box.put(5, {v, 1, 0, uint32_t(v * 10 + 0.5f)});
            }
        });
    for (auto &t : crowd)
        t.join();
    check(box.take(5, &got) && near_(got.closing, 51.9f) && got.material == 519, "eight threads: the hardest, whole", got.closing);

    // the side: a car that turns left feels a positive G here (kGSideSign +1: pushed to the right), in both kinds of axes
    for (int axes : {1, -1}) {
        Handedness h;
        check(h.sign() == 0, "before a corner nobody knows which way is right");
        float a = 0;
        const float dt = 1.0f / 60;
        for (int i = 0; i < 120; i++, a += axes * 0.5f * dt) // a left-hander: with axes +1 the angle x->z grows
            h.step(60 * std::cos(a), 60 * std::sin(a), 3.0f, dt);
        check(h.sign() == axes, "a corner or two tell the hand of the axes", h.sign());
        // heading +x: with axes +1 the left is +z
        Side s = side_of_hit(0, float(axes), 60, 0, h.sign(), 1.0f);
        check(near_(s.x, -1) && near_(s.y, 0), "a wall on the left: the left edge", s.x);
        s = side_of_hit(0, float(-axes), 60, 0, h.sign(), 1.0f);
        check(near_(s.x, 1), "a wall on the right: the right edge", s.x);
        s = side_of_hit(1, 0, 60, 0, h.sign(), 1.0f);
        check(near_(s.x, 0) && near_(s.y, 1), "a wall ahead: the top", s.y);
        s = side_of_hit(-1, 0, 60, 0, h.sign(), 1.0f);
        check(near_(s.y, -1), "hit from behind: the bottom", s.y);
        // right-handers say the same
        Handedness r;
        a = 0;
        for (int i = 0; i < 120; i++, a -= axes * 0.5f * dt)
            r.step(60 * std::cos(a), 60 * std::sin(a), -3.0f, dt);
        check(r.sign() == axes, "right-handers say the same");
    }
    Side s = side_of_hit(0, 1, 60, 0, 0, 1);
    check(s.x == 0, "not told yet: no left or right");
    s = side_of_hit(0, 1, 1, 0, 1, 1);
    check(s.x == 0 && s.y == 0, "standing still: no side");
}

void breath()
{
    Breath b;
    Breath::Now ok;
    ok.driving = true;
    Breath::Now corner = ok, brake = ok, close = ok, behind = ok;
    corner.g_lat = -2.5f;
    brake.brake = 0.8f;
    close.ahead_s = 0.3f;
    behind.behind_s = 0.4f;
    using A = Breath::Answer;
    check(b.ask({}) == A::not_now && b.ask(corner) == A::corner && b.ask(brake) == A::corner && b.ask(close) == A::traffic && b.ask(behind) == A::traffic, "when a breath can't be taken");
    check(!b.on() && b.wait() == 0 && b.used() == 0 && b.refused() == A::traffic, "a refused breath is not spent");
    b.step(3);
    check(b.refused() == A::ok, "the no goes after a moment");
    check(b.ask(ok) == A::ok && b.on(), "on a straight: yes");
    check(b.ask(ok) == A::wait, "not twice");
    for (int i = 0; i < 600; i++)
        b.step(1.0f / 60);
    check(b.calm() > 0.95f && !b.on(), "ten seconds: all of it", b.calm());
    for (int i = 0; i < 60 * 59; i++)
        b.step(1.0f / 60);
    check(b.ask(ok) == A::wait && b.calm() < 0.1f, "a minute later it has gone, and it still waits", b.calm());
    for (int i = 0; i < 120; i++)
        b.step(1.0f / 60);
    check(b.ask(ok) == A::ok && b.used() == 2, "then again");
}

void trace()
{
    Trace t;
    check(t.points().empty(), "no session: no line");
    float prog = 0;
    for (int i = 0; i < 60 * 600; i++, prog += 1)
        t.step(1.0f / 60, i == 18000 ? 199.0f : 165.0f, 1 + i / 6000, prog, i > 30000 ? 1 : 0);
    auto p = t.points();
    check(t.size() >= 295 && t.size() <= 302 && p.size() == Trace::kPoints, "a sample every two seconds, 180 drawn", double(t.size()));
    float top = 0;
    for (auto &q : p)
        top = std::max(top, q.bpm);
    check(top == 199, "a peak of one frame is never lost", top);
    check(p.front().lap == 1 && p.back().lap == 6 && !p.front().neutral && p.back().neutral, "laps and the safety car");
    t.back_to(12000);
    top = 0;
    for (auto &q : t.points())
        top = std::max(top, q.bpm);
    check(top == 165 && t.points().back().lap <= 3, "a flashback takes back what came after", top);
    t.back_to(-1);
    check(t.size() == 0, "back to the start");
    t.step(0.01f, 150, 1, 0, 0);
    check(t.points().size() == 1, "one point");
    for (int i = 0; i < 3600 * 5; i++)
        t.step(2, 150, 1, float(i), 0);
    check(t.size() == Trace::kMost, "five hours: it stops growing");
}

// a race of `minutes`; how(t, now) fills how you are. What he said, with the second.
template <class F> std::vector<std::pair<float, Say>> race(uint32_t seed, float minutes, F how, std::vector<std::string> *texts = nullptr)
{
    Engineer e;
    e.reset(seed);
    std::vector<std::pair<float, Say>> out;
    const float dt = 0.1f;
    for (float t = 0; t < minutes * 60; t += dt) {
        Engineer::Now n;
        n.race = n.racing = true;
        n.bpm = 168;
        n.score = 80;
        how(t, n, e);
        if (const char *line = e.step(dt, n)) {
            for (const Line &l : kLines)
                if (l.text == line)
                    out.push_back({t, l.say});
            if (texts)
                texts->push_back(line);
        }
    }
    return out;
}

void engineer()
{
    std::map<Say, int> per;
    std::set<std::string> all, files;
    for (const Line &l : kLines) {
        per[l.say]++;
        all.insert(l.text);
        files.insert(clip_path(l.text));
        check(std::strlen(l.text) >= 10 && std::strlen(l.text) <= 60, l.text);
    }
    check(int(all.size()) == kLineCount && int(files.size()) == kLineCount, "no line twice, each with its audio");
    for (int s = 0; s < int(Say::count); s++)
        check(per[Say(s)] >= 2, "every moment has two lines or more", s);
    check(clip_path("a") == "audio/af63dc4c8601ec8c.wav", "the audio's name: FNV-1a, as the tool makes it");

    auto quiet = race(1, 30, [](float, Engineer::Now &, Engineer &) {});
    check(quiet.empty(), "a race in the zone: not a word", double(quiet.size()));
    auto grid = race(2, 1, [](float, Engineer::Now &n, Engineer &) { n.grid = true; n.racing = false; });
    check(grid.size() == 1 && grid[0].second == Say::grid, "the grid: one line");
    auto red = race(3, 4, [](float t, Engineer::Now &n, Engineer &) { n.bpm = t > 60 && t < 95 ? 185.0f : 168.0f; });
    check(red.size() == 2 && red[0].second == Say::red && red[0].first > 79 && red[1].second == Say::better && red[1].first > 100, "twenty seconds in the red: breathe; then: better", double(red.size()));
    auto brief = race(3, 4, [](float t, Engineer::Now &n, Engineer &) { n.bpm = t > 60 && t < 75 ? 185.0f : 168.0f; });
    check(brief.empty(), "a short spell in the red: nothing");
    auto breathing = race(3, 4, [](float t, Engineer::Now &n, Engineer &) { n.bpm = t > 60 && t < 95 ? 185.0f : 168.0f; n.breathing = true; });
    check(breathing.empty(), "already breathing: he doesn't ask for it");
    // always in the red for an hour and a half: he does not nag
    std::vector<std::string> texts;
    auto nag = race(4, 90, [](float t, Engineer::Now &n, Engineer &) { n.bpm = 188; n.fatigue = t / 5400; }, &texts);
    check(int(nag.size()) <= Engineer::kMost && nag.size() >= 5, "ninety minutes in the red: eight lines at most", double(nag.size()));
    check(std::set<std::string>(texts.begin(), texts.end()).size() == texts.size(), "never the same line twice");
    bool apart = true;
    for (size_t i = 1; i < nag.size(); i++)
        apart = apart && nag[i].first - nag[i - 1].first >= Engineer::kSoonest;
    check(apart, "his lines are apart");
    auto crash = race(5, 2, [](float t, Engineer::Now &, Engineer &e) { if (std::lround(t * 10) == 500) e.hit(); });
    check(!crash.empty() && crash[0].second == Say::crash && crash[0].first > 53.5f && crash[0].first < 56, "a crash: a word four seconds later");
    auto undone = race(5, 2, [](float t, Engineer::Now &, Engineer &e) { if (std::lround(t * 10) == 500) e.hit(); if (std::lround(t * 10) == 520) e.unhit(); });
    check(undone.empty(), "a flashback before he speaks: nothing");
    auto busy = race(5, 2, [](float t, Engineer::Now &n, Engineer &e) { if (std::lround(t * 10) == 500) e.hit(); n.quiet = t > 50; });
    check(busy.empty(), "somebody else on the radio: he waits, and it goes stale");
    auto sc = race(6, 20, [](float t, Engineer::Now &n, Engineer &) { n.neutral = t > 300 && t < 500 ? 1 : t > 800 && t < 900 ? 2 : 0; });
    check(sc.size() == 2 && sc[0].second == Say::safety_car && sc[1].second == Say::neutral, "each safety car: one line, and the virtual one is not called a safety car", double(sc.size()));
    auto rain = race(7, 20, [](float t, Engineer::Now &n, Engineer &) { n.wet = t > 400 ? 0.8f : 0; });
    check(rain.size() == 1 && rain[0].second == Say::rain, "the rain comes: one line");
    auto wet = race(7, 20, [](float t, Engineer::Now &n, Engineer &) { n.wet = std::max(0.0f, 0.9f - t / 800); });
    check(wet.empty(), "wet since the start and drying: that is no news", double(wet.size()));
    auto hunted = race(8, 10, [](float t, Engineer::Now &n, Engineer &) { n.laps_left = 6 - int(t / 90); n.behind_s = 0.8f; n.late = n.laps_left < 4; });
    check(hunted.size() == 1 && hunted[0].second == Say::hunted && hunted[0].first >= 360, "hunted in the last laps: one line");
    auto flag = race(9, 1, [](float t, Engineer::Now &n, Engineer &) { n.finished = t > 10; n.racing = t <= 10; });
    check(flag.size() == 1 && flag[0].second == Say::flag_cool, "the flag, well controlled");
    auto hot = race(9, 1, [](float t, Engineer::Now &n, Engineer &) { n.finished = t > 10; n.racing = t <= 10; n.score = 50; });
    check(hot.size() == 1 && hot[0].second == Say::flag_hot, "the flag, a hard one");
    Engineer e;
    e.reset(3);
    e.hit();
    Engineer::Now n;
    n.race = n.racing = true;
    n.bpm = 170;
    const char *line = nullptr;
    for (int i = 0; i < 100 && !line; i++)
        line = e.step(0.1f, n);
    check(line && e.said() == 1, "he spoke");
    for (int i = 0; i < 20; i++)
        e.step(0.1f, n); // another addon takes the channel two seconds later
    e.not_said();
    check(e.said() == 0, "the radio refused it: it doesn't count");
    std::vector<Say> then;
    for (int i = 0; i < 700; i++)
        if (const char *t = e.step(0.1f, n))
            for (const Line &l : kLines)
                if (l.text == t)
                    then.push_back(l.say);
    check(then.empty() || then[0] == Say::crash, "and he never says it is better without having asked");
    // a race with everything in it: the last lines are kept for what matters late
    auto busy_race = race(11, 60, [](float t, Engineer::Now &n, Engineer &x) {
        if (std::lround(t * 10) % 1500 == 0)
            x.hit();
        n.bpm = std::fmod(t, 200.0f) < 60 ? 186.0f : 166.0f;
        n.fatigue = t / 3600;
        n.neutral = t > 2400 && t < 2600 ? 1 : 0;
        n.laps_left = 40 - int(t / 90);
        n.late = n.laps_left < 20;
        n.behind_s = 0.7f;
    });
    bool late_word = false;
    for (auto &w : busy_race)
        late_word = late_word || w.second == Say::safety_car || w.second == Say::hunted;
    check(late_word && int(busy_race.size()) <= Engineer::kMost, "a busy race: something left for the end", double(busy_race.size()));
}

void key_names()
{
    using keys::key_name;
    using swofty::keybind::Binding;
    check(key_name(Binding::parse("key.120"), -1) == "F9" && key_name(Binding::parse("none"), -1).empty() && key_name(Binding::parse("none"), 4) == "WHEEL 5", "the keys' names");
    check(keys::old_key("f9") == "key.120" && keys::old_key("f4") == "key.115" && keys::old_key("off") == "none" && keys::old_key("Home") == "key.36" &&
              keys::old_key("End") == "key.35" && keys::old_key("F10") == "key.121" && keys::old_key("None") == "none",
          "0.1.1's keys as bindings");
    check(keys::key_of("key.120", "f8", "key.120").code == 0x77 && keys::key_of("key.120", "f8", "key.120", true).code == 0x78 && keys::key_of("key.65", "f8", "key.120").code == 65, "the old key stands until it has moved");
}

void playback()
{
    Playback p;
    for (int i = 0; i < 3; i++)
        p.step(0.016, false, true);
    for (int i = 0; i < 60; i++)
        p.step(0.016, true, false);
    for (int i = 0; i < 600; i++)
        p.step(0.016, false, true);
    check(!p.on(), "a flashback's replay is part of the race");
    p.reset();
    for (int i = 0; i < 60; i++)
        p.step(0.016, false, true);
    check(p.on(), "a replay from the start: the highlights");
    p.step(0.016, true, false);
    check(p.on(), "a frame of the race HUD left behind: still the highlights");
    for (int i = 0; i < 30; i++)
        p.step(0.016, true, false);
    check(!p.on(), "somebody drives: a session after all");
}

} // namespace

int main(int argc, char **argv)
{
    if (argc > 1 && !std::strcmp(argv[1], "--lines")) {
        for (const Line &l : kLines)
            std::printf("%s %s\n", clip_path(l.text).c_str(), l.text);
        return 0;
    }
    hits();
    breath();
    trace();
    engineer();
    key_names();
    playback();
    if (g_failed) {
        std::printf("parts_test: %d of %d checks FAILED\n", g_failed, g_checks);
        return 1;
    }
    std::printf("parts_test: all %d checks passed\n", g_checks);
    return 0;
}
