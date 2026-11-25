#include "Labyrinth.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "labyrinth"  (names the saved best times),
    //   "scale": "minor-pentatonic", "root": 48, "midiPort": 0,
    //   "midiChannel": 1, "tiltX": [3, 0], "tiltY": [3, 1]  ([row, col] of
    //   the knobs that tilt the board, row 0 = top),
    //   "keys": {"new", "center", "reset", "size"}.
    std::array<int, 2> readKnob(const nlohmann::json &json, const char *name, std::array<int, 2> fallback)
    {
        const auto it = json.find(name);
        if (it == json.end() || !it->is_array() || it->size() != 2 || !(*it)[0].is_number_integer() ||
            !(*it)[1].is_number_integer())
        {
            return fallback;
        }
        return {std::clamp((*it)[0].get<int>(), 0, 3), std::clamp((*it)[1].get<int>(), 0, 5)};
    }

    labyrinth::Config readConfig(const char *text)
    {
        labyrinth::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        config.scale = json.value("scale", config.scale);
        config.root = std::clamp(json.value("root", config.root), 0, 127);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        config.tiltX = readKnob(json, "tiltX", config.tiltX);
        config.tiltY = readKnob(json, "tiltY", config.tiltY);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new labyrinth::Labyrinth(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<labyrinth::Labyrinth *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<labyrinth::Labyrinth *>(self)->tick(dt);
    }

    void destroy(void *self)
    {
        delete static_cast<labyrinth::Labyrinth *>(self);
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
        return std::strcmp(type, "Labyrinth") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Labyrinth", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Labyrinth",
  "description": "Two knobs tilt a board and a ball rolls through a maze under the glass. Every wall it hits plays a note.",
  "category": "midi",
  "controls": [{
    "type": "Labyrinth",
    "name": "Labyrinth",
    "description": "Turn the two tilt knobs to roll the ball from the start to the gold goal. Holes send it back to the start. A wall hit plays a note: across the board picks the scale degree, the height the octave, the impact the velocity.",
    "footprint": {"page": true},
    "keys": [
      {"role": "new", "label": "NEW MAZE", "size": 1},
      {"role": "center", "label": "CENTER", "size": 1},
      {"role": "reset", "label": "RESET", "size": 1},
      {"role": "size", "label": "SIZE", "size": 1}
    ],
    "fields": [
      {"name": "scale", "label": "Scale", "type": "select", "options": ["minor-pentatonic", "major-pentatonic", "major", "minor", "dorian", "chromatic"], "default": "minor-pentatonic", "group": "Notes"},
      {"name": "root", "label": "Root note (48 = C3)", "type": "number", "default": 48, "min": 0, "max": 127, "group": "Notes"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "labyrinth",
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
