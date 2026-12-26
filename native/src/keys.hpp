// SPDX-License-Identifier: MIT
// 0.2.0: PULSE's keys: any key, mouse or pad button (the launcher's keybind option) or a wheel's button learnt by holding
// it. From Driver Momentum, by the same author. Pure logic, for the tests.
#pragma once
#include <swofty/keybind.hpp>

#include <windows.h>
#ifdef _MSC_VER
#pragma comment(lib, "user32.lib") // MapVirtualKeyW; build.sh asks for it with -luser32
#endif

#include <bit>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

namespace pulse::keys {

using swofty::keybind::Binding;

// 0.1.1's settings ("f9", "off", "F10", "Home", "None"...) as a binding's token
inline std::string old_key(std::string_view id)
{
    if (id == "Home")
        return "key.36";
    if (id == "End")
        return "key.35";
    if (id.size() >= 2 && (id[0] == 'f' || id[0] == 'F')) {
        int n = 0;
        for (char c : id.substr(1))
            n = c >= '0' && c <= '9' ? n * 10 + (c - '0') : 100;
        if (n >= 1 && n <= 12)
            return "key." + std::to_string(111 + n);
    }
    return "none";
}

// The key in use. Until the one picked before 0.2.0 has moved to the new setting (`moved`: the plugin does it, once), it
// stands for the new setting's default (`standard`); after that the new setting says it alone.
// The mouse's wheel only reaches an addon that holds the focus, so never on track: none.
inline Binding key_of(std::string_view token, std::string_view old_id, std::string_view standard, bool moved = false)
{
    const std::string use = !old_id.empty() && !moved && (token.empty() || token == standard) ? old_key(old_id) : std::string(token);
    const Binding b = Binding::parse(use);
    return b.kind == Binding::WheelUp || b.kind == Binding::WheelDown ? Binding{} : b;
}

// what the cap on the screen says
inline std::string key_name(const Binding &b, int wheel)
{
    char out[24];
    switch (b.kind) {
    case Binding::Key: {
        const uint32_t c = b.code;
        if (c >= 0x70 && c <= 0x87)
            std::snprintf(out, sizeof out, "F%u", unsigned(c - 0x6F));
        else if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'))
            std::snprintf(out, sizeof out, "%c", char(c));
        else if (c >= 0x60 && c <= 0x69)
            std::snprintf(out, sizeof out, "NUM %u", unsigned(c - 0x60));
        else {
            static constexpr struct {
                uint32_t code;
                const char *name;
            } kNames[] = {{0x08, "BACK"},  {0x09, "TAB"},   {0x0D, "ENTER"}, {0x10, "SHIFT"}, {0x11, "CTRL"},  {0x12, "ALT"},   {0x13, "PAUSE"},
                          {0x14, "CAPS"},  {0x1B, "ESC"},   {0x20, "SPACE"}, {0x21, "PGUP"},  {0x22, "PGDN"},  {0x23, "END"},   {0x24, "HOME"},
                          {0x25, "LEFT"},  {0x26, "UP"},    {0x27, "RIGHT"}, {0x28, "DOWN"},  {0x2C, "PRTSC"}, {0x2D, "INS"},   {0x2E, "DEL"},
                          {0x6A, "NUM *"}, {0x6B, "NUM +"}, {0x6D, "NUM -"}, {0x6E, "NUM ."}, {0x6F, "NUM /"}, {0x90, "NUM LK"}, {0x91, "SCR LK"},
                          {0xA0, "SHIFT"}, {0xA1, "SHIFT"}, {0xA2, "CTRL"},  {0xA3, "CTRL"},  {0xA4, "ALT"},   {0xA5, "ALT"},   {0xBB, "+"},
                          {0xBC, ","},     {0xBD, "-"},     {0xBE, "."}};
            for (const auto &x : kNames)
                if (x.code == c)
                    return x.name;
            // the keys whose sign depends on the keyboard: what Windows prints for them here
            char sign = 0;
            if (const UINT mapped = MapVirtualKeyW(c, MAPVK_VK_TO_CHAR) & 0x7FFF; mapped > 32 && mapped < 127)
                sign = char(mapped);
            std::snprintf(out, sizeof out, sign ? "%c" : "KEY %u", sign ? int(sign) : int(c));
        }
        return out;
    }
    case Binding::Mouse:
        for (size_t i = 0; i < std::size(swofty::keybind::mouse); ++i)
            if (swofty::keybind::mouse[i].mask == b.code) {
                std::snprintf(out, sizeof out, "MOUSE %u", unsigned(i + 1));
                return out;
            }
        return "MOUSE";
    case Binding::LT:
        return "LT";
    case Binding::RT:
        return "RT";
    case Binding::Pad:
        for (const auto &x : swofty::keybind::pad)
            if (x.mask == b.code) {
                std::string name(x.token.substr(4));
                for (char &c : name)
                    c = c >= 'a' && c <= 'z' ? char(c - 32) : c;
                return name;
            }
        return "PAD";
    default:
        break;
    }
    if (wheel < 0)
        return {};
    std::snprintf(out, sizeof out, "WHEEL %d", wheel + 1);
    return out;
}

// Learns a wheel's button: held alone for a second (SWITCHBOARD's, by the same author)
class WheelLearn {
public:
    static constexpr double kHold = 1.0, kGiveUp = 15.0;
    void start(double now)
    {
        *this = WheelLearn{};
        on_ = true;
        t0_ = now;
    }
    bool on() const { return on_; } // false again once it is learnt, or given up
    std::optional<int> frame(uint32_t held, double now)
    {
        if (!on_)
            return std::nullopt;
        ignore_ = first_ ? held : ignore_ & held; // what was down as it started, until it is let go
        first_ = false;
        const uint32_t down = held & ~ignore_;
        const uint32_t one = std::has_single_bit(down) ? down : 0;
        if (one != one_) {
            one_ = one;
            since_ = now;
        }
        if (one_ && now - since_ >= kHold) {
            on_ = false;
            return std::countr_zero(one_);
        }
        if (now - t0_ >= kGiveUp)
            on_ = false;
        return std::nullopt;
    }

private:
    bool on_ = false, first_ = true;
    uint32_t ignore_ = 0, one_ = 0;
    double t0_ = 0, since_ = 0;
};

} // namespace pulse::keys
