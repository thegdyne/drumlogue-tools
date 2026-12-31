#pragma once

#include "../../engine/HostTime.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

// The first test, before any beat is built: do a kit change, knobs and notes on two channels get from a plugin,
// through the host, to the drumlogue? A kick on every beat and a closed hat between them, while the setup changes
// every so often. It goes round every six bars of 4/4:
//
//   bars 1, 2   kit B15
//   bars 3, 4   kit D13
//   bar 5       D13 again with its knobs straight after it, as the drumlogue tool's set_up does
//   bar 6       one knob turned with no kit change before it
//
// If the hat's channel is lost on the way, the hat plays the kick. If a kit change overtakes the knobs sent after it,
// bar 5 sounds like bar 4 and bar 6 still changes. Nothing here writes to the drumlogue. It allocates nothing.
namespace capsule
{
// A program, A01 to H16 as the screen shows them, to 0 to 127.
constexpr int program (char bank, int number)
{
    return (bank - 'A') * 16 + number - 1;
}

class SetupTest
{
public:
    struct Message
    {
        int at = 0;   // the sample in the block
        std::array<std::uint8_t, 3> bytes {};
        int size = 0;
    };

    static constexpr int kitChange = 0, reference = 1, knobs = 2, oneKnob = 3, stages = 4;

    void prepare (double rate) noexcept
    {
        sampleRate = rate;
        stage = asked = -1;
        waited = 0;
        playing = false;
        held = {};
    }

    // One block. The messages are in the order to send them for each sample.
    void run (const engine::HostTime& time, int samples) noexcept
    {
        count = 0;
        const bool goes = time.playing && time.bpm && *time.bpm > 0.0 && time.beats;
        if (goes)
            play (*time.beats, *time.bpm / 60.0 / sampleRate, samples);
        else
            rest (time.beats.value_or (0.0), samples);
        playing = goes;
    }

    std::span<const Message> messages() const noexcept
    {
        return { sent.data(), static_cast<std::size_t> (count) };
    }

    int stageNow() const noexcept { return stage; }
    bool isPlaying() const noexcept { return playing; }

private:
    static constexpr int kick = 0, hat = 4;   // MIDI channels, from 0
    static constexpr int drums = 11, channels = 16;
    static constexpr double ahead = 0.06;     // seconds a kit is changed before the bar it is for
    static constexpr double shortNote = 0.05; // seconds until a drum is let go
    static constexpr double settle = 0.5;     // seconds the song has to stand still before a setup is sent
    static constexpr int firstKit = program ('B', 15), referenceKit = program ('D', 13);
    static_assert (firstKit != program ('E', 1) && referenceKit != program ('E', 1), "E01 is his");

    static int stageAt (double beat) noexcept
    {
        const auto round = beat - 24.0 * std::floor (beat / 24.0);
        return round < 8.0 ? kitChange : round < 16.0 ? reference : round < 20.0 ? knobs : oneKnob;
    }

    // Stopped: everything is let go, and the setup for where the song stands is sent once, so it is there at Play.
    void rest (double beat, int samples) noexcept
    {
        if (playing)
            letGo (0);
        const auto wanted = stageAt (beat);
        if (wanted != asked)
        {
            asked = wanted;
            waited = 0;
        }
        waited += samples;
        if (wanted != stage && waited >= static_cast<int> (settle * sampleRate))
            setUp (wanted, 0);
    }

    void play (double beat, double each, int samples) noexcept
    {
        asked = -1;
        // A block starts where the last one ended, whatever the host's rounding, so no hit is lost or played twice.
        const bool follows = playing && std::abs (beat - next) < 0.01;
        const auto from = follows ? next : beat - 1.0e-6;
        const auto end = beat + samples * each;
        next = end;
        const auto place = [&] (double at) { return std::clamp (static_cast<int> (std::lround ((at - beat) / each)), 0, samples - 1); };
        const auto lead = ahead * sampleRate * each;

        if (!follows)
        {
            letGo (0);
            quiet = 0;
            if (const auto wanted = stageAt (from + lead); wanted != stage)
            {
                setUp (wanted, 0);
                quiet = static_cast<int> (ahead * sampleRate);   // the kit needs a moment before it can play
            }
        }
        else if (const auto wanted = stageAt (end + lead); wanted != stage)
            setUp (wanted, place (std::floor ((end + lead) / 4.0) * 4.0 - lead));

        for (auto half = std::ceil (from * 2.0); half / 2.0 < end; half += 1.0)
        {
            const auto at = place (half / 2.0);
            if (at >= quiet)
                hit (std::fmod (std::abs (half), 2.0) < 0.5 ? kick : hat, at);
        }
        quiet = std::max (0, quiet - samples);

        for (int channel = 0; channel < channels; ++channel)
            if (auto& left = held[static_cast<std::size_t> (channel)]; left > 0)
            {
                if (left <= samples)
                    release (channel, left - 1);
                else
                    left -= samples;
            }
    }

    void hit (int channel, int at) noexcept
    {
        auto& left = held[static_cast<std::size_t> (channel)];
        if (left > 0)
            release (channel, std::min (left - 1, at));
        add (at, 0x90 | channel, note (channel), channel == kick ? 110 : 120);
        left = at + 1 + static_cast<int> (shortNote * sampleRate);
    }

    void release (int channel, int at) noexcept
    {
        add (at, 0x80 | channel, note (channel), 0);
        held[static_cast<std::size_t> (channel)] = 0;
    }

    void letGo (int at) noexcept
    {
        for (int channel = 0; channel < channels; ++channel)
            if (held[static_cast<std::size_t> (channel)] > 0)
                release (channel, at);
    }

    void setUp (int wanted, int at) noexcept
    {
        const auto was = stage;
        stage = wanted;
        if (wanted != oneKnob || was != knobs)
        {
            load (wanted == kitChange ? firstKit : referenceKit, at);
            if (wanted == knobs || wanted == oneKnob)
            {
                add (at, 0xb0 | kick, 20, 127);   // BD tune: all the way up
                add (at, 0xb0 | kick, 23, 20);    // BD decay: short
                add (at, 0xb0 | hat, 62, 127);    // CH decay: long
            }
        }
        if (wanted == oneKnob)
            add (at, 0xb0 | kick, 20, 0);         // BD tune: all the way down
    }

    // As the tool: every drum silenced, then the program, on the first channel.
    void load (int number, int at) noexcept
    {
        letGo (at);
        for (int channel = 0; channel < drums; ++channel)
        {
            add (at, 0xb0 | channel, 120, 0);
            add (at, 0xb0 | channel, 123, 0);
        }
        add (at, 0xc0, number, -1);
    }

    static constexpr int note (int channel) noexcept
    {
        return channel == kick ? 36 : 42;
    }

    void add (int at, int status, int first, int second) noexcept
    {
        if (count < static_cast<int> (sent.size()))
            sent[static_cast<std::size_t> (count++)] = { at, { static_cast<std::uint8_t> (status), static_cast<std::uint8_t> (first), static_cast<std::uint8_t> (std::max (0, second)) }, second < 0 ? 2 : 3 };
    }

    double sampleRate = 48000.0;
    double next = 0.0;               // the beat the last block ended on
    int stage = -1, asked = -1;
    int waited = 0, quiet = 0;
    bool playing = false;
    std::array<int, channels> held {};   // samples until each is let go, counted from the block's start, plus one; 0 is not held
    std::array<Message, 256> sent {};
    int count = 0;
};
}
