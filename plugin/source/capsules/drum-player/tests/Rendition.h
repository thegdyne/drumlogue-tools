#pragma once

#include "../Player.h"
#include <algorithm>
#include <cmath>
#include <vector>

// A Set played as a host would play it, and everything that was sent.
struct Rendition
{
    struct Sent { long at; int status, first, second, size; };   // at: samples since the first block

    static constexpr double rate = 48000.0;
    capsule::Set set;
    capsule::Player::Asked asked;
    capsule::Player player;
    std::vector<Sent> sent;
    long now = 0;
    double beat = 0.0, bpm = 120.0;
    int block = 128;
    bool inside = true;   // every message was inside its block

    explicit Rendition (capsule::Set toPlay) : set (std::move (toPlay)) { player.prepare (rate, &set); }

    void run (long samples, bool playing)
    {
        const auto start = beat;
        long done = 0;
        while (done < samples)
        {
            const auto size = static_cast<int> (std::min<long> (block, samples - done));
            engine::HostTime time;
            time.playing = playing;
            time.bpm = bpm;
            time.beats = beat;
            player.run (time, asked, size);
            std::vector<Sent> these;
            for (const auto& m : player.messages())
            {
                inside = inside && m.at >= 0 && m.at < size;
                these.push_back ({ now + m.at, m.bytes[0], m.bytes[1], m.bytes[2], m.size });
            }
            // As juce::MidiBuffer keeps them: by sample, and as they came within one.
            std::stable_sort (these.begin(), these.end(), [] (const Sent& a, const Sent& b) { return a.at < b.at; });
            sent.insert (sent.end(), these.begin(), these.end());
            now += size;
            done += size;
            if (playing)
                beat = start + static_cast<double> (done) * bpm / 60.0 / rate;
        }
    }

    std::vector<Sent> of (int kind) const   // 0x80, 0x90, 0xb0 or 0xc0, on any channel
    {
        std::vector<Sent> found;
        std::copy_if (sent.begin(), sent.end(), std::back_inserter (found), [&] (const Sent& s) { return (s.status & 0xf0) == kind; });
        return found;
    }
};
