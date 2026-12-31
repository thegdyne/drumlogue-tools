# Outside parts used, and their licences

| What | Used for | Licence |
|---|---|---|
| [python-rtmidi](https://github.com/SpotlightKid/python-rtmidi), with RtMidi | MIDI to the drum machine | MIT |
| [mido](https://github.com/mido/mido) | installed beside it | MIT |
| [NumPy](https://numpy.org), [SciPy](https://scipy.org) | measuring | BSD 3-clause |
| [python-sounddevice](https://github.com/spatialaudio/python-sounddevice), with PortAudio | recording the drum machine | MIT |
| [python-soundfile](https://github.com/bastibe/python-soundfile), with libsndfile | reading a recording | BSD 3-clause; libsndfile LGPL |
| [Demucs](https://github.com/facebookresearch/demucs), model htdemucs | separating the drums | MIT code. Check the model's terms before any release |
| [PyTorch](https://pytorch.org) | runs Demucs | BSD style |
| [midi.guide](https://midi.guide/d/korg/drumlogue/) numbers, in `map.json` | notes and controls | CC BY-SA 4.0 |
| [logue SDK](https://github.com/korginc/logue-sdk) | our own units, in `units/` | BSD 3-clause |

The listening program named in `settings.json` is not part of this repo.

The plugin has its own parts, as submodules: JUCE, clap-juce-extensions, cmake-includes and melatonin_inspector. Their
licences come with them.
