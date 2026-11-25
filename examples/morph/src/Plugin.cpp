#include "Morph.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "morph"  (names the saved snapshots),
    //   "ccBase": 30  (the parameters send CC 30..36), "midiPort": 0,
    //   "midiChannel": 1, "glide": 0  (ms a recall takes),
    //   "link" + "span": the knobs, the last one (bottom right) morphs,
    //   "keys": {"snap1": [...], ... "snap8"}.
    morph::Config readConfig(const char *text)
    {
        morph::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        config.ccBase = std::clamp(json.value("ccBase", config.ccBase), 0, 127 - (morph::PARAMS - 1));
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        config.glideMs = std::clamp(json.value("glide", config.glideMs), 0.0f, 10000.0f);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new morph::Morph(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<morph::Morph *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<morph::Morph *>(self)->tick(dt);
    }

    void destroy(void *self)
    {
        delete static_cast<morph::Morph *>(self);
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
        return std::strcmp(type, "Morph") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Morph", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Morph",
  "description": "Seven CC knobs, up to eight snapshots of them, and a knob that morphs from one snapshot to the next.",
  "category": "midi",
  "controls": [{
    "type": "Morph",
    "name": "Morph",
    "description": "The first seven knobs send a CC each. The bottom right knob morphs through the stored snapshots. Snapshot key: recall. ALT + snapshot key: store. ALT + hold: clear.",
    "footprint": {"knobs": [4, 2]},
    "keys": [
      {"role": "snap1", "label": "SNAPSHOT A", "size": 1},
      {"role": "snap2", "label": "SNAPSHOT B", "size": 1},
      {"role": "snap3", "label": "SNAPSHOT C", "size": 1},
      {"role": "snap4", "label": "SNAPSHOT D", "size": 1},
      {"role": "snap5", "label": "SNAPSHOT E", "size": 1},
      {"role": "snap6", "label": "SNAPSHOT F", "size": 1},
      {"role": "snap7", "label": "SNAPSHOT G", "size": 1},
      {"role": "snap8", "label": "SNAPSHOT H", "size": 1}
    ],
    "fields": [
      {"name": "ccBase", "label": "First CC (the knobs send it and the next six)", "type": "number", "default": 30, "min": 0, "max": 121, "group": "MIDI"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"},
      {"name": "glide", "label": "Recall glide (ms, 0 = jump)", "type": "number", "default": 0, "min": 0, "max": 10000, "group": "Snapshots"},
      {"name": "id", "label": "Name of the saved snapshots", "type": "text", "default": "morph", "group": "Snapshots"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "morph",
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
