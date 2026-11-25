#include "Orbits.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "orbits"  (names the saved state),
    //   "sync": "internal" | "midi" | "live"  (ALT + PLAY cycles; the last one
    //     used is saved and wins over this),
    //   "bpm": 120, "scale": "minor-pentatonic", "root": 48, "snap": 16,
    //   "velocity": 100, "midiPort": 0, "midiChannel": 1,
    //   "link" + "span": the knobs, one orbit each,
    //   "keys": {"play": [...], "note", "octave", "velocity", "length", "channel", "mute"}.
    orbits::Config readConfig(const char *text)
    {
        orbits::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        const std::string sync = json.value("sync", std::string("internal"));
        config.sync = sync == "midi" ? orbits::Sync::MIDI : sync == "live" ? orbits::Sync::LIVE : orbits::Sync::INTERNAL;
        config.bpm = std::clamp(json.value("bpm", config.bpm), 20.0f, 300.0f);
        config.scale = json.value("scale", config.scale);
        config.root = std::clamp(json.value("root", config.root), 0, 127);
        config.snap = std::clamp(json.value("snap", config.snap), 0, 32);
        config.velocity = std::clamp(json.value("velocity", config.velocity), 1, 127);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new orbits::Orbits(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<orbits::Orbits *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<orbits::Orbits *>(self)->tick(dt);
    }

    void clock(void *self, int tick)
    {
        static_cast<orbits::Orbits *>(self)->clock(tick);
    }

    void event(void *self, const char *name, const char *json)
    {
        static_cast<orbits::Orbits *>(self)->event(name, json ? json : "");
    }

    void destroy(void *self)
    {
        delete static_cast<orbits::Orbits *>(self);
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
        return std::strcmp(type, "Orbits") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Orbits", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Orbits",
  "description": "Polyrhythms you set by hand: a planet circles each knob and plays a note as it passes the knob's marker.",
  "category": "midi",
  "controls": [{
    "type": "Orbits",
    "name": "Orbits",
    "description": "One orbit per knob. Turn: where the note falls. ALT + turn: times a bar. Hold NOTE, OCTAVE, VELOCITY, LENGTH, MIDI CH or MUTE and turn to edit that orbit.",
    "footprint": {"knobs": [4, 2]},
    "keys": [
      {"role": "play", "label": "PLAY / STOP", "size": 2},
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
      {"name": "snap", "label": "Marker snap (places a turn, 0 = free)", "type": "number", "default": 16, "min": 0, "max": 32, "group": "Clock"},
      {"name": "scale", "label": "Scale", "type": "select", "options": ["minor-pentatonic", "major-pentatonic", "major", "minor", "dorian", "chromatic"], "default": "minor-pentatonic", "group": "Notes"},
      {"name": "root", "label": "Root note (48 = C3)", "type": "number", "default": 48, "min": 0, "max": 127, "group": "Notes"},
      {"name": "velocity", "label": "Starting velocity", "type": "number", "default": 100, "min": 1, "max": 127, "group": "Notes"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Starting channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "orbits",
        "1.2.0",
        TYPES,
        &surface,
        MANIFEST,
    };
}

KARL_PLUGIN_EXPORT const karl::sdk::Plugin *karl_plugin()
{
    return &PLUGIN;
}
