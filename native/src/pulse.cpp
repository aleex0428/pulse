// SPDX-License-Identifier: MIT
// PULSE: the driver's heart. Every car gets a heart rate, adrenaline and fatigue from what it does on track (the live
// state from the game's memory, the game's collisions and overtakes). Yours shows on a bedside monitor and is felt on
// screen (fx/pulse.hlsl: tunnel vision, the heartbeat at the edges, G greyout, the flash and blur of an impact,
// fatigue); a broadcast card compares two drivers' hearts when they fight or touch, and a report sums the session up.
// 0.2.0: the engineer looks after it on the radio, and a breath brings it down (the MFD's page, a key or a wheel button).
// This file wires the events, the options, the screen effect's data and the overlay to the session (session.hpp).
// Include mixin.hpp first: registry.hpp redefines SWOFTY_ADDON so the DLL exports SwoftyAddonRegister.
#include <swofty/mixin.hpp>

#include <swofty/events.hpp>
#include <swofty/hub.hpp>
#include <swofty/live.hpp>
#include <swofty/mfd.hpp>
#include <swofty/overlay.hpp>
#include <swofty/postfx.hpp>
#include <swofty/registry.hpp>
#include <swofty/storage.hpp>
#include <swofty/systems/contacts.hpp>
#include <swofty/systems/radio.hpp>
#include <swofty/telemetry.hpp>
#include <swofty/view.hpp>

#include "heart.hpp"
#include "monitor.hpp"
#include "session.hpp"

#include <chrono>
#include <mutex>
#include <string>

#ifndef PULSE_VERSION
#define PULSE_VERSION "dev"
#endif

using namespace swofty;

namespace {

constexpr const char *kAddon = "alexs.pulse";
constexpr const char *kPass = "pulse";

std::mutex g_mutex;
pulse::Session g_session;
std::chrono::steady_clock::time_point g_last_frame, g_last_options, g_last_rows;
bool g_have_frame = false;
postfx::Result g_fx_result = postfx::Result::invalid;
bool g_fx_logged = false;
bool g_voice = true;           // the engineer's lines are spoken
uint32_t g_line = 0;           // our line on the radio's queue, until it starts
contacts::Subscription g_contacts;

const char *fx_name(postfx::Result r)
{
    switch (r) {
    case postfx::Result::ok:
        return "ok";
    case postfx::Result::no_pass:
        return "no_pass (the pass is off or not running yet)";
    case postfx::Result::unavailable:
        return "unavailable (this core takes no data for passes)";
    case postfx::Result::invalid:
        return "invalid";
    case postfx::Result::too_big:
        return "too_big";
    case postfx::Result::denied:
        return "denied";
    case postfx::Result::unknown_pass:
        return "unknown_pass (the profile's build left the pass out)";
    }
    return "?";
}

// ---- 0.2.0: the keys ----
// Three keys (the launcher's keybind options) and one wheel button, learnt by holding it, that does one of the three.
constexpr const char *kWheelFile = "wheel.txt", *kMovedFile = "keys-moved.txt";
constexpr struct {
    // 0.2.0's setting, the one it takes the place of, and the default of each
    const char *option, *old_option, *standard, *old_standard;
} kKeys[pulse::monitor::kDoes] = {
    {"monitor_bind", "monitor_key", "key.120", "f9"}, {"effects_bind", "fx_key", "none", "None"}, {"breathe_bind", nullptr, "none", nullptr}};
int g_wheel_button = -2;                 // -2 not read yet, -1 none
std::optional<std::string> g_keys_moved; // the old keys already in the new settings, a line each; not read yet
int g_key_asked[pulse::monitor::kDoes] = {}; // 1 the new setting written, 2 the old one put away
std::string g_keys_said;

void read_keys()
{
    namespace mon = pulse::monitor;
    if (storage::available()) {
        if (g_wheel_button == -2) {
            std::string text;
            g_wheel_button = storage::read(kWheelFile, text) == storage::Result::ok && !text.empty() ? std::atoi(text.c_str()) : -1;
            if (g_wheel_button < 0 || g_wheel_button > 31)
                g_wheel_button = -1;
        }
        if (!g_keys_moved) {
            g_keys_moved.emplace();
            if (storage::read(kMovedFile, *g_keys_moved) != storage::Result::ok)
                g_keys_moved->clear();
        }
    }
    mon::Keys k;
    std::string said;
    for (int i = 0; i < mon::kDoes; i++) {
        const auto &key = kKeys[i];
        const std::string token = option<std::string>(key.option), old = key.old_option ? option<std::string>(key.old_option) : std::string();
        // A key picked before 0.2.0 goes into the new setting once, so its page says the key in use; then the old setting goes
        // to its default, which marks this profile as done. The file is only for a core that can't write the old one: the
        // settings belong to a profile and the file to all of them.
        const std::string line = std::string(key.option) + "=" + old + "\n";
        const bool moved = g_keys_moved && ("\n" + *g_keys_moved).find("\n" + line) != std::string::npos;
        const std::string was = old.empty() ? std::string() : pulse::keys::old_key(old);
        if (!moved && !was.empty() && was != key.standard) {
            const bool there = !token.empty() && token != key.standard;
            if (g_key_asked[i] < (there ? 2 : 1)) {
                g_key_asked[i] = there ? 2 : 1;
                const hub::Result r = there ? hub::set_option(kAddon, key.old_option, key.old_standard) : hub::set_option(kAddon, key.option, was);
                log("[pulse] the key picked before 0.2.0 (%s): %s, %s", old.c_str(), there ? "done, its old setting is put away" : "to the new setting", hub::name(r));
                if (there && r != hub::Result::ok && g_keys_moved) {
                    *g_keys_moved += line;
                    storage::write(kMovedFile, *g_keys_moved);
                }
            }
        }
        k.key[i] = pulse::keys::key_of(token, old, key.standard, moved);
        const std::string name = pulse::keys::key_name(k.key[i], -1);
        said += std::string(i ? ", " : "") + (i == 0 ? "monitor " : i == 1 ? "effects " : "breathe ") + (name.empty() ? "none" : name);
    }
    const std::string does = option<std::string>("wheel_does");
    k.wheel_does = does == "monitor" ? mon::Does::monitor : does == "effects" ? mon::Does::effects : does == "breathe" ? mon::Does::breathe : mon::Does::nothing;
    k.wheel = std::max(g_wheel_button, -1);
    if (k.wheel_does != mon::Does::nothing)
        said += ", wheel button " + (k.wheel < 0 ? std::string("not set") : std::to_string(k.wheel + 1)) + " (" + does + ")";
    mon::set_keys(k);
    if (said != g_keys_said) {
        g_keys_said = said;
        log("[pulse] keys: %s", said.c_str());
    }
}

// ---- 0.2.0: the engineer on the radio ----
bool say(const char *line)
{
    if (!radio::available())
        return false;
    radio::Message m;
    m.text = line;
    const int me = g_session.player();
    m.vehicle = me >= 0 && me < 22 ? uint8_t(me) : radio::NO_CAR;
    m.role = radio::Role::engineer; // with a clip it goes through the game's own engineer: his radio, volume and subtitles
    if (m.vehicle == radio::NO_CAR) {
        log("[pulse] engineer: no radio for car %d", me);
        return false;
    }
    if (g_voice && radio::clips_supported())
        m.clips = {pulse::clip_path(line)};
    radio::Posted p = radio::post(m);
    if (p.result == radio::Result::bad_audio) { // the clip is missing: the words still count
        m.clips.clear();
        p = radio::post(m);
    }
    log("[pulse] engineer: \"%s\" (%s%s)", line, radio::name(p.result), m.clips.empty() ? ", text only" : "");
    if (p.ok())
        g_line = p.id;
    return p.ok();
}

// Another addon's line on the radio: ours waits, and one of ours that hasn't started makes way for it (SWITCHBOARD's
// faults come first).
void on_radio_line(const radio::events::Line &l, const events::Context &)
{
    if (radio::addon(l) == kAddon || radio::transcript(l))
        return;
    std::lock_guard lock(g_mutex);
    g_session.radio_busy(float(l.duration_ms) / 1000.0f + 6.0f);
    if (g_line) {
        log("[pulse] engineer: his line makes way for %.*s's (%s)", int(radio::addon(l).size()), radio::addon(l).data(), radio::name(radio::cancel(g_line)));
        g_line = 0;
        g_session.not_said();
    }
}
void on_radio_start(const radio::events::Started &l, const events::Context &)
{
    std::lock_guard lock(g_mutex);
    if (l.id == g_line)
        g_line = 0;
}

// ---- 0.2.0: the MFD's page ----
std::string g_row_text[3];
void row(int i, const char *id, const std::string &text, hud::mfd::Tone tone)
{
    const std::string now = text + char('0' + int(tone));
    if (now == g_row_text[i])
        return;
    if (hud::mfd::set_text(id, text) == hud::mfd::Result::ok) {
        hud::mfd::set_tone(id, tone);
        g_row_text[i] = now;
    }
}
void show_rows()
{
    using hud::mfd::Tone;
    using Answer = pulse::Breath::Answer;
    if (!hud::mfd::available())
        return;
    const pulse::View v = g_session.view();
    const pulse::Breath &b = g_session.breath();
    char t[24];
    if (v.live && v.signal) {
        std::snprintf(t, sizeof t, "%.0f %s", v.bpm, pulse::zone_name(v.zone));
        row(0, "pulse_heart", t, v.zone == pulse::Zone::red ? Tone::red : v.zone == pulse::Zone::calm ? Tone::white : Tone::green);
        const float left = 1 - v.fatigue;
        std::snprintf(t, sizeof t, "%.0f%%", left * 100);
        row(1, "pulse_stamina", t, left > 0.5f ? Tone::green : left > 0.25f ? Tone::amber : Tone::red);
    } else {
        row(0, "pulse_heart", "---", Tone::white);
        row(1, "pulse_stamina", "---", Tone::white);
    }
    const Answer no = b.refused();
    std::snprintf(t, sizeof t, "IN %.0f s", std::ceil(b.wait()));
    if (b.on())
        row(2, "pulse_breathe", "BREATHING", Tone::green);
    else if (no == Answer::corner)
        row(2, "pulse_breathe", "IN A CORNER", Tone::amber);
    else if (no == Answer::traffic)
        row(2, "pulse_breathe", "CAR CLOSE", Tone::amber);
    else if (b.wait() > 0)
        row(2, "pulse_breathe", t, Tone::amber);
    else
        row(2, "pulse_breathe", "READY", Tone::green);
}

// The game's physics threads, several at once: nothing but the box (impacts.hpp).
void on_contact(void *, const contacts::WorldContact *c)
{
    pulse::WallContact w;
    if (c && c->car < pulse::ContactBox::kCars && pulse::wall_contact(c->normal, c->velocity, c->material, &w))
        g_session.contacts().put(c->car, w);
}

// The options, read when a session starts and every two seconds (they can change in ADDON SETTINGS in game).
void read_options()
{
    pulse::Settings s;
    s.effects = option<bool>("effects");
    s.strength = float(option<double>("effects_strength")) / 100.0f;
    s.comfort = option<std::string>("effects_style") == "comfort";
    std::string motion = option<std::string>("screen_motion");
    s.motion = motion == "reduced" ? pulse::Motion::reduced : motion == "static" ? pulse::Motion::still : pulse::Motion::full;
    s.tunnel = option<bool>("fx_tunnel");
    s.heartbeat = option<bool>("fx_heartbeat");
    s.gforce = option<bool>("fx_gforce");
    s.impact = option<bool>("fx_impact");
    s.fatigue = option<bool>("fx_fatigue");
    s.tv = option<bool>("tv_card");
    s.report = option<bool>("report");
    s.engineer = option<bool>("engineer");
    g_voice = option<bool>("engineer_voice");
    s.diagnostics = option<bool>("diagnostics");
    g_session.configure(s);
    // where the monitor and the card sit and how big they are is the game's HUD editor's (hud/slots.json)
    read_keys();
    pulse::monitor::set_report_at(option<std::string>("report_position"));
}

void send_fx(const pulse::FxData &f)
{
    postfx::Result r = postfx::set_data(kAddon, kPass, f);
    if (!g_fx_logged || r != g_fx_result) {
        g_fx_logged = true;
        g_fx_result = r;
        log("[pulse] screen effect data: %s", fx_name(r));
    }
}

void frame(double, void *)
{
    auto now = std::chrono::steady_clock::now();
    float dt = g_have_frame ? std::chrono::duration<float>(now - g_last_frame).count() : 0.0f;
    g_last_frame = now;
    g_have_frame = true;
    std::lock_guard lock(g_mutex);
    if (now - g_last_options > std::chrono::seconds(2)) {
        g_last_options = now;
        read_options();
    }
    if (const int got = pulse::monitor::g_learnt.exchange(-1); got >= 0) {
        g_wheel_button = got;
        log("[pulse] wheel button %d learnt: %s", got + 1, storage::name(storage::write(kWheelFile, std::to_string(got))));
        read_keys();
    }
    pulse::monitor::g_fx_on = g_session.settings().effects;
    g_session.set_fx_off(pulse::monitor::g_fx_off.load());
    if (pulse::monitor::g_breathe.exchange(false))
        g_session.breathe();
    g_session.tick(dt, view::paused());
    if (now - g_last_rows > std::chrono::milliseconds(250)) {
        g_last_rows = now;
        show_rows();
    }
    if (pulse::monitor::g_seen.take())
        log("[pulse] drawn: monitor");
}

} // namespace

SWOFTY_ON_LOAD
{
    log("[pulse] ready: version %s", PULSE_VERSION);
    {
        std::lock_guard lock(g_mutex);
        read_options();
        g_session.set_sink(send_fx);
        g_session.set_talk(say);
    }
    log("[pulse] live state %s, screen effect data %s, overlay %s, hud slots %s", live::available() ? "on" : "not yet",
        postfx::available() ? "available" : "unavailable", overlay::available() ? "available" : "unavailable",
        swofty::hud_slot::available() ? "available" : "unavailable (the default boxes)");
    pulse::monitor::g_session = &g_session;
    events::on_frame(frame);
    if (overlay::available()) {
        const overlay::Result a = overlay::load_font(pulse::monitor::kFont, "data/fonts/IBMPlexSansCondensed-SemiBold.ttf");
        const overlay::Result b = overlay::load_font(pulse::monitor::kFontBold, "data/fonts/IBMPlexSansCondensed-Bold.ttf");
        pulse::monitor::g_fonts = a == overlay::Result::ok && b == overlay::Result::ok;
        log("[pulse] letters: %s, %s", overlay::name(a), overlay::name(b));
        log("[pulse] monitor: %s", overlay::name(overlay::on_paint(pulse::monitor::paint)));
    }
    g_contacts = contacts::on_world_contact(kAddon, on_contact);
    log("[pulse] contacts with the world: %s; the radio: %s; the MFD's page: %s", g_contacts ? "on" : "off (hits are told by the braking)",
        radio::available() ? "on" : "off", hud::mfd::available() ? "on" : "off");
    if (radio::live()) {
        events::on<radio::events::Line>().after(on_radio_line);
        events::on<radio::events::Started>().after(on_radio_start);
    }
    if (hud::mfd::available())
        events::on<hud::mfd::events::Row>().after([](const hud::mfd::events::Row &e, const events::Context &) {
            if (hud::mfd::addon(e) == kAddon && hud::mfd::row(e) == "pulse_breathe" && e.pressed)
                pulse::monitor::g_breathe = true;
        });
    events::subscribe(SWOFTY_EVENT_ADDON_ACTION, [](const SwoftyEvent *e, void *) {
        const auto *action = e ? static_cast<const SwoftyAddonAction *>(e->data) : nullptr;
        if (action && action->action_id && std::string_view(action->action_id) == "set_wheel") {
            log("[pulse] wheel button: waiting for it");
            pulse::monitor::g_learn_asked = true;
        }
    });
    events::subscribe(SWOFTY_EVENT_SESSION_START, [](const SwoftyEvent *, void *) {
        std::lock_guard lock(g_mutex);
        read_options();
        g_session.session_start();
        pulse::monitor::g_seen.reset();
        log("[pulse] session.start");
    });
    events::subscribe(SWOFTY_EVENT_RACE_START, [](const SwoftyEvent *, void *) {
        std::lock_guard lock(g_mutex);
        g_session.race_start();
        if (g_line) { // the grid's word, if it hasn't been said yet: too late now
            radio::cancel(g_line);
            g_line = 0;
        }
    });
    // e->a says why: 0 the session ended, 1 a restart (no report), 2 the game unloaded with the session open
    events::subscribe(SWOFTY_EVENT_SESSION_END, [](const SwoftyEvent *e, void *) {
        std::lock_guard lock(g_mutex);
        g_session.session_end(int(e->a));
    });
    events::subscribe(SWOFTY_EVENT_SESSION_UNLOAD, [](const SwoftyEvent *, void *) {
        std::lock_guard lock(g_mutex);
        g_session.session_unload();
    });
    events::subscribe(telemetry::event::collision, [](const SwoftyEvent *e, void *) {
        std::lock_guard lock(g_mutex);
        g_session.collision(e->a, e->b, view::paused());
    });
    events::subscribe(telemetry::event::overtake, [](const SwoftyEvent *e, void *) {
        std::lock_guard lock(g_mutex);
        g_session.overtake(e->a, e->b, view::paused());
    });
}

SWOFTY_ADDON()
