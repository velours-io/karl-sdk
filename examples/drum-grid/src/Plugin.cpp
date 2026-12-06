#include "DrumGrid.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <sstream>

namespace
{
    // "KICK SNARE CLAP" or ["KICK", "SNARE", "CLAP"]: words split on spaces
    // and commas, or the array's strings.
    std::vector<std::string> words(const nlohmann::json &value)
    {
        std::vector<std::string> result;
        if (value.is_array())
        {
            for (const auto &item : value)
            {
                result.push_back(item.is_string() ? item.get<std::string>() : item.dump());
            }
            return result;
        }
        if (!value.is_string())
        {
            return result;
        }
        std::string text = value.get<std::string>();
        std::replace(text.begin(), text.end(), ',', ' ');
        std::istringstream stream(text);
        for (std::string word; stream >> word;)
        {
            result.push_back(word);
        }
        return result;
    }

    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "drum-grid"  (names the saved pattern),
    //   "sync": "internal" | "midi" | "live"  (ALT + PLAY cycles; the last one
    //     used is saved and wins over this),
    //   "bpm": 120 (the TEMPO knob's last value is saved and wins),
    //   "swing": 10 (percent, 0..75; the SWING knob's saved value wins),
    //   "midiPort": 0, "midiChannel": 10,
    //   "trackNames": "KICK SNARE CLAP CH OH TOM RIM PERC",
    //   "trackNotes": "36 38 39 42 46 45 37 56" (saved notes win).
    //   "trackChannels": "10 11 11" (per track, missing ones take midiChannel).
    //   "trackPatterns": "x...x... ..x...x." (per track, used when nothing is
    //     saved; x on, X accent, . off, | groups bars). "names"
    //     and "notes" as arrays of strings also do, by hand: the controls
    //     schema already has "names" as an array, for Snapshots.
    //   "keys": {"play", "toggle", "clear", "metro", "track1".."track8", "mute1".."mute8"}.
    drumgrid::Config readConfig(const char *text)
    {
        drumgrid::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        const std::string sync = json.value("sync", std::string("internal"));
        config.sync = sync == "midi" ? drumgrid::Sync::MIDI : sync == "live" ? drumgrid::Sync::LIVE : drumgrid::Sync::INTERNAL;
        config.bpm = std::clamp(json.value("bpm", config.bpm), 20.0f, 300.0f);
        config.swing = std::clamp(json.value("swing", config.swing), 0, 75);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        const char *namesKey = json.contains("trackNames") ? "trackNames" : "names";
        if (json.contains(namesKey))
        {
            const std::vector<std::string> names = words(json[namesKey]);
            for (size_t t = 0; t < names.size() && t < drumgrid::TRACKS; t++)
            {
                config.names[t] = names[t];
            }
        }
        const char *notesKey = json.contains("trackNotes") ? "trackNotes" : "notes";
        if (json.contains(notesKey))
        {
            const std::vector<std::string> notes = words(json[notesKey]);
            for (size_t t = 0; t < notes.size() && t < drumgrid::TRACKS; t++)
            {
                try
                {
                    config.notes[t] = std::clamp(std::stoi(notes[t]), 0, 127);
                }
                catch (const std::exception &)
                {
                }
            }
        }
        if (json.contains("trackChannels"))
        {
            const std::vector<std::string> channels = words(json["trackChannels"]);
            for (size_t t = 0; t < channels.size() && t < drumgrid::TRACKS; t++)
            {
                try
                {
                    config.channels[t] = std::clamp(std::stoi(channels[t]), 1, 16);
                }
                catch (const std::exception &)
                {
                }
            }
        }
        if (json.contains("trackPatterns"))
        {
            const std::vector<std::string> patterns = words(json["trackPatterns"]);
            for (size_t t = 0; t < patterns.size() && t < drumgrid::TRACKS; t++)
            {
                config.patterns[t] = patterns[t];
            }
        }
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new drumgrid::DrumGrid(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<drumgrid::DrumGrid *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<drumgrid::DrumGrid *>(self)->tick(dt);
    }

    void clock(void *self, int tick)
    {
        static_cast<drumgrid::DrumGrid *>(self)->clock(tick);
    }

    void event(void *self, const char *name, const char *json)
    {
        static_cast<drumgrid::DrumGrid *>(self)->event(name, json ? json : "");
    }

    void destroy(void *self)
    {
        delete static_cast<drumgrid::DrumGrid *>(self);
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
        return std::strcmp(type, "DrumGrid") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"DrumGrid", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Drum Grid",
  "description": "A drum step sequencer over the whole page: 8 tracks of up to 32 steps with velocity, probability and ratchets.",
  "category": "midi",
  "controls": [{
    "type": "DrumGrid",
    "name": "Drum Grid",
    "description": "Top knobs: STEP, TRACK, VELOCITY, PROBABILITY, RATCHET, NUDGE at the cursor. Second row: NOTE, LENGTH, SWING, TEMPO, VOLUME, SHIFT. Left keys select a track, right keys mute it (ALT: solo).",
    "footprint": {"page": true},
    "keys": [
      {"role": "play", "label": "PLAY / STOP", "size": 2},
      {"role": "toggle", "label": "STEP ON / OFF", "size": 2},
      {"role": "clear", "label": "CLEAR TRACK", "size": 1},
      {"role": "metro", "label": "BAR COUNTER", "size": 1},
      {"role": "track1", "label": "TRACK 1", "size": 1},
      {"role": "track2", "label": "TRACK 2", "size": 1},
      {"role": "track3", "label": "TRACK 3", "size": 1},
      {"role": "track4", "label": "TRACK 4", "size": 1},
      {"role": "track5", "label": "TRACK 5", "size": 1},
      {"role": "track6", "label": "TRACK 6", "size": 1},
      {"role": "track7", "label": "TRACK 7", "size": 1},
      {"role": "track8", "label": "TRACK 8", "size": 1},
      {"role": "mute1", "label": "MUTE 1", "size": 1},
      {"role": "mute2", "label": "MUTE 2", "size": 1},
      {"role": "mute3", "label": "MUTE 3", "size": 1},
      {"role": "mute4", "label": "MUTE 4", "size": 1},
      {"role": "mute5", "label": "MUTE 5", "size": 1},
      {"role": "mute6", "label": "MUTE 6", "size": 1},
      {"role": "mute7", "label": "MUTE 7", "size": 1},
      {"role": "mute8", "label": "MUTE 8", "size": 1}
    ],
    "fields": [
      {"name": "sync", "label": "Sync", "type": "select", "options": ["internal", "midi", "live"], "default": "internal", "group": "Clock"},
      {"name": "bpm", "label": "Tempo (BPM, internal)", "type": "number", "default": 120, "min": 20, "max": 300, "group": "Clock"},
      {"name": "swing", "label": "Swing (%)", "type": "number", "default": 10, "min": 0, "max": 75, "group": "Clock"},
      {"name": "trackNames", "label": "Track names", "type": "text", "default": "KICK SNARE CLAP CH OH TOM RIM PERC", "group": "Tracks"},
      {"name": "trackNotes", "label": "Track notes", "type": "text", "default": "36 38 39 42 46 45 37 56", "group": "Tracks"},
      {"name": "trackChannels", "label": "Track channels (empty = Channel)", "type": "text", "default": "", "group": "Tracks"},
      {"name": "trackPatterns", "label": "Track patterns (x on, X accent, . off)", "type": "text", "default": "", "group": "Tracks"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 10, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "drum-grid",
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
