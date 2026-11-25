#include "Rhythm.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <sstream>
#include <vector>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "rhythm"  (names the saved settings and best results),
    //   "sync": "internal" | "midi" | "live"  (ALT + START cycles; the last
    //     one used is saved and wins over this, as does the tempo),
    //   "bpm": 100, "notes": "36 38 42 46 45 49" or [36, 38, ...]  (one
    //     drum note per lane, left to right), "midiPort": 0, "midiChannel": 10,
    //   "keys": {"start", "pattern", "speed", "reset", "lane1" .. "lane6"}.
    rhythm::Config readConfig(const char *text)
    {
        rhythm::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        const std::string sync = json.value("sync", std::string("internal"));
        config.sync = sync == "midi" ? rhythm::Sync::MIDI : sync == "live" ? rhythm::Sync::LIVE : rhythm::Sync::INTERNAL;
        config.bpm = std::clamp(json.value("bpm", config.bpm), 20.0f, 300.0f);
        // An array, or the configurator's text field: numbers apart.
        std::vector<int> notes;
        const nlohmann::json given = json.value("notes", nlohmann::json());
        if (given.is_array())
        {
            for (const auto &note : given)
            {
                notes.push_back(note.is_number_integer() ? note.get<int>() : -1);
            }
        }
        if (given.is_string())
        {
            std::string list = given.get<std::string>();
            std::replace(list.begin(), list.end(), ',', ' ');
            std::istringstream words(list);
            for (int note; words >> note;)
            {
                notes.push_back(note);
            }
        }
        for (size_t i = 0; i < notes.size() && i < config.notes.size(); i++)
        {
            if (notes[i] >= 0)
            {
                config.notes[i] = std::clamp(notes[i], 0, 127);
            }
        }
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new rhythm::Rhythm(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<rhythm::Rhythm *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<rhythm::Rhythm *>(self)->tick(dt);
    }

    void clock(void *self, int tick)
    {
        static_cast<rhythm::Rhythm *>(self)->clock(tick);
    }

    void event(void *self, const char *name, const char *json)
    {
        static_cast<rhythm::Rhythm *>(self)->event(name, json ? json : "");
    }

    void destroy(void *self)
    {
        delete static_cast<rhythm::Rhythm *>(self);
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
        return std::strcmp(type, "Rhythm") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Rhythm", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Rhythm",
  "description": "A rhythm trainer: drum notes fall down the knob columns, and a flick of the bottom knob as one reaches its ring plays it.",
  "category": "midi",
  "controls": [{
    "type": "Rhythm",
    "name": "Rhythm",
    "description": "Flick a bottom knob as a note touches its ring. START plays a 16 bar round of the chosen pattern. ALT + START: the sync. ALT + turn: the tempo (internal clock).",
    "footprint": {"page": true},
    "keys": [
      {"role": "start", "label": "START / STOP", "size": 2},
      {"role": "pattern", "label": "PATTERN", "size": 1},
      {"role": "speed", "label": "SPEED", "size": 1},
      {"role": "reset", "label": "RESET", "size": 1},
      {"role": "lane1", "label": "LANE 1", "size": 1},
      {"role": "lane2", "label": "LANE 2", "size": 1},
      {"role": "lane3", "label": "LANE 3", "size": 1},
      {"role": "lane4", "label": "LANE 4", "size": 1},
      {"role": "lane5", "label": "LANE 5", "size": 1},
      {"role": "lane6", "label": "LANE 6", "size": 1}
    ],
    "fields": [
      {"name": "sync", "label": "Sync", "type": "select", "options": ["internal", "midi", "live"], "default": "internal", "group": "Clock"},
      {"name": "bpm", "label": "Tempo (BPM, internal)", "type": "number", "default": 100, "min": 20, "max": 300, "group": "Clock"},
      {"name": "notes", "label": "Drum note per lane, left to right", "type": "text", "default": "36 38 42 46 45 49", "group": "MIDI"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 10, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "rhythm",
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
