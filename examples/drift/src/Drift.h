#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <array>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace drift
{
    constexpr int MAX_LENGTH = 16;

    // What drives the steps: KARL's own tempo, a MIDI clock (incoming, or
    // KARL's Clock control), or Live's transport.
    enum class Sync
    {
        INTERNAL,
        MIDI,
        LIVE,
    };

    struct Config
    {
        // Names the saved state, so two Drifts keep their own.
        std::string id = "drift";
        Sync sync = Sync::INTERNAL;
        float bpm = 120;
        // Scale name, see SCALES in Drift.cpp, and the lowest note.
        std::string scale = "minor-pentatonic";
        int root = 48;
        int velocity = 100;
        int port = 0;
        int channel = 1;
    };

    // What a turn changes. GATE is the RATE knob with ALT.
    enum class Param
    {
        CHANCE,
        LENGTH,
        RANGE,
        RATE,
        GATE,
    };

    // A knob read through its absolute angle, in radians.
    struct Dial
    {
        int encoder = -1;
        float x = 0, y = 0;
        // As last read. NAN until the first reading.
        float knob = NAN;
        // Turn not yet spent on a step, so jitter cancels out.
        float gathered = 0;
        osg::ref_ptr<osgText::Text> readout;
        std::string shownReadout;
    };

    // A key pressed once.
    struct PressKey
    {
        const char *role;
        // The BUTTON_TOP slot used when "keys" does not name one.
        int fallbackSlot;
        int key = -1;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
    };

    // A few vertices rebuilt every frame: one geometry, one primitive.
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
     * A looping melody that slowly mutates, after the shift register
     * sequencers of modular synths. A loop of LENGTH bits goes round, one bit
     * a step. The bit coming back round flips with a chance: at 0 the loop
     * repeats forever, at the top every bit is a coin toss. The last eight
     * bits make a number, and the number a note of the scale within RANGE
     * octaves above the root.
     *
     * Knobs, top left to bottom right: CHANCE, LENGTH, RANGE, RATE (ALT:
     * gate length). Keys: PLAY (ALT: the sync), WRITE 1 and WRITE 0 (the bit
     * coming round next, every one while held), RANDOM (a new loop).
     */
    class Drift
    {
    public:
        Drift(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Drift();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);
        void clock(int tick);
        void event(const std::string &name, const std::string &json);

    private:
        enum DialRole
        {
            CHANCE,
            LENGTH,
            RANGE,
            RATE,
            DIALS,
        };

        void buildPanel();
        void buildTexts();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input);
        void edit(Param param, int steps);
        void randomize();
        void pressPlay();
        void cycleSync();
        bool isRunning() const;
        float tempo() const;
        double stepsPerBeat() const;
        long long stepAt(double beats) const;
        void advance(float dt);
        void rewind(double beats);
        // One step of the loop: the bit coming round, maybe flipped, and its
        // note.
        void step();
        int noteNow() const;
        void noteOff();
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        void draw();
        void drawRing(const Dial &dial, float progress, const osg::Vec4 &color);
        void refreshTexts();
        void refreshKeys();
        void setText(osgText::Text &text, std::string &shown, const std::string &value);
        void setKeyLabel(PressKey &press, const std::string &label);
        void setKeyColor(PressKey &press, karl::sdk::Rgb color);

        const karl::sdk::Host *_host;
        Config _config;
        const std::vector<int> *_scale;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;
        std::mt19937 _random;

        std::array<Dial, DIALS> _dials;
        // The middle of the four knobs, where the loop is drawn.
        osg::Vec3 _center;

        // The loop: bit i is step i, the playhead the step that last played.
        uint16_t _bits = 0;
        int _length = 8;
        int _playhead = 0;
        int _chance = 10; // percent
        int _range = 2;   // octaves
        int _rate = 2;    // index into RATES
        int _gate = 50;   // percent of a step
        // WRITE 1 / WRITE 0 pressed: the value for the next bit coming
        // round, -1 for none.
        int _pendingWrite = -1;
        std::array<float, MAX_LENGTH> _flash{};
        float _stepFlash = 0;
        float _randomFlash = 0;

        // The last notes, oldest first, for the trail.
        std::vector<int> _trail;
        int _sounding = -1;
        float _gateLeft = 0;

        Sync _sync;
        // PLAY in INTERNAL and MIDI. In LIVE, Live's own transport decides.
        bool _enabled = false;
        // Song position in beats, and the step it last played.
        double _beats = 0;
        long long _lastStep = 0;
        float _beatFlash = 0;

        // MIDI clock: running between a Start (or the first tick) and a Stop,
        // or half a second of silence. Between ticks the position is
        // interpolated.
        bool _clockRunning = false;
        double _tickBeats = 0;
        int _lastClockTick = 0;
        float _sinceClockTick = 0;
        float _clockTickSeconds = 60.0f / 120.0f / 24.0f;
        // Live, from "live:transport".
        bool _liveConnected = false;
        bool _livePlaying = false;
        float _liveTempo = 120;

        bool _dirty = false;
        float _saveIn = 0;

        PressKey _play{"play", 0};
        PressKey _one{"one", 2};
        PressKey _zero{"zero", 3};
        PressKey _randomKey{"random", 4};
        bool _alt = false;

        Mesh _lines;
        Mesh _bodies;
        osg::ref_ptr<osgText::Text> _title;
        osg::ref_ptr<osgText::Text> _status;
        osg::ref_ptr<osgText::Text> _note;
        std::string _shownStatus;
        std::string _shownNote;
    };
}
