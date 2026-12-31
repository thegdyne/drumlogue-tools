#pragma once

#include "BeatFile.h"
#include "OutputGain.h"
#include "Parameters.h"
#include "Player.h"
#include <atomic>

// Drum Player: sets up and plays a Korg drumlogue over MIDI, in time with the host. So far beat 9 of
// the set in its file (BeatFile.h). The audio passes through; Output Gain is the starter's, and stays until there is a panel.
namespace capsule
{
// The editor's size: the page is drawn at this size.
inline constexpr int editorWidth = 560;
inline constexpr int editorHeight = 300;

struct Settings
{
    float gainDb = param::outputGain.defaultValue;
};

class Capsule
{
public:
    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        return { get (param::outputGain) };
    }

    // Not on the audio thread, and nothing is playing: the file is read again here.
    void prepare (double sampleRate, const Settings& settings)
    {
        gain.prepare (sampleRate, settings.gainDb);
        song = beatfile::open();
        player.prepare (sampleRate, &song);
        fileState.store (static_cast<float> (song.state), std::memory_order_relaxed);
        kit.store (static_cast<float> (song.program), std::memory_order_relaxed);
        bars.store (static_cast<float> (song.bars.size()), std::memory_order_relaxed);
        ownTempo.store (static_cast<float> (song.bpm), std::memory_order_relaxed);
    }

    void setHostTime (const engine::HostTime& now) noexcept { time = now; }

    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        gain.process (left, right, left, right, samples, settings.gainDb);
        player.run (time, samples);
        setUp.store (player.isSetUp() ? 1.0f : 0.0f, std::memory_order_relaxed);
        playing.store (player.isPlaying() ? 1.0f : 0.0f, std::memory_order_relaxed);
        bar.store (static_cast<float> (player.beatBar()), std::memory_order_relaxed);
        hostTempo.store (static_cast<float> (time.bpm.value_or (0.0)), std::memory_order_relaxed);
    }

    // out (sample, bytes, how many)
    template <typename Out>
    void sendMidi (Out&& out) const noexcept
    {
        for (const auto& message : player.messages())
            out (message.at, message.bytes.data(), message.size);
    }

    // What the page shows, in this order: Song::State, the program (0 to 127), set up or not, playing or not, the beat's
    // bar (from 0, or -1), how many it has, its own tempo, the host's.
    template <typename Out>
    void live (Out&& out) const
    {
        const auto of = [] (const std::atomic<float>& v) { return v.load (std::memory_order_relaxed); };
        const std::array<float, 8> now { of (fileState), of (kit), of (setUp), of (playing), of (bar), of (bars), of (ownTempo), of (hostTempo) };
        out ("drums", std::span<const float> (now));
    }

private:
    OutputGain gain;
    Song song;
    Player player;
    engine::HostTime time;
    std::atomic<float> fileState { 1.0f }, kit { -1.0f }, setUp { 0.0f }, playing { 0.0f }, bar { -1.0f }, bars { 0.0f }, ownTempo { 0.0f }, hostTempo { 0.0f };
};
}
