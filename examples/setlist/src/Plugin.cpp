#include "Setlist.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below, except "songs", written in its JSON tab):
    //   "id": "setlist"  (names the saved state),
    //   "songs": [{"name": "Opening", "bpm": 92, "program": 4,
    //     "notes": "Intro 8 bars\nVerse soft", "label": "OPEN"}, ...] up to
    //     20 ("label" is the key's, the name shortened otherwise; "program"
    //     is 0..127 as sent, none when left out); a demo list without it,
    //   "programChannel": 1, "midiPort": 0, "clockOut": true,
    //   "keys": {"start": [...], "prev", "next", "song1".."song20"}.
    setlist::Song readSong(const nlohmann::json &json)
    {
        setlist::Song song;
        song.name = json.value("name", std::string("Untitled"));
        song.label = json.value("label", std::string());
        song.bpm = std::clamp(json.value("bpm", song.bpm), 20.0f, 300.0f);
        const int program = json.value("program", -1);
        song.program = program >= 0 && program <= 127 ? program : -1;
        song.notes = json.value("notes", std::string());
        return song;
    }

    setlist::Config readConfig(const char *text)
    {
        setlist::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        config.programChannel = std::clamp(json.value("programChannel", config.programChannel), 1, 16);
        config.port = json.value("midiPort", config.port);
        config.clockOut = json.value("clockOut", config.clockOut);
        if (json.contains("songs") && json["songs"].is_array())
        {
            for (const auto &song : json["songs"])
            {
                if (song.is_object())
                {
                    config.songs.push_back(readSong(song));
                }
            }
        }
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new setlist::Setlist(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<setlist::Setlist *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<setlist::Setlist *>(self)->tick(dt);
    }

    void destroy(void *self)
    {
        delete static_cast<setlist::Setlist *>(self);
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
        return std::strcmp(type, "Setlist") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"Setlist", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Setlist",
  "description": "A setlist for live shows: one key per song recalls its program change and tempo and shows its notes or lyrics.",
  "category": "show",
  "controls": [{
    "type": "Setlist",
    "name": "Setlist",
    "description": "Song key: program change and tempo. START: one bar count-in, then MIDI Start; again to stop. Knobs on the top row: scroll the notes, nudge the tempo, text size. Songs are written in the JSON tab.",
    "footprint": {"page": true},
    "keys": [
      {"role": "start", "label": "START / STOP", "size": 2},
      {"role": "prev", "label": "PREV SONG", "size": 1},
      {"role": "next", "label": "NEXT SONG", "size": 1},
      {"role": "song1", "label": "SONG 1", "size": 1},
      {"role": "song2", "label": "SONG 2", "size": 1},
      {"role": "song3", "label": "SONG 3", "size": 1},
      {"role": "song4", "label": "SONG 4", "size": 1},
      {"role": "song5", "label": "SONG 5", "size": 1},
      {"role": "song6", "label": "SONG 6", "size": 1},
      {"role": "song7", "label": "SONG 7", "size": 1},
      {"role": "song8", "label": "SONG 8", "size": 1},
      {"role": "song9", "label": "SONG 9", "size": 1},
      {"role": "song10", "label": "SONG 10", "size": 1},
      {"role": "song11", "label": "SONG 11", "size": 1},
      {"role": "song12", "label": "SONG 12", "size": 1},
      {"role": "song13", "label": "SONG 13", "size": 1},
      {"role": "song14", "label": "SONG 14", "size": 1},
      {"role": "song15", "label": "SONG 15", "size": 1},
      {"role": "song16", "label": "SONG 16", "size": 1},
      {"role": "song17", "label": "SONG 17", "size": 1},
      {"role": "song18", "label": "SONG 18", "size": 1},
      {"role": "song19", "label": "SONG 19", "size": 1},
      {"role": "song20", "label": "SONG 20", "size": 1}
    ],
    "fields": [
      {"name": "programChannel", "label": "Program change channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "clockOut", "label": "Send MIDI clock, Start and Stop", "type": "toggle", "default": true, "group": "MIDI"},
      {"name": "id", "label": "Saved state name", "type": "text", "default": "setlist", "group": "Setlist"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "setlist",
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
