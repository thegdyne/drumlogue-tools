#pragma once

#include "../../engine/HostTime.h"
#include "Tr6s.h"
#include <algorithm>
#include <cmath>

// The first test: does what sets up a TR-6S get through the host? Round every eight bars, from wherever play is pressed:
//   bars 1, 2   kit 1, then kit 86        program change
//   bars 3, 4   a kick, low then high     notes and knobs
//   bars 5, 6   the snare pad, a snare    SysEx
//   bars 7, 8   the same pad, a cowbell   SysEx
class SetupTest
{
public:
    struct Message
    {
        int at = 0;
        std::array<std::uint8_t, 18> bytes {};
        int size = 0;
    };

    void prepare (double rate) noexcept
    {
        sampleRate = rate;
        playing = false;
        part = -1;
        count = 0;
    }

    void run (const engine::HostTime& time, int samples) noexcept
    {
        count = 0;
        const bool goes = time.playing && time.bpm && *time.bpm > 0.0;
        if (! goes)
        {
            if (playing)
                letGo (0);
            playing = false;
            return;
        }
        if (! playing)
            due = 0.0, half = 0, part = -1;
        playing = true;
        const auto each = 30.0 / *time.bpm * sampleRate;   // samples in half a beat
        for (; due < samples; due += each, half = (half + 1) % 64)
            step (static_cast<int> (due));
        due -= samples;
    }

    std::span<const Message> messages() const noexcept { return { list.data(), count }; }
    bool isPlaying() const noexcept { return playing; }
    int partNow() const noexcept { return part; }   // 0 to 3, or -1

private:
    static constexpr int snareSound = 5, cowbellSound = 25;

    void step (int at) noexcept
    {
        part = half / 16;
        const int beat = half / 2;
        const bool onBeat = half % 2 == 0;
        letGo (at);
        if (half == 0)
            send (at, 0xc9, 0);
        if (half == 8)
            send (at, 0xc9, tr6s::blankKit);
        if (half == 15)
            knob (at, tr6s::kick.level, 90);
        // Half a beat before the two bars it is for.
        if (half == 31)
            sound (at, snareSound);
        if (half == 47)
            sound (at, cowbellSound);
        if (part == 1)
        {
            // Each knob half a beat before its kick.
            if (onBeat)
                hit (at, tr6s::kick);
            else
                knob (at, tr6s::kick.tune, (beat + 1) % 2 == 0 ? 10 : 120);
        }
        else if (half == 15)
            knob (at, tr6s::kick.tune, 10);
        if (part >= 2 && onBeat)
            hit (at, tr6s::snare);
    }

    void sound (int at, int which) noexcept
    {
        const auto message = tr6s::chooseSound (tr6s::blankKit, tr6s::snare, which);
        add (at, message);
        knob (at, tr6s::snare.level, 100);   // twice, and different: the second is always a change
        knob (at, tr6s::snare.level, 90);
    }
    void hit (int at, const tr6s::Drum& drum) noexcept
    {
        held = drum.note;
        send (at, 0x99, drum.note, 110);
    }
    void letGo (int at) noexcept
    {
        if (held > 0)
            send (at, 0x89, held, 0);
        held = 0;
    }
    void knob (int at, int which, int value) noexcept { send (at, 0xb9, which, value); }
    void send (int at, int status, int first, int second = -1) noexcept
    {
        const std::array<std::uint8_t, 3> bytes { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (first), static_cast<std::uint8_t> (std::max (0, second)) };
        add (at, std::span (bytes).first (second < 0 ? 2 : 3));
    }
    void add (int at, std::span<const std::uint8_t> bytes) noexcept
    {
        if (count == list.size())
            return;
        auto& m = list[count++];
        m.at = at;
        m.size = static_cast<int> (bytes.size());
        std::copy (bytes.begin(), bytes.end(), m.bytes.begin());
    }

    std::array<Message, 64> list {};
    std::size_t count = 0;
    double sampleRate = 48000.0, due = 0.0;
    int half = 0, part = -1, held = 0;
    bool playing = false;
};
