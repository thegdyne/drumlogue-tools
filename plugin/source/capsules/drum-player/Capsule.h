#pragma once

#include "BeatFile.h"
#include "OutputGain.h"
#include "Parameters.h"
#include "Player.h"
#include <atomic>

// Drum Player: sets up and plays a Korg drumlogue over MIDI, in time with the host. It has the beats and
// the sound of the set in its file (BeatFile.h). The audio passes through; Output Gain is the starter's, and stays until there
// is a panel.
namespace capsule
{
// The editor's size: the page is drawn at this size.
inline constexpr int editorWidth = 560;
inline constexpr int editorHeight = 400;

struct Settings
{
    float gainDb = param::outputGain.defaultValue;
    Player::Asked asked;
};

class Capsule
{
public:
    // A project opens with every drum in.
    static constexpr std::array notSaved { param::kickOut.id, param::snareOut.id, param::hatsOut.id };

    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        const auto out = [&] (const auto& button, int group) { return get (button) > 0.5f ? group : 0; };
        return { get (param::outputGain),
                 { static_cast<int> (std::lround (get (param::beat))),
                   out (param::kickOut, kick) | out (param::snareOut, snare) | out (param::hatsOut, hats) } };
    }

    // Not on the audio thread, and nothing is playing: the file is read again here.
    void prepare (double sampleRate, const Settings& settings)
    {
        gain.prepare (sampleRate, settings.gainDb);
        set = beatfile::open();
        player.prepare (sampleRate, &set);
        fileState.store (static_cast<float> (set.state), std::memory_order_relaxed);
        kit.store (static_cast<float> (set.program), std::memory_order_relaxed);
        for (std::size_t i = 0; i < Set::most; ++i)
        {
            const auto there = i < set.beats.size();
            numbers[i].store (there ? static_cast<float> (set.beats[i].number) : 0.0f, std::memory_order_relaxed);
            lengths[i].store (there ? static_cast<float> (set.beats[i].bars.size()) : 0.0f, std::memory_order_relaxed);
            tempos[i].store (there ? static_cast<float> (set.beats[i].bpm) : 0.0f, std::memory_order_relaxed);
        }
    }

    void setHostTime (const engine::HostTime& now) noexcept { time = now; }

    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        gain.process (left, right, left, right, samples, settings.gainDb);
        player.run (time, settings.asked, samples);
        setUp.store (player.isSetUp() ? 1.0f : 0.0f, std::memory_order_relaxed);
        playing.store (player.isPlaying() ? 1.0f : 0.0f, std::memory_order_relaxed);
        beat.store (static_cast<float> (player.beatNow()), std::memory_order_relaxed);
        bar.store (static_cast<float> (player.beatBar()), std::memory_order_relaxed);
        out.store (static_cast<float> (player.outNow()), std::memory_order_relaxed);
        hostTempo.store (static_cast<float> (time.bpm.value_or (0.0)), std::memory_order_relaxed);
    }

    // send (sample, bytes, how many)
    template <typename Out>
    void sendMidi (Out&& send) const noexcept
    {
        for (const auto& message : player.messages())
            send (message.at, message.bytes.data(), message.size);
    }

    // What the page shows. `drums`, in this order: Set::State, the program (0 to 127), set up or not, playing or not, the
    // beat playing (its place in the set, or -1), its bar (from 0, or -1), the groups out, the host's tempo. Then each beat's
    // number (0 for none), length in bars and own tempo.
    template <typename Out>
    void live (Out&& show) const
    {
        const auto of = [] (const std::atomic<float>& v) { return v.load (std::memory_order_relaxed); };
        const std::array<float, 8> now { of (fileState), of (kit), of (setUp), of (playing), of (beat), of (bar), of (out), of (hostTempo) };
        show ("drums", std::span<const float> (now));
        const auto list = [&] (const char* name, const auto& from) {
            std::array<float, Set::most> values {};
            std::transform (from.begin(), from.end(), values.begin(), of);
            show (name, std::span<const float> (values));
        };
        list ("numbers", numbers);
        list ("lengths", lengths);
        list ("tempos", tempos);
    }

private:
    OutputGain gain;
    Set set;
    Player player;
    engine::HostTime time;
    std::atomic<float> fileState { 1.0f }, kit { -1.0f }, setUp { 0.0f }, playing { 0.0f }, beat { -1.0f }, bar { -1.0f }, out { 0.0f }, hostTempo { 0.0f };
    std::array<std::atomic<float>, Set::most> numbers {}, lengths {}, tempos {};
};
}
