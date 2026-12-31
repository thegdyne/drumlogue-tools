#include "../Capsule.h"
#include <catch2/catch_test_macros.hpp>
#include <map>
#include <string>

// The Launchpad's pads: what each does, and that the controls the panel shows move with them.
namespace
{
struct Values
{
    std::map<std::string, float>& v;
    float of (const char* id, float otherwise) const { const auto it = v.find (id); return it == v.end() ? otherwise : it->second; }
    float operator() (const params::FloatParameter& p) const { return of (p.id, p.defaultValue); }
    float operator() (const params::SteppedParameter& p) const { return of (p.id, static_cast<float> (p.defaultIndex)); }
    float operator() (const params::BoolParameter& p) const { return of (p.id, p.defaultValue ? 1.0f : 0.0f); }
};

struct Pressed
{
    std::map<std::string, float> v;
    capsule::Player::Asked asked;
    // The set is worked out from a file, so this one is written, read, and gone.
    Pressed()
    {
        const juce::TemporaryFile file (".json");
        REQUIRE (file.getFile().replaceWithText (R"({ "sound": { "kit": "D13", "knobs": {} }, "beats": {
            "1": { "bpm": 120, "bars": 4, "clean": { "kick": [[1,0,100],[17,0,100],[33,0,100],[49,0,100]], "hat": [[3,0,60],[19,0,60],[35,0,60],[51,0,60]] } },
            "2": { "bpm": 120, "bars": 8, "clean": { "kick": [[1,0,100],[17,0,100],[33,0,100],[49,0,100],[65,0,100],[69,0,99],[81,0,100],[97,0,100],[101,0,99],[113,0,100]],
                   "snare": [[5,0,100],[21,0,100],[37,0,100],[53,0,100],[72,0,100],[85,0,100],[104,0,100],[117,0,100]] } } } })"));
        const auto set = [] (const char* value) {
#if JUCE_WINDOWS
            _putenv_s ("DRUM_PLAYER_BEATS", value);
#else
            setenv ("DRUM_PLAYER_BEATS", value, 1);
#endif
        };
        v = { { "kick_beat", 1.0f }, { "snare_beat", 1.0f }, { "hats_beat", 0.0f } };
        set (file.getFile().getFullPathName().toRawUTF8());
        capsule.prepare (48000.0, capsule::Capsule::read (Values { v }));
        set ("");
        block();
    }
    void block()
    {
        std::array<float, 64> left {}, right {};
        capsule.setHostTime ({});
        capsule.process (left.data(), right.data(), 64, capsule::Capsule::read (Values { v }));
        capsule.takeMoves ([this] (const auto& p, float value) { v[p.id] = value; });
    }
    void pad (int note)
    {
        capsule.noteIn (note, 127);
        block();
        capsule.noteIn (note, 0);
        block();
    }
    capsule::Capsule capsule;
};
}

TEST_CASE ("Pads: every pad of the layout does what is printed on it", "[drums][pads]")
{
    using namespace capsule::pads;
    const auto is = [] (int note, Does does, int row, int column) { const auto p = read (note); return p.does == does && p.row == row && p.column == column; };
    CHECK (is (81, Does::beat, everyRow, 0));
    CHECK (is (86, Does::beat, everyRow, 5));
    CHECK (read (87).does == Does::fill);
    CHECK (read (88).does == Does::build);
    CHECK (is (71, Does::beat, 0, 0));
    CHECK (is (66, Does::busy, 0, 5));
    CHECK (is (77, Does::inOrOut, 0, 0));
    CHECK (is (53, Does::beat, 1, 2));
    CHECK (is (41, Does::busy, 1, 0));
    CHECK (is (57, Does::inOrOut, 1, 0));
    CHECK (is (36, Does::beat, 2, 5));
    CHECK (is (24, Does::busy, 2, 3));
    CHECK (is (37, Does::inOrOut, 2, 0));
    for (const auto note : { 0, 11, 18, 19, 20, 29, 80, 89, 90, 127 })
        CHECK (read (note).does == Does::nothing);
}

TEST_CASE ("Pads: a press moves the panel's controls, and one it can't do moves nothing", "[drums][pads]")
{
    Pressed p;
    p.pad (71);
    CHECK (p.v["kick_beat"] == 0.0f);
    CHECK (p.v["snare_beat"] == 1.0f);
    p.pad (72);
    p.pad (66);   // the busiest: beat 2 has two kicks to choose from
    CHECK (p.v["kick_busy"] == 2.0f);
    p.pad (61);
    CHECK (p.v["kick_busy"] == 1.0f);
    p.pad (77);
    CHECK (p.v["kick_out"] == 1.0f);
    p.pad (77);
    CHECK (p.v["kick_out"] == 0.0f);
    p.pad (51);   // beat 1 has no snare
    CHECK (p.v["snare_beat"] == 1.0f);
    p.pad (85);   // there is no fifth beat
    CHECK (p.v["kick_beat"] == 1.0f);
    p.pad (81);   // the whole of beat 1: its kick and hats
    CHECK (p.v["kick_beat"] == 0.0f);
    CHECK (p.v["kick_busy"] == 0.0f);
    CHECK (p.v["snare_beat"] == 1.0f);
}
