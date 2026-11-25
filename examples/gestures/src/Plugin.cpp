#include "Gestures.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "gestures"  (names the saved loops),
    //   "sync": "internal" | "midi" | "live"  (ALT + PLAY cycles; the last one
    //     used is saved and wins over this),
    //   "bpm": 120, "ccBase": 20 (knob i sends CC ccBase + i),
    //   "midiPort": 0, "midiChannel": 1,
    //   "link" + "span": the knobs, one lane each,
    //   "keys": {"play": [...], "rec", "clear", "length"}.
    gestures::Config readConfig(const char *text)
    {
        gestures::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        const std::string sync = json.value("sync", std::string("internal"));
        config.sync = sync == "midi" ? gestures::Sync::MIDI : sync == "live" ? gestures::Sync::LIVE : gestures::Sync::INTERNAL;
        config.bpm = std::clamp(json.value("bpm", config.bpm), 20.0f, 300.0f);
        config.ccBase = std::clamp(json.value("ccBase", config.ccBase), 0, 127);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new gestures::Gestures(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<gestures::Gestures *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<gestures::Gestures *>(self)->tick(dt);
    }

    void clock(void *self, int tick)
    {
        static_cast<gestures::Gestures *>(self)->clock(tick);
    }

    void event(void *self, const char *name, const char *json)
    {
        static_cast<gestures::Gestures *>(self)->event(name, json ? json : "");
    }

    void destroy(void *self)
    {
        delete static_cast<gestures::Gestures *>(self);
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
        return std::strcmp(type, "Gestures") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Gestures", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Gestures",
  "description": "A gesture looper: record knob motion as CC loops on the clock, without a DAW.",
  "category": "midi",
  "controls": [{
    "type": "Gestures",
    "name": "Gestures",
    "description": "One CC per knob. With REC armed and the clock running, turning a knob records a loop of its motion. Without REC, turning a looped knob takes over until you let go. Hold CLEAR and turn to clear a lane, hold LENGTH and turn to set its length.",
    "footprint": {"knobs": [4, 2]},
    "keys": [
      {"role": "play", "label": "PLAY / STOP", "size": 2},
      {"role": "rec", "label": "REC", "size": 1},
      {"role": "clear", "label": "CLEAR (HOLD)", "size": 1},
      {"role": "length", "label": "LENGTH", "size": 1}
    ],
    "fields": [
      {"name": "sync", "label": "Sync", "type": "select", "options": ["internal", "midi", "live"], "default": "internal", "group": "Clock"},
      {"name": "bpm", "label": "Tempo (BPM, internal)", "type": "number", "default": 120, "min": 20, "max": 300, "group": "Clock"},
      {"name": "ccBase", "label": "First CC (knob i sends this + i)", "type": "number", "default": 20, "min": 0, "max": 127, "group": "MIDI"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"},
      {"name": "id", "label": "Saved loops name (one per Gestures)", "type": "text", "default": "gestures", "group": "Storage"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "gestures",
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
