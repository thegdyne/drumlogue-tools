#pragma once

#include "BeatFile.h"
#include "OutputGain.h"
#include "Parameters.h"
#include "Pads.h"
#include "Player.h"
#include <atomic>
#include <optional>

// Drum Player: sets up and plays a Korg drumlogue over MIDI, in time with the host, from the beats and the sound of the set in
// its file (BeatFile.h). The audio passes through; Output Gain is the starter's.
namespace capsule
{
// The editor's size: the page is drawn at this size.
inline constexpr int editorWidth = 1280;
inline constexpr int editorHeight = 880;

struct Settings
{
    float gainDb = param::outputGain.defaultValue;
    Player::Asked asked;
};

class Capsule
{
public:
    // A project opens with every drum in and no button held.
    static constexpr std::array notSaved { param::kickOut.id, param::snareOut.id, param::hatsOut.id, param::fillNow.id, param::build.id };

    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        const auto step = [&] (const auto& p) { return static_cast<int> (std::lround (get (p))); };
        const auto on = [&] (const auto& p) { return get (p) > 0.5f; };
        using namespace param;
        Settings s;
        s.gainDb = get (outputGain);
        s.asked.rows[0] = { step (kickBeat), step (kickBusy), on (kickOut), get (kickAccents), { get (kickLevel), get (kickTune), get (kickDecay) } };
        s.asked.rows[1] = { step (snareBeat), step (snareBusy), on (snareOut), get (snareAccents), { get (snareLevel), get (snareTune), get (snareDecay) } };
        s.asked.rows[2] = { step (hatsBeat), step (hatsBusy), on (hatsOut), get (hatsAccents), { get (hatsLevel), get (hatsTune), get (hatsDecay) } };
        s.asked.fills = { step (fill8), step (fill16) };
        s.asked.fillNow = on (param::fillNow);
        s.asked.build = on (param::build);
        return s;
    }

    // Not on the audio thread, and nothing is playing: the file is read again here.
    void prepare (double sampleRate, const Settings& settings)
    {
        gain.prepare (sampleRate, settings.gainDb);
        set = beatfile::open();
        player.prepare (sampleRate, &set);
        shownPlan.reset();
        for (std::size_t b = 0; b < Set::most; ++b)
        {
            const auto* beat = b < set.beats.size() ? &set.beats[b] : nullptr;
            put (beats[b * beatWords], beat != nullptr ? beat->number : 0);
            put (beats[b * beatWords + 1], beat != nullptr ? beat->bpm : 0.0);
            put (beats[b * beatWords + 2], beat != nullptr ? beat->fills.size() : 0);
            for (std::size_t row = 0; row < 3; ++row)
            {
                put (beats[b * beatWords + 3 + row * 2], beat != nullptr ? beat->ladders[row].size() : 0);
                put (beats[b * beatWords + 4 + row * 2], beat != nullptr ? beat->usual[row] : 0);
                for (std::size_t s = 0; s < 16; ++s)
                    put (pictures[(b * 3 + row) * 16 + s], 0);
                if (beat != nullptr && !beat->ladders[row].empty())
                    for (const auto& hit : beat->bars[static_cast<std::size_t> (beat->ladders[row][static_cast<std::size_t> (beat->usual[row])].bars[0])])
                        if (hit.group == 1 << row)
                            put (pictures[(b * 3 + row) * 16 + static_cast<std::size_t> (hit.grid)], hit.level);
            }
        }
    }

    void setHostTime (const engine::HostTime& given) noexcept { time = given; }

    void process (float* left, float* right, int samples, const Settings& settings) noexcept
    {
        gain.process (left, right, left, right, samples, settings.gainDb);
        auto asked = settings.asked;
        press (asked);
        player.run (time, asked, samples);
        letGo = { settings.asked.fillNow, settings.asked.build };
        landed = player.takeLanding() || landed;
        show();
    }

    // A pad of the Launchpad (Pads.h), on any channel: Bitwig puts a track's notes on channel 1.
    void noteIn (int note, int velocity) noexcept
    {
        if (velocity > 0 && pressedCount < pressed.size())
            pressed[pressedCount++] = note;
    }

    // Lets go of the two buttons, and brings the drums back in on the panel when a build has.
    template <typename Out>
    void takeMoves (Out&& out) noexcept
    {
        if (letGo[0])
            out (param::fillNow, 0.0f);
        if (letGo[1])
            out (param::build, 0.0f);
        for (std::size_t row = 0; row < 3; ++row)
        {
            static constexpr std::array beatOf { &param::kickBeat, &param::snareBeat, &param::hatsBeat };
            static constexpr std::array busyOf { &param::kickBusy, &param::snareBusy, &param::hatsBusy };
            static constexpr std::array outOf { &param::kickOut, &param::snareOut, &param::hatsOut };
            auto& move = moved[row];
            if (move.beat >= 0)
                out (*beatOf[row], static_cast<float> (move.beat));
            if (move.busy >= 0)
                out (*busyOf[row], static_cast<float> (move.busy));
            if (move.out >= 0)
                out (*outOf[row], static_cast<float> (move.out));
            move = {};
        }
        if (std::exchange (landed, false))
            for (const auto* p : { &param::kickOut, &param::snareOut, &param::hatsOut })
                out (*p, 0.0f);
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
        list (send, "steps", steps);
        list (send, "beats", beats);
        list (send, "pictures", pictures);
    }

private:
    static constexpr std::size_t beatWords = 9;

    // What the pads have changed since the last takeMoves, or -1: the panel and the project follow.
    struct Moved
    {
        int beat = -1, busy = -1, out = -1;
    };

    void press (Player::Asked& asked) noexcept
    {
        if (set.state == Set::ready)
            for (std::size_t i = 0; i < pressedCount; ++i)
            {
                const auto pad = pads::read (pressed[i]);
                if (pad.does == pads::Does::fill)
                    asked.fillNow = true;
                if (pad.does == pads::Does::build)
                    asked.build = true;
                for (int row = 0; row < 3; ++row)
                    if (pad.row == row || pad.row == pads::everyRow)
                        turn (asked, row, pad);
            }
        pressedCount = 0;
    }

    void turn (Player::Asked& asked, int which, const pads::Pad& pad) noexcept
    {
        const auto row = static_cast<std::size_t> (which);
        auto& wanted = asked.rows[row];
        auto& move = moved[row];
        const auto patterns = [&] (int beat) { return static_cast<int> (set.beats[static_cast<std::size_t> (beat)].ladders[row].size()); };
        const auto last = static_cast<int> (set.beats.size()) - 1;
        if (pad.does == pads::Does::beat && pad.column <= last && patterns (pad.column) > 0)   // a beat without this drum is left alone
        {
            move.beat = wanted.beat = pad.column;
            move.busy = wanted.busy = 0;
        }
        // Six pads over however many patterns there are: the first is always the sparsest and the last the busiest.
        if (const auto n = patterns (std::clamp (wanted.beat, 0, last)); pad.does == pads::Does::busy && n > 0)
            move.busy = wanted.busy = 1 + static_cast<int> (std::lround (pad.column * (n - 1) / 5.0));
        if (pad.does == pads::Does::inOrOut)
        {
            wanted.out = ! wanted.out;
            move.out = wanted.out ? 1 : 0;
        }
    }

    template <typename Value>
    static void put (std::atomic<float>& to, Value value) noexcept { to.store (static_cast<float> (value), std::memory_order_relaxed); }

    template <typename Out, std::size_t n>
    static void list (Out&& send, const char* name, const std::array<std::atomic<float>, n>& from)
    {
        std::array<float, n> values {};
        std::transform (from.begin(), from.end(), values.begin(), [] (const auto& v) { return v.load (std::memory_order_relaxed); });
        send (name, std::span<const float> (values));
    }

    // now: Set::State, the program, set up, playing, the bar's place in 16 (0 for none), the step, the fill's beat and number
    // (-1 for none), bars of the build left, fill asked, build asked, the host's tempo, how many knobs the set has; then for
    // kick, snare and hats: beat, pattern, out.
    void show() noexcept
    {
        const auto* plan = player.now();
        put (now[0], set.state);
        put (now[1], set.program);
        put (now[2], player.isSetUp());
        put (now[3], player.isPlaying());
        put (now[4], plan != nullptr ? plan->place : 0);
        put (now[5], player.step());
        put (now[6], plan != nullptr ? plan->fillBeat : -1);
        put (now[7], plan != nullptr ? plan->fill : -1);
        put (now[8], plan != nullptr ? plan->building : 0);
        put (now[9], player.fillIsNext());
        put (now[10], player.buildIsNext());
        put (now[11], time.bpm.value_or (0.0));
        put (now[12], set.turns.size());
        if (set.state != Set::ready)
            return;
        // The hits of the bar change with the bar, or while stopped with what is asked for.
        std::array<Player::Playing, 3> rows;
        for (std::size_t row = 0; row < 3; ++row)
            rows[row] = plan != nullptr ? plan->rows[row] : player.preview (static_cast<int> (row));
        for (std::size_t row = 0; row < 3; ++row)
        {
            put (now[13 + row * 3], rows[row].beat);
            put (now[14 + row * 3], rows[row].busy);
            put (now[15 + row * 3], rows[row].out);
        }
        unsigned key = plan != nullptr ? static_cast<unsigned> (plan->place) : 0u;
        for (const auto& row : rows)
            key = ((key * 31u + static_cast<unsigned> (row.beat)) * 10007u + static_cast<unsigned> (row.bar + 1)) * 101u + static_cast<unsigned> (row.accents);
        if (key == shownPlan)
            return;
        shownPlan = key;
        // For each row and step: its main drum, then the others with it (the tom, the rimshot, the open hat).
        std::array<float, 96> levels {};
        for (std::size_t row = 0; row < 3; ++row)
            if (rows[row].bar >= 0)
            {
                int loudest = 0;
                const auto& hits = set.beats[static_cast<std::size_t> (rows[row].beat)].bars[static_cast<std::size_t> (rows[row].bar)];
                for (const auto& hit : hits)
                    if (hit.group == 1 << row)
                        loudest = std::max (loudest, hit.level);
                for (const auto& hit : hits)
                    if (hit.group == 1 << row)
                    {
                        const bool main = hit.part == 0 || hit.part == 1 || hit.part == 4;
                        auto& level = levels[(row * 16 + static_cast<std::size_t> (hit.grid)) * 2 + (main ? 0 : 1)];
                        level = std::max (level, static_cast<float> (Player::accented (hit.level, loudest, rows[row].accents)));
                    }
            }
        for (std::size_t i = 0; i < levels.size(); ++i)
            put (steps[i], levels[i]);
    }

    OutputGain gain;
    Set set;
    Player player;
    engine::HostTime time;
    std::array<bool, 2> letGo {};
    std::array<int, 32> pressed {};      // the notes of this block
    std::size_t pressedCount = 0;
    std::array<Moved, 3> moved {};
    bool landed = false;
    std::optional<unsigned> shownPlan;
    std::array<std::atomic<float>, 22> now {};
    std::array<std::atomic<float>, 96> steps {};
    std::array<std::atomic<float>, Set::most * beatWords> beats {};      // number, tempo, fills, then patterns and usual one for each row
    std::array<std::atomic<float>, Set::most * 3 * 16> pictures {};      // the first bar of each beat's usual patterns
};
}
