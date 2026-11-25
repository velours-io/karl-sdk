#include "Click.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>

namespace
{
    // Something to count on the first start.
    const char *const DEMO_SECTIONS = "INTRO 4, VERSE 8, CHORUS 8, VERSE 8, CHORUS 8, BRIDGE 4, CHORUS 8, OUTRO 4";

    std::string upper(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c)
                       { return static_cast<char>(std::toupper(c)); });
        return text;
    }

    std::string trimmed(const std::string &text)
    {
        const size_t first = text.find_first_not_of(" \t");
        if (first == std::string::npos)
        {
            return "";
        }
        return text.substr(first, text.find_last_not_of(" \t") - first + 1);
    }

    // "INTRO 4, VERSE 8": a name and its bars, comma separated, as the
    // configurator's text field writes it.
    std::vector<click::Section> sectionsFromText(const std::string &text)
    {
        std::vector<click::Section> sections;
        std::stringstream list(text);
        std::string item;
        while (std::getline(list, item, ','))
        {
            item = trimmed(item);
            const size_t space = item.find_last_of(" \t");
            if (space == std::string::npos)
            {
                continue;
            }
            const std::string name = trimmed(item.substr(0, space));
            const int bars = std::atoi(item.c_str() + space + 1);
            if (!name.empty() && bars > 0)
            {
                sections.push_back({upper(name), std::min(bars, 999)});
            }
        }
        return sections;
    }

    // [{"name": "INTRO", "bars": 4}, ...], written by hand in controls.json.
    std::vector<click::Section> sectionsFromJson(const nlohmann::json &list)
    {
        std::vector<click::Section> sections;
        for (const auto &item : list)
        {
            if (!item.is_object())
            {
                continue;
            }
            const std::string name = item.value("name", std::string());
            const int bars = item.value("bars", 0);
            if (!name.empty() && bars > 0)
            {
                sections.push_back({upper(name), std::min(bars, 999)});
            }
        }
        return sections;
    }

    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "click"  (names the saved state),
    //   "sync": "internal" | "midi" | "live"  (ALT + START cycles; the last
    //     one used is saved and wins over this),
    //   "bpm": 120, "beats": 4  (the knobs' saved values win),
    //   "sections": "INTRO 4, VERSE 8, ..." or [{"name": "INTRO", "bars": 4}, ...],
    //   "clickOut": false, "clickNote": 37, "accentNote": 36,
    //   "midiPort": 0, "midiChannel": 10,
    //   "keys": {"start": [...], "tap", "reset", "prev", "next"}.
    click::Config readConfig(const char *text)
    {
        click::Config config;
        config.sections = sectionsFromText(DEMO_SECTIONS);
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        const std::string sync = json.value("sync", std::string("internal"));
        config.sync = sync == "midi" ? click::Sync::MIDI : sync == "live" ? click::Sync::LIVE : click::Sync::INTERNAL;
        config.bpm = std::clamp(json.value("bpm", config.bpm), 20.0f, 300.0f);
        config.beats = std::clamp(json.value("beats", config.beats), 1, 12);
        if (json.contains("sections"))
        {
            const auto &sections = json["sections"];
            config.sections = sections.is_array()    ? sectionsFromJson(sections)
                              : sections.is_string() ? sectionsFromText(sections.get<std::string>())
                                                     : std::vector<click::Section>{};
        }
        config.clickOut = json.value("clickOut", config.clickOut);
        config.clickNote = std::clamp(json.value("clickNote", config.clickNote), 0, 127);
        config.accentNote = std::clamp(json.value("accentNote", config.accentNote), 0, 127);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new click::Click(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<click::Click *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<click::Click *>(self)->tick(dt);
    }

    void clock(void *self, int tick)
    {
        static_cast<click::Click *>(self)->clock(tick);
    }

    void event(void *self, const char *name, const char *json)
    {
        static_cast<click::Click *>(self)->event(name, json ? json : "");
    }

    void destroy(void *self)
    {
        delete static_cast<click::Click *>(self);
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
        return std::strcmp(type, "Click") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Click", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Click",
  "description": "A big visual metronome for drummers: the beat of the bar across the screen, the song's sections counted down, a flash on every beat.",
  "category": "tools",
  "controls": [{
    "type": "Click",
    "name": "Click",
    "description": "Top row knobs: tempo, beats per bar, subdivision marks, flash strength. START, TAP tempo, RESET to the first section, PREV and NEXT section. ALT + START: the sync.",
    "footprint": {"page": true},
    "keys": [
      {"role": "start", "label": "START / STOP", "size": 2},
      {"role": "tap", "label": "TAP", "size": 1},
      {"role": "reset", "label": "RESET", "size": 1},
      {"role": "prev", "label": "PREV", "size": 1},
      {"role": "next", "label": "NEXT", "size": 1}
    ],
    "fields": [
      {"name": "sync", "label": "Sync", "type": "select", "options": ["internal", "midi", "live"], "default": "internal", "group": "Clock"},
      {"name": "bpm", "label": "Tempo (BPM, internal)", "type": "number", "default": 120, "min": 20, "max": 300, "group": "Clock"},
      {"name": "beats", "label": "Beats per bar", "type": "number", "default": 4, "min": 1, "max": 12, "group": "Clock"},
      {"name": "sections", "label": "Sections (name and bars, comma separated)", "type": "text", "default": "INTRO 4, VERSE 8, CHORUS 8, VERSE 8, CHORUS 8, BRIDGE 4, CHORUS 8, OUTRO 4", "group": "Song"},
      {"name": "clickOut", "label": "Send a note on each beat", "type": "toggle", "default": false, "group": "MIDI"},
      {"name": "clickNote", "label": "Beat note", "type": "number", "default": 37, "min": 0, "max": 127, "group": "MIDI"},
      {"name": "accentNote", "label": "Accent note (beat 1)", "type": "number", "default": 36, "min": 0, "max": 127, "group": "MIDI"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 10, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "click",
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
