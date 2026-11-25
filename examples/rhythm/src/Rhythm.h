#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <array>
#include <chrono>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace rhythm
{
    constexpr int LANES = 6;

    // What drives the time: KARL's own tempo, a MIDI clock (incoming, or
    // KARL's Clock control), or Live's transport.
    enum class Sync
    {
        INTERNAL,
        MIDI,
        LIVE,
    };

    struct Config
    {
        // Names the saved settings and best results.
        std::string id = "rhythm";
        Sync sync = Sync::INTERNAL;
        float bpm = 100;
        // The drum note of each lane, left to right.
        std::array<int, LANES> notes = {36, 38, 42, 46, 45, 49};
        int port = 0;
        int channel = 10;
    };

    enum class Phase
    {
        IDLE,
        // START pressed, waiting for the MIDI clock or Live to run.
        WAITING,
        PLAYING,
        RESULTS,
    };

    enum class Judgement
    {
        NONE,
        PERFECT,
        GOOD,
        MISS,
    };

    struct Note
    {
        int lane;
        // When it should be hit, in song beats.
        double beat;
        Judgement judged = Judgement::NONE;
        // A missed note fades out as it falls on, 1..0.
        float fade = 1;
    };

    // A column: its bottom knob is the target, flicked to hit.
    struct Lane
    {
        int encoder = -1;
        float x = 0, y = 0;
        // The knobs above, which the notes pass under.
        std::vector<float> knobsAbove;
        osg::Vec4 color;

        float knob = NAN;
        // The last turns of the knob, (seconds, radians), for the flick.
        std::vector<std::pair<float, float>> recent;
        // A flick re-arms once the knob slows down.
        bool armed = true;

        float flash = 0;
        float burst = 0;
        // A flick with no note to hit: a faint pulse.
        float stray = 0;
        int sounding = -1;
        float gateLeft = 0;

        osg::ref_ptr<osgText::Text> judgement;
        float judgementAge = 1;
        std::string shownJudgement;

        int key = -1;
        uint32_t shownColor = 0xffffffff;
    };

    struct PressKey
    {
        const char *role;
        // The BUTTON_TOP slot used when "keys" does not name one.
        int fallbackSlot;
        int key = -1;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
    };

    // A caption over a value, in a gap between four knobs.
    struct Slot
    {
        osg::ref_ptr<osgText::Text> caption;
        osg::ref_ptr<osgText::Text> value;
        std::string shownCaption;
        std::string shownValue;
        float shownSize = 0;
    };

    struct Best
    {
        int score = 0;
        float accuracy = 0;
        int maxCombo = 0;
    };

    struct Mesh
    {
        osg::ref_ptr<osg::Geometry> geometry;
        osg::ref_ptr<osg::Vec3Array> vertices;
        osg::ref_ptr<osg::Vec4Array> colors;

        void create(GLenum mode);
        void clear();
        void add(const osg::Vec3 &vertex, const osg::Vec4 &color);
        void commit();
    };

    /**
     * A rhythm trainer over the whole page. Each knob column is a lane, and
     * a ring around its bottom knob the target. Notes of a drum pattern fall
     * down the lanes, in time with the clock, and reach the top of the ring
     * on their beat: flick the knob then to hit it. A hit plays the lane's
     * drum note, so the pattern is heard as played.
     *
     * A round is 16 bars, its pattern looping and filling in every 4 bars.
     *
     * Keys: START (ALT: the sync), PATTERN (ALT: back), SPEED (how long a
     * note falls), RESET (a fresh round; ALT: forget the pattern's best),
     * and one key per lane as another way to hit. ALT + turn: the tempo,
     * with the internal clock.
     */
    class Rhythm
    {
    public:
        Rhythm(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Rhythm();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);
        void clock(int tick);
        void event(const std::string &name, const std::string &json);

    private:
        void buildTexts();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input);
        void hit(int lane, int velocity);
        void judge(Note &note, Judgement judgement, float offsetMs);
        void pressStart();
        void cycleSync();
        void schedule();
        void beginRound();
        void finishRound();
        void stopRound();
        bool clockRunning() const;
        float tempo() const;
        float fallSeconds() const;
        // The song position now, between two ticks.
        double beatsNow() const;
        void advance(float dt);
        void judgeLate();
        void playDrum(Lane &lane, int velocity);
        void noteOff(Lane &lane);
        void noteOffAll();
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        float accuracy() const;
        void draw();
        void refreshTexts();
        void refreshKeys();
        void setSlot(Slot &slot, const std::string &caption, const std::string &value, float size);
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);
        void setKeyLabel(PressKey &press, const std::string &label);

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;

        std::array<Lane, LANES> _lanes;
        // Every knob, for ALT + turn, in radians as last read.
        std::array<float, karl::sdk::ENCODERS> _knobs;
        float _gathered = 0;
        // Seconds of frames, for the flicks.
        float _now = 0;
        bool _alt = false;

        int _pattern = 0;
        int _speed = 1;
        Phase _phase = Phase::IDLE;
        std::vector<Note> _notes;
        // The beat the round's first bar starts on.
        double _roundStart = 0;

        int _score = 0;
        int _combo = 0;
        int _maxCombo = 0;
        int _perfect = 0;
        int _good = 0;
        int _miss = 0;
        // Of the hits, for the average timing on the results.
        float _offsetSum = 0;
        bool _newBest = false;
        std::map<std::string, Best> _best;

        Sync _sync;
        float _bpm;
        // The internal clock: beats = shared seconds * bpm / 60 + this, which
        // keeps the position when the tempo changes.
        double _beatOffset = 0;
        double _beats = 0;
        std::chrono::steady_clock::time_point _advancedAt;
        float _beatFlash = 0;

        bool _clockRunning = false;
        double _tickBeats = 0;
        int _lastClockTick = 0;
        float _sinceClockTick = 0;
        float _clockTickSeconds = 60.0f / 120.0f / 24.0f;
        bool _liveConnected = false;
        bool _livePlaying = false;
        float _liveTempo = 120;

        bool _dirty = false;
        float _saveIn = 0;

        PressKey _start{"start", 0};
        PressKey _patternKey{"pattern", 2};
        PressKey _speedKey{"speed", 3};
        PressKey _reset{"reset", 4};

        Mesh _back;
        Mesh _lines;
        Mesh _bodies;
        // Two bands of five gaps: the upper band first, left to right.
        std::array<Slot, 10> _slots;
        float _targetY = 0;
    };
}
