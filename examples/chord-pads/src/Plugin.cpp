#include "ChordPads.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "chord-pads"  (names the saved settings),
    //   "velocity": 100  (where the VELOCITY knob starts),
    //   "midiPort": 0, "midiChannel": 1,
    //   "keys": {"pad1": [...], ..., "pad28": [...]}.
    chordpads::Config readConfig(const char *text)
    {
        chordpads::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        config.velocity = std::clamp(json.value("velocity", config.velocity), 1, 127);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new chordpads::ChordPads(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<chordpads::ChordPads *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<chordpads::ChordPads *>(self)->tick(dt);
    }

    void destroy(void *self)
    {
        delete static_cast<chordpads::ChordPads *>(self);
    }

    karl::sdk::Surface makeSurface()
    {
        karl::sdk::Surface surface{};
        surface.size = sizeof(karl::sdk::Surface);
        surface.create = &create;
        surface.frame = &frame;
        surface.tick = &tick;
        surface.destroy = &destroy;
        return surface;
    }

    const karl::sdk::Surface SURFACE = makeSurface();

    const karl::sdk::Surface *surface(const char *type)
    {
        return std::strcmp(type, "ChordPads") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"ChordPads", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Chord Pads",
  "description": "Play chords of a key from the keys: triads, sevenths and colour chords, with voicing and strum.",
  "category": "midi",
  "controls": [{
    "type": "ChordPads",
    "name": "Chord Pads",
    "description": "Each pad plays a chord of the key. Top row: KEY, SCALE, VOICING, OCTAVE, STRUM, VELOCITY. ALT + pad strums high to low.",
    "footprint": {"page": true},
    "keys": [
      {"role": "pad1", "label": "PAD 1 (I)", "size": 1},
      {"role": "pad2", "label": "PAD 2 (ii)", "size": 1},
      {"role": "pad3", "label": "PAD 3 (iii)", "size": 1},
      {"role": "pad4", "label": "PAD 4 (IV)", "size": 1},
      {"role": "pad5", "label": "PAD 5 (V)", "size": 1},
      {"role": "pad6", "label": "PAD 6 (vi)", "size": 1},
      {"role": "pad7", "label": "PAD 7 (vii)", "size": 1},
      {"role": "pad8", "label": "PAD 8 (I, octave up)", "size": 1},
      {"role": "pad9", "label": "PAD 9 (ii, octave up)", "size": 1},
      {"role": "pad10", "label": "PAD 10 (iii, octave up)", "size": 1},
      {"role": "pad11", "label": "PAD 11 (IV, octave up)", "size": 1},
      {"role": "pad12", "label": "PAD 12 (V, octave up)", "size": 1},
      {"role": "pad13", "label": "PAD 13 (I7)", "size": 1},
      {"role": "pad14", "label": "PAD 14 (ii7)", "size": 1},
      {"role": "pad15", "label": "PAD 15 (iii7)", "size": 1},
      {"role": "pad16", "label": "PAD 16 (IV7)", "size": 1},
      {"role": "pad17", "label": "PAD 17 (V7)", "size": 1},
      {"role": "pad18", "label": "PAD 18 (vi7)", "size": 1},
      {"role": "pad19", "label": "PAD 19 (vii7)", "size": 1},
      {"role": "pad20", "label": "PAD 20 (bVII)", "size": 1},
      {"role": "pad21", "label": "PAD 21 (I sus2)", "size": 1},
      {"role": "pad22", "label": "PAD 22 (I sus4)", "size": 1},
      {"role": "pad23", "label": "PAD 23 (IV add9)", "size": 1},
      {"role": "pad24", "label": "PAD 24 (IV 6)", "size": 1},
      {"role": "pad25", "label": "PAD 25 (V sus4)", "size": 1},
      {"role": "pad26", "label": "PAD 26 (V add9)", "size": 1},
      {"role": "pad27", "label": "PAD 27 (vi add9)", "size": 1},
      {"role": "pad28", "label": "PAD 28 (vi sus2)", "size": 1}
    ],
    "fields": [
      {"name": "velocity", "label": "Starting velocity", "type": "number", "default": 100, "min": 1, "max": 127, "group": "Notes"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "chord-pads",
        "1.0.0",
        TYPES,
        &surface,
        MANIFEST,
    };
}

KARL_PLUGIN_EXPORT const karl::sdk::Plugin *karl_plugin()
{
    return &PLUGIN;
}
