#include "Scope.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <cstring>

namespace
{
    // controls.json, all optional:
    //   "id": "midi-scope"  (names the saved knob settings),
    //   "keys": {"pause": [...], "clear": [...]}.
    scope::Config readConfig(const char *text)
    {
        scope::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new scope::Scope(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<scope::Scope *>(self)->frame(*input, dt);
    }

    void midiIn(void *self, const karl::sdk::MidiMessage *message)
    {
        static_cast<scope::Scope *>(self)->midiIn(*message);
    }

    void tick(void *self, float dt)
    {
        static_cast<scope::Scope *>(self)->tick(dt);
    }

    void clock(void *self, int tick)
    {
        static_cast<scope::Scope *>(self)->clock(tick);
    }

    void destroy(void *self)
    {
        delete static_cast<scope::Scope *>(self);
    }

    karl::sdk::Surface makeSurface()
    {
        karl::sdk::Surface surface{};
        surface.size = sizeof(karl::sdk::Surface);
        surface.create = &create;
        surface.frame = &frame;
        surface.midiIn = &midiIn;
        surface.tick = &tick;
        surface.clock = &clock;
        surface.destroy = &destroy;
        return surface;
    }

    const karl::sdk::Surface SURFACE = makeSurface();

    const karl::sdk::Surface *surface(const char *type)
    {
        return std::strcmp(type, "MidiScope") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"MidiScope", nullptr};

    const char *const MANIFEST = R"json({
  "label": "MIDI Scope",
  "description": "Shows the MIDI coming in, for checking a rig: notes on a piano roll, the latest CCs as graphs, the clock's tempo and jitter, and a log of the last messages.",
  "category": "tools",
  "controls": [{
    "type": "MidiScope",
    "name": "MIDI Scope",
    "description": "The first three knobs of the top row set the piano roll's time window and filter by channel and port. PAUSE freezes the display, CLEAR empties it.",
    "footprint": {"page": true},
    "keys": [
      {"role": "pause", "label": "PAUSE", "size": 1},
      {"role": "clear", "label": "CLEAR", "size": 1}
    ],
    "fields": [
      {"name": "id", "label": "Name for the saved settings", "type": "text", "default": "midi-scope"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "midi-scope",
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
