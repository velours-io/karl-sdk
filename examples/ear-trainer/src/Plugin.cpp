#include "EarTrainer.h"

#include <karl/sdk.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace
{
    // controls.json, all optional (the configurator writes them from the
    // manifest below):
    //   "id": "ear-trainer"  (names the saved stats and settings),
    //   "mode": "intervals" | "chords" | "degrees"  (MODE cycles),
    //   "direction": "up" | "down" | "harmonic"  (DIRECTION cycles; the last
    //     mode and direction used are saved and win over these),
    //   "velocity": 100, "midiPort": 0, "midiChannel": 1,
    //   "keys": {"answer1" .. "answer12", "again", "next", "mode",
    //   "direction", "check"}.
    eartrainer::Config readConfig(const char *text)
    {
        eartrainer::Config config;
        const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
        if (!json.is_object())
        {
            return config;
        }
        config.id = json.value("id", config.id);
        const std::string mode = json.value("mode", std::string("intervals"));
        config.mode = mode == "chords"    ? eartrainer::Mode::CHORDS
                      : mode == "degrees" ? eartrainer::Mode::DEGREES
                                          : eartrainer::Mode::INTERVALS;
        const std::string direction = json.value("direction", std::string("up"));
        config.direction = direction == "down"       ? eartrainer::Direction::DOWN
                           : direction == "harmonic" ? eartrainer::Direction::HARMONIC
                                                     : eartrainer::Direction::UP;
        config.velocity = std::clamp(json.value("velocity", config.velocity), 1, 127);
        config.port = json.value("midiPort", config.port);
        config.channel = std::clamp(json.value("midiChannel", config.channel), 1, 16);
        return config;
    }

    void *create(const karl::sdk::Host *host, osg::Group *root, const char *config)
    {
        return new eartrainer::EarTrainer(host, root, readConfig(config));
    }

    void frame(void *self, const karl::sdk::Input *input, float dt)
    {
        static_cast<eartrainer::EarTrainer *>(self)->frame(*input, dt);
    }

    void tick(void *self, float dt)
    {
        static_cast<eartrainer::EarTrainer *>(self)->tick(dt);
    }

    void destroy(void *self)
    {
        delete static_cast<eartrainer::EarTrainer *>(self);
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
        return std::strcmp(type, "EarTrainer") == 0 ? &SURFACE : nullptr;
    }

    const char *const TYPES[] = {"EarTrainer", nullptr};

    const char *const MANIFEST = R"json({
  "label": "Ear Trainer",
  "description": "Plays an interval, a chord or a degree of a major key over MIDI, and you name it. Keeps your score and how often you get each answer right.",
  "category": "midi",
  "controls": [{
    "type": "EarTrainer",
    "name": "Ear Trainer",
    "description": "NEXT plays a question. Answer with the top keys, or point the DIAL knob at an answer and press CHECK. Knobs: DIFFICULTY, SPEED, ROOT. ALT + MODE clears the stats of the mode.",
    "footprint": {"page": true},
    "keys": [
      {"role": "answer1", "label": "ANSWER 1", "size": 1},
      {"role": "answer2", "label": "ANSWER 2", "size": 1},
      {"role": "answer3", "label": "ANSWER 3", "size": 1},
      {"role": "answer4", "label": "ANSWER 4", "size": 1},
      {"role": "answer5", "label": "ANSWER 5", "size": 1},
      {"role": "answer6", "label": "ANSWER 6", "size": 1},
      {"role": "answer7", "label": "ANSWER 7", "size": 1},
      {"role": "answer8", "label": "ANSWER 8", "size": 1},
      {"role": "answer9", "label": "ANSWER 9", "size": 1},
      {"role": "answer10", "label": "ANSWER 10", "size": 1},
      {"role": "answer11", "label": "ANSWER 11", "size": 1},
      {"role": "answer12", "label": "ANSWER 12", "size": 1},
      {"role": "again", "label": "PLAY AGAIN", "size": 1},
      {"role": "next", "label": "NEXT", "size": 1},
      {"role": "mode", "label": "MODE", "size": 1},
      {"role": "direction", "label": "DIRECTION", "size": 1},
      {"role": "check", "label": "CHECK (DIAL)", "size": 1}
    ],
    "fields": [
      {"name": "mode", "label": "Starting mode", "type": "select", "options": ["intervals", "chords", "degrees"], "default": "intervals", "group": "Training"},
      {"name": "direction", "label": "Starting direction", "type": "select", "options": ["up", "down", "harmonic"], "default": "up", "group": "Training"},
      {"name": "velocity", "label": "Velocity", "type": "number", "default": 100, "min": 1, "max": 127, "group": "MIDI"},
      {"name": "midiPort", "label": "Port", "type": "number", "default": 0, "min": 0, "max": 1, "group": "MIDI"},
      {"name": "midiChannel", "label": "Channel (1-16)", "type": "number", "default": 1, "min": 1, "max": 16, "group": "MIDI"}
    ]
  }]
})json";

    const karl::sdk::Plugin PLUGIN{
        sizeof(karl::sdk::Plugin),
        KARL_SDK_ABI,
        "ear-trainer",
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
