#pragma once

#include "BeatFile.h"
#include "OutputGain.h"
#include "Parameters.h"
#include "Player.h"
#include <atomic>

// Seed Player: plays a set of whole drum tracks on a Roland TR-6S over MIDI, one after another, in time with the host, from its file
// (BeatFile.h). Each beat's sounds are a kit saved on the machine (Tr6s.h). The audio passes through; Output Gain is the starter's.
namespace capsule
{
// The editor's size: the page is drawn at this size.
inline constexpr int editorWidth = 760;
inline constexpr int editorHeight = 500;

struct Settings
{
    float gainDb = param::outputGain.defaultValue;
    std::array<bool, param::beats.size()> beats {};
    std::array<bool, laneCount> out {};
};

class Capsule
{
public:
    // A project opens with every drum in and no button held.
    static constexpr std::array notSaved { param::beat1.id, param::beat2.id, param::beat3.id, param::beat4.id, param::beat5.id, param::beat6.id, param::beat7.id, param::beat8.id,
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
            if (settings.beats[i] && ! down[i])
                asked.beat = static_cast<int> (i);
        down = settings.beats;
        player.run (time, asked, samples);
        show();
    }

    // Lets go of the beat buttons.
    template <typename Out>
    void takeMoves (Out&& out) noexcept
    {
        for (std::size_t i = 0; i < down.size(); ++i)
            if (down[i])
                out (*param::beats[i], 0.0f);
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
    // tempo, and the kit asked for as the machine shows it (0 for none yet).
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
    }

    OutputGain gain;
    Set set;
    Player player;
    engine::HostTime time;
    std::array<bool, param::beats.size()> down {};
    std::array<std::atomic<float>, 8> now {};
    std::array<std::atomic<float>, Set::most * beatWords> beats {};
};
}
