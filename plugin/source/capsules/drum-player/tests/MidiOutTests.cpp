#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>

// The plugin as the host has it: what it sends comes out of processBlock, and what came in doesn't.
TEST_CASE ("Drum Player: its MIDI comes out, and the MIDI that came in doesn't", "[drums][midi]")
{
    PluginProcessor processor;
    CHECK (processor.producesMidi());
    processor.prepareToPlay (48000.0, 128);
    juce::AudioBuffer<float> audio (2, 128);
    int programs = 0, came = 0;
    for (int block = 0; block < 400; ++block)
    {
        audio.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (16, 40, block % 128), 0);
        processor.processBlock (audio, midi);
        for (const auto meta : midi)
        {
            const auto message = meta.getMessage();
            programs += message.isProgramChange() ? 1 : 0;
            came += message.getChannel() == 16 ? 1 : 0;
        }
    }
    CHECK (programs == 1);
    CHECK (came == 0);

    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (3, 60, 1.0f), 0);
    processor.processBlockBypassed (audio, midi);
    CHECK (midi.isEmpty());
}
