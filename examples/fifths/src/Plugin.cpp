#include "Fifths.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "fifths"  (names the saved state),
    //   "velocity": 100, "strum": 0 (ms between notes; ALT + octave knob
    //   changes it and the last one used is saved and wins over this),
    //   "midiPort": 0, "midiChannel": 1,
    //   "link" + "span": a 2x2 block of knobs,
    //   "keys": {"deg1" ... "deg7", "hold"}.
    fifths::Config readConfig(const char *text)
    {
        fifths::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        config.velocity = std::clamp(json.value("velocity", config.velocity), 1, 127);
        config.strum = std::clamp(json.value("strum", config.strum), 0, 250);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new fifths::Fifths(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<fifths::Fifths *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<fifths::Fifths *>(self)->tick(dt);
    }

    void destroy(void *self)
    {
        delete static_cast<fifths::Fifths *>(self);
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
        return std::strcmp(type, "Fifths") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Fifths", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Fifths",
  "description": "Chords on the circle of fifths: point a knob at a key and play its seven chords from seven keys.",
  "category": "midi",
  "controls": [{
    "type": "Fifths",
    "name": "Fifths",
    "description": "Top left knob points at the key on the wheel. Top right: major or minor and the chord (triad, 7th, 9th, sus2, sus4). Bottom left: inversion or open voicing. Bottom right: octave, ALT + turn: strum. Seven keys play I to vii, HOLD latches.",
    "footprint": {"knobs": [2, 2]},
    "keys": [
      {"role": "deg1", "label": "I", "size": 1},
      {"role": "deg2", "label": "ii", "size": 1},
      {"role": "deg3", "label": "iii", "size": 1},
      {"role": "deg4", "label": "IV", "size": 1},
      {"role": "deg5", "label": "V", "size": 1},
      {"role": "deg6", "label": "vi", "size": 1},
      {"role": "deg7", "label": "vii", "size": 1},
      {"role": "hold", "label": "HOLD", "size": 1}
    ],
    "fields": [
      {"name": "velocity", "label": "Velocity", "type": "number", "default": 100, "min": 1, "max": 127, "group": "Notes"},
      {"name": "strum", "label": "Strum (ms between notes, 0 = together)", "type": "number", "default": 0, "min": 0, "max": 250, "group": "Notes"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"},
      {"name": "id", "label": "Saved state name", "type": "text", "default": "fifths", "group": "Advanced"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "fifths",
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
