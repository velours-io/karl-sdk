#include "Garden.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "garden"  (names the saved settings),
    //   "sync": "internal" | "midi" | "live"  (ALT + PLAY cycles),
    //   "bpm": 120, "scale": "minor-pentatonic", "root": 48,
    //   "threshold": 3, "voices": 4, "velocity": 100, "midiPort": 0,
    //   "midiChannel": 1 (each knob's starting velocity and channel),
    //   "keys": {"play", "seed", "clear", "rule", "speed", "note", "octave",
    //   "velocity", "length", "channel", "mute"}.
    garden::Config readConfig(const char *text)
    {
        garden::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        const std::string sync = json.value("sync", std::string("internal"));
        config.sync = sync == "midi" ? garden::Sync::MIDI : sync == "live" ? garden::Sync::LIVE : garden::Sync::INTERNAL;
        config.bpm = std::clamp(json.value("bpm", config.bpm), 20.0f, 300.0f);
        config.scale = json.value("scale", config.scale);
        config.root = std::clamp(json.value("root", config.root), 0, 127);
        config.threshold = std::clamp(json.value("threshold", config.threshold), 1, 40);
        config.voices = std::clamp(json.value("voices", config.voices), 1, 24);
        config.velocity = std::clamp(json.value("velocity", config.velocity), 1, 127);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new garden::Garden(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<garden::Garden *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<garden::Garden *>(self)->tick(dt);
    }

    void clock(void *self, int tick)
    {
        static_cast<garden::Garden *>(self)->clock(tick);
    }

    void event(void *self, const char *name, const char *json)
    {
        static_cast<garden::Garden *>(self)->event(name, json ? json : "");
    }

    void destroy(void *self)
    {
        delete static_cast<garden::Garden *>(self);
    }

    karl::sdk::Surface makeSurface()
    {
        karl::sdk::Surface surface{};
        surface.size = sizeof(karl::sdk::Surface);
        surface.create = &create;
        surface.frame = &frame;
        surface.tick = &tick;
        surface.clock = &clock;
        surface.event = &event;
        surface.destroy = &destroy;
        return surface;
    }

    const karl::sdk::Surface SURFACE = makeSurface();

    const karl::sdk::Surface *surface(const char *type)
    {
        return std::strcmp(type, "Garden") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Garden", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Garden",
  "description": "A cellular automaton over the page: each knob plays its note when cells are born around it, and draws new cells when turned.",
  "category": "midi",
  "controls": [{
    "type": "Garden",
    "name": "Garden",
    "description": "Turn: draw cells around a knob. ALT + turn: erase. Hold SPEED, or NOTE, OCTAVE, VELOCITY, LENGTH, MIDI CH or MUTE and turn a knob to edit it.",
    "footprint": {"page": true},
    "keys": [
      {"role": "play", "label": "PLAY / STOP", "size": 2},
      {"role": "seed", "label": "SEED", "size": 1},
      {"role": "clear", "label": "CLEAR", "size": 1},
      {"role": "rule", "label": "RULE", "size": 1},
      {"role": "speed", "label": "SPEED (HOLD)", "size": 1},
      {"role": "note", "label": "NOTE (HOLD)", "size": 1},
      {"role": "octave", "label": "OCTAVE (HOLD)", "size": 1},
      {"role": "velocity", "label": "VELOCITY (HOLD)", "size": 1},
      {"role": "length", "label": "LENGTH (HOLD)", "size": 1},
      {"role": "channel", "label": "MIDI CH (HOLD)", "size": 1},
      {"role": "mute", "label": "MUTE (HOLD)", "size": 1}
    ],
    "fields": [
      {"name": "sync", "label": "Sync", "type": "select", "options": ["internal", "midi", "live"], "default": "internal", "group": "Clock"},
      {"name": "bpm", "label": "Tempo (BPM, internal)", "type": "number", "default": 120, "min": 20, "max": 300, "group": "Clock"},
      {"name": "scale", "label": "Scale", "type": "select", "options": ["minor-pentatonic", "major-pentatonic", "major", "minor", "dorian", "chromatic"], "default": "minor-pentatonic", "group": "Notes"},
      {"name": "root", "label": "Root note (48 = C3)", "type": "number", "default": 48, "min": 0, "max": 127, "group": "Notes"},
      {"name": "threshold", "label": "Births that play a knob", "type": "number", "default": 3, "min": 1, "max": 40, "group": "Notes"},
      {"name": "voices", "label": "Most notes at once", "type": "number", "default": 4, "min": 1, "max": 24, "group": "Notes"},
      {"name": "velocity", "label": "Starting velocity", "type": "number", "default": 100, "min": 1, "max": 127, "group": "Notes"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Starting channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "garden",
        "1.1.0",
        TYPES,
        &surface,
        MANIFEST,
    };
}

KARL_PLUGIN_EXPORT const karl::sdk::Plugin *karl_plugin()
{
    return &PLUGIN;
}
