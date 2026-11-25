#include "Paddles.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "paddles"  (names the saved scores),
    //   "lives": 3, "midiPort": 0, "midiChannel": 1,
    //   "keys": {"start": [...], "more", "reset", "mode"}.
    paddles::Config readConfig(const char *text)
    {
        paddles::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        config.lives = std::clamp(json.value("lives", config.lives), 1, 9);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new paddles::Paddles(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<paddles::Paddles *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<paddles::Paddles *>(self)->tick(dt);
    }

    void destroy(void *self)
    {
        delete static_cast<paddles::Paddles *>(self);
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
        return std::strcmp(type, "Paddles") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Paddles", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Paddles",
  "description": "A party game for up to 24 players: each knob swings a paddle round its core, and every ball sent back plays a note.",
  "category": "midi",
  "controls": [{
    "type": "Paddles",
    "name": "Paddles",
    "description": "Turn a knob to swing its paddle and keep the balls off its core. START: start or end a round. BALLS +: one more ball. RESET: back to the start, ALT + RESET clears the best scores. MODE: survival or endless.",
    "footprint": {"page": true},
    "keys": [
      {"role": "start", "label": "START", "size": 2},
      {"role": "more", "label": "BALLS +", "size": 1},
      {"role": "reset", "label": "RESET", "size": 1},
      {"role": "mode", "label": "MODE", "size": 1}
    ],
    "fields": [
      {"name": "lives", "label": "Lives per core (survival)", "type": "number", "default": 3, "min": 1, "max": 9, "group": "Game"},
      {"name": "id", "label": "Name of the saved scores", "type": "text", "default": "paddles", "group": "Game"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "paddles",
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
