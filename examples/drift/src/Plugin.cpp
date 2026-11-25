#include "Drift.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "drift"  (names the saved state),
    //   "sync": "internal" | "midi" | "live"  (ALT + PLAY cycles; the last one
    //     used is saved and wins over this),
    //   "bpm": 120, "scale": "minor-pentatonic", "root": 48,
    //   "velocity": 100, "midiPort": 0, "midiChannel": 1,
    //   "link" + "span": [2, 2], the four knobs,
    //   "keys": {"play": [...], "one", "zero", "random"}.
    drift::Config readConfig(const char *text)
    {
        drift::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        const std::string sync = json.value("sync", std::string("internal"));
        config.sync = sync == "midi" ? drift::Sync::MIDI : sync == "live" ? drift::Sync::LIVE : drift::Sync::INTERNAL;
        config.bpm = std::clamp(json.value("bpm", config.bpm), 20.0f, 300.0f);
        config.scale = json.value("scale", config.scale);
        config.root = std::clamp(json.value("root", config.root), 0, 127);
        config.velocity = std::clamp(json.value("velocity", config.velocity), 1, 127);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new drift::Drift(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<drift::Drift *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<drift::Drift *>(self)->tick(dt);
    }

    void clock(void *self, int tick)
    {
        static_cast<drift::Drift *>(self)->clock(tick);
    }

    void event(void *self, const char *name, const char *json)
    {
        static_cast<drift::Drift *>(self)->event(name, json ? json : "");
    }

    void destroy(void *self)
    {
        delete static_cast<drift::Drift *>(self);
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
        return std::strcmp(type, "Drift") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Drift", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Drift",
  "description": "A looping random melody that slowly changes: a loop of bits where each bit coming round may flip.",
  "category": "midi",
  "controls": [{
    "type": "Drift",
    "name": "Drift",
    "description": "Knobs: CHANCE, LENGTH, RANGE, RATE (ALT + turn: gate length). WRITE 1 and WRITE 0 set the next bit coming round, RANDOM makes a new loop. ALT + PLAY: the sync.",
    "footprint": {"knobs": [2, 2]},
    "keys": [
      {"role": "play", "label": "PLAY / STOP", "size": 2},
      {"role": "one", "label": "WRITE 1", "size": 1},
      {"role": "zero", "label": "WRITE 0", "size": 1},
      {"role": "random", "label": "RANDOM", "size": 1}
    ],
    "fields": [
      {"name": "sync", "label": "Sync", "type": "select", "options": ["internal", "midi", "live"], "default": "internal", "group": "Clock"},
      {"name": "bpm", "label": "Tempo (BPM, internal)", "type": "number", "default": 120, "min": 20, "max": 300, "group": "Clock"},
      {"name": "scale", "label": "Scale", "type": "select", "options": ["minor-pentatonic", "major-pentatonic", "major", "minor", "dorian", "chromatic"], "default": "minor-pentatonic", "group": "Notes"},
      {"name": "root", "label": "Lowest note (48 = C3)", "type": "number", "default": 48, "min": 0, "max": 127, "group": "Notes"},
      {"name": "velocity", "label": "Velocity", "type": "number", "default": 100, "min": 1, "max": 127, "group": "Notes"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"},
      {"name": "id", "label": "Saved state name (two Drifts need two)", "type": "text", "default": "drift", "group": "Advanced"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "drift",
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
