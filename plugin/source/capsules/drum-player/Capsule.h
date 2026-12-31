#pragma once

#include "OutputGain.h"
#include "Parameters.h"
#include "SetupTest.h"
#include <atomic>

// Drum Player: sets up and plays a Korg drumlogue over MIDI, in time with the host. So far only the test that the setup
// gets through (SetupTest.h). The audio passes through; Output Gain is the starter's, and stays until there is a panel.
namespace capsule
{
// The editor's size: the page is drawn at this size.
inline constexpr int editorWidth = 560;
inline constexpr int editorHeight = 420;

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

    void prepare (double sampleRate, const Settings& settings) noexcept
    {
        gain.prepare (sampleRate, settings.gainDb);
        test.prepare (sampleRate);
    }

    void setHostTime (const engine::HostTime& now) noexcept { time = now; }

    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        gain.process (left, right, left, right, samples, settings.gainDb);
        test.run (time, samples);
        stage.store (static_cast<float> (test.stageNow()), std::memory_order_relaxed);
        playing.store (test.isPlaying() ? 1.0f : 0.0f, std::memory_order_relaxed);
    }

    // out (sample, bytes, how many)
    template <typename Out>
    void sendMidi (Out&& out) const noexcept
    {
        for (const auto& message : test.messages())
            out (message.at, message.bytes.data(), message.size);
    }

    // What the page shows: which part of the test it is in (-1 before the first setup), and whether it is playing.
    template <typename Out>
    void live (Out&& out) const
    {
        const std::array<float, 2> now { stage.load (std::memory_order_relaxed), playing.load (std::memory_order_relaxed) };
        out ("test", std::span<const float> (now));
    }

private:
    OutputGain gain;
    SetupTest test;
    engine::HostTime time;
    std::atomic<float> stage { -1.0f }, playing { 0.0f };
};
}
