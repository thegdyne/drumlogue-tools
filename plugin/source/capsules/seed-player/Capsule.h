#pragma once

#include "BeatFile.h"
#include "OutputGain.h"
#include "Parameters.h"
#include "Player.h"
#include <atomic>

// SeedPLYR (Seed Player until 2 January 2027): plays a set of whole drum tracks on a Roland TR-6S over MIDI, one after another, in time with the host, from its file
// (BeatFile.h). Each beat's sounds are a kit saved on the machine (Tr6s.h). The audio passes through; Output Gain is the starter's.
namespace capsule
{
// The editor's size: the page is drawn at this size.
inline constexpr int editorWidth = 760;
inline constexpr int editorHeight = 650;

struct Settings
{
    float gainDb = param::outputGain.defaultValue;
    std::array<bool, param::beats.size()> beats {};
    std::array<bool, laneCount> out {};
    bool loop = false, breakdown = false, roll = false;
    float energy = param::energy.defaultValue, accents = param::accents.defaultValue;
    int rollSize = param::rollSize.defaultIndex, breakdownBars = param::breakdownBars.defaultIndex;
};

class Capsule
{
public:
    // A project opens with every drum in, nothing pressed, and the track as it is.
    static constexpr std::array notSaved { param::loop.id, param::breakdown.id, param::roll.id, param::energy.id, param::beat1.id, param::beat2.id, param::beat3.id, param::beat4.id, param::beat5.id, param::beat6.id, param::beat7.id, param::beat8.id,
        param::kickOut.id, param::snareOut.id, param::hatsOut.id, param::snare2Out.id, param::rimOut.id, param::openHatOut.id };

    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        Settings s;
        s.gainDb = get (param::outputGain);
        for (std::size_t i = 0; i < s.beats.size(); ++i)
            s.beats[i] = get (*param::beats[i]) > 0.5f;
        for (std::size_t i = 0; i < s.out.size(); ++i)
            s.out[i] = get (*param::outs[i]) > 0.5f;
        s.loop = get (param::loop) > 0.5f;
        s.breakdown = get (param::breakdown) > 0.5f;
        s.roll = get (param::roll) > 0.5f;
        s.energy = get (param::energy);
        s.accents = get (param::accents);
        s.rollSize = juce::roundToInt (static_cast<float> (get (param::rollSize)));
        s.breakdownBars = juce::roundToInt (static_cast<float> (get (param::breakdownBars)));
        return s;
    }

    // Not on the audio thread, and nothing is playing: the file is read again here.
    void prepare (double sampleRate, const Settings& settings)
    {
        gain.prepare (sampleRate, settings.gainDb);
        set = beatfile::open();
        player.prepare (sampleRate, &set);
        for (std::size_t i = 0; i < Set::most; ++i)
        {
            const auto* beat = i < set.beats.size() ? &set.beats[i] : nullptr;
            put (beats[i * beatWords], beat != nullptr ? beat->number : 0);
            put (beats[i * beatWords + 1], beat != nullptr ? beat->bpm : 0.0);
            put (beats[i * beatWords + 2], beat != nullptr ? beat->bars.size() : 0);
            for (std::size_t l = laneSnare2; l < laneCount; ++l)
                put (beats[i * beatWords + l], beat != nullptr && beat->extra[l]);
        }
        show();
    }

    void setHostTime (const engine::HostTime& given) noexcept { time = given; }

    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        gain.process (left, right, left, right, samples, settings.gainDb);
        Player::Asked asked;
        asked.out = settings.out;
        for (std::size_t i = 0; i < settings.beats.size(); ++i)
            if (settings.beats[i] && ! last.beats[i])
                asked.beat = static_cast<int> (i);
        asked.loop = settings.loop;
        asked.roll = settings.roll && ! last.roll;
        asked.breakdown = settings.breakdown && ! last.breakdown;
        asked.energy = static_cast<double> (settings.energy) / 100.0;
        asked.accents = static_cast<double> (settings.accents) / 100.0;
        asked.rollSize = std::clamp (settings.rollSize, 0, static_cast<int> (rolls.size()) - 1);
        asked.breakdownBars = 4 << std::clamp (settings.breakdownBars, 0, 3);
        last = settings;
        player.run (time, asked, samples);
        show();
    }

    // Lets go of what was pressed, and shows whether there is a loop.
    template <typename Out>
    void takeMoves (Out&& out) noexcept
    {
        for (std::size_t i = 0; i < last.beats.size(); ++i)
            if (last.beats[i])
                out (*param::beats[i], 0.0f);
        if (last.roll)
            out (param::roll, 0.0f);
        if (last.breakdown)
            out (param::breakdown, 0.0f);
        if (set.state == Set::ready && last.loop != player.isLoop())
            out (param::loop, player.isLoop() ? 1.0f : 0.0f);
    }

    // send (sample, bytes, how many)
    template <typename Out>
    void sendMidi (Out&& send) const noexcept
    {
        for (const auto& message : player.messages())
            send (message.at, message.bytes.data(), message.size);
    }

    // What the page shows. The words of each list are where show() and prepare() put them.
    template <typename Out>
    void live (Out&& send) const
    {
        list (send, "now", now);
        list (send, "beats", beats);
    }

private:
    static constexpr std::size_t beatWords = laneCount;   // number, tempo, bars, then which extra drums it has

    template <typename Value>
    static void put (std::atomic<float>& to, Value value) noexcept { to.store (static_cast<float> (value), std::memory_order_relaxed); }

    template <typename Out, std::size_t n>
    static void list (Out&& send, const char* name, const std::array<std::atomic<float>, n>& from)
    {
        std::array<float, n> values {};
        std::transform (from.begin(), from.end(), values.begin(), [] (const auto& v) { return v.load (std::memory_order_relaxed); });
        send (name, std::span<const float> (values));
    }

    // now: Set::State, playing, the beat's place in the set, its bar from 0, whether the set is over, the step (-1 for none), the host's
    // tempo, the kit asked for as the machine shows it (0 for none yet), whether it is a loop, a breakdown's bars to the drop (0 for none)
    // and how many it has, and whether there is a roll by hand.
    void show() noexcept
    {
        const auto p = player.place();
        put (now[0], set.state);
        put (now[1], player.isPlaying());
        put (now[2], p.beat);
        put (now[3], p.bar);
        put (now[4], p.over);
        put (now[5], player.step());
        put (now[6], time.bpm.value_or (0.0));
        put (now[7], player.kitNow() + 1);
        put (now[8], player.isLoop());
        put (now[9], p.left);
        put (now[10], p.length);
        put (now[11], p.rolling);
    }

    OutputGain gain;
    Set set;
    Player player;
    engine::HostTime time;
    Settings last;
    std::array<std::atomic<float>, 12> now {};
    std::array<std::atomic<float>, Set::most * beatWords> beats {};
};
}
