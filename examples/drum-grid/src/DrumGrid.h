#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace drumgrid
{
    constexpr int TRACKS = 8;
    constexpr int STEPS = 32;

    enum class Sync
    {
        INTERNAL,
        MIDI,
        LIVE,
    };

    struct Config
    {
        // Names the saved pattern.
        std::string id = "drum-grid";
        Sync sync = Sync::INTERNAL;
        float bpm = 120;
        // Percent, see MAX_SWING.
        int swing = 10;
        int port = 0;
        int channel = 10;
        // Per track, 0 = channel above. Lets one grid play several Live tracks.
        std::array<int, TRACKS> channels{};
        // Per track, "x...x..." (x on, X accent, . off, | ignored): replaces
        // the default groove when nothing is saved. Its length is the track's.
        std::array<std::string, TRACKS> patterns;
        std::array<std::string, TRACKS> names{"KICK", "SNARE", "CLAP", "CH", "OH", "TOM", "RIM", "PERC"};
        // General MIDI drums.
        std::array<int, TRACKS> notes{36, 38, 39, 42, 46, 45, 37, 56};
    };

    struct Step
    {
        bool on = false;
        int velocity = 100;
        // Percent chance it plays, rolled each pass.
        int probability = 100;
        // Hits in the step, 1..4.
        int ratchet = 1;
        // Micro-timing, in percent of a 16th, -50..50.
        int nudge = 0;
    };

    struct Track
    {
        std::string name;
        osg::Vec4 color;
        int note = 36;
        int channel = 10;
        // Steps before it loops, 1..STEPS: tracks of different lengths drift
        // against each other.
        int length = STEPS;
        // Scales every velocity, percent.
        int volume = 100;
        bool muted = false;
        bool soloed = false;
        std::array<Step, STEPS> steps;

        float flash = 0;
        int flashStep = -1;
        int sounding = -1;
        float gateLeft = 0;

        int selectKey = -1;
        int muteKey = -1;
        std::string shownMuteLabel;
        uint32_t shownSelectColor = 0xffffffff;
        uint32_t shownMuteColor = 0xffffffff;
        osg::ref_ptr<osgText::Text> nameText;
    };

    // What each claimed knob edits. Row 0 the cursor's step, row 1 its track
    // and the clock.
    enum class Param
    {
        STEP,
        TRACK,
        VELOCITY,
        PROBABILITY,
        RATCHET,
        NUDGE,
        NOTE,
        LENGTH,
        SWING,
        TEMPO,
        VOLUME,
        SHIFT,
    };

    struct Knob
    {
        Param param;
        int encoder = -1;
        float x = 0, y = 0;
        // Radians, as last read. NAN until the first reading.
        float angle = NAN;
        float gathered = 0;
        // Seconds the readout stays lit after a turn.
        float lit = 0;
        osg::ref_ptr<osgText::Text> readout;
        std::string shown;
    };

    // A key pressed once.
    struct PressKey
    {
        const char *role;
        int fallbackSlot; // on BUTTON_TOP
        int span;
        int key = -1;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
    };

    struct Mesh
    {
        osg::ref_ptr<osg::Geometry> geometry;
        osg::ref_ptr<osg::Vec3Array> vertices;
        osg::ref_ptr<osg::Vec4Array> colors;

        void create(GLenum mode);
        void clear();
        void add(const osg::Vec3 &vertex, const osg::Vec4 &color);
        void quad(float x0, float y0, float x1, float y1, const osg::Vec4 &color);
        void commit();
    };

    /**
     * A drum step sequencer over the whole page: 8 tracks of up to 32 steps,
     * one row each, lined up with the side keys. Each step has a velocity
     * (brightness), a probability (how full the cell is), ratchets (dots)
     * and a nudge. A cursor picks the step the top row of knobs edits.
     *
     * Knobs, row 0: STEP, TRACK, VELOCITY, PROBABILITY, RATCHET, NUDGE.
     * Row 1: NOTE, LENGTH (of the track), SWING, TEMPO, VOLUME, SHIFT
     * (rotates the track). Keys: PLAY (ALT: the sync), ON/OFF at the cursor,
     * CLEAR (ALT: all), METRO (the bar counter), a select key per track on
     * the left, a mute key per track on the right (ALT: solo).
     */
    class DrumGrid
    {
    public:
        DrumGrid(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~DrumGrid();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);
        void clock(int tick);
        void event(const std::string &name, const std::string &json);

    private:
        void layout();
        void defaultGroove();
        // The config's patterns, false when it gives none.
        bool configGroove();
        void buildScene();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input, float dt);
        void edit(Param param, int steps);
        void editStep(Param param, int steps);
        void toggleStep();
        void clearTrack(Track &track);
        void selectTrack(int track);
        bool audible(const Track &track) const;
        std::string readoutOf(Param param) const;
        void pressPlay();
        void cycleSync();
        bool isRunning() const;
        float tempo() const;
        void advance(float dt);
        void fire(double from, double to);
        bool rolled(int track, long long n, int probability) const;
        void play(Track &track, int velocity, float seconds);
        void preview(Track &track, int velocity);
        void noteOff(Track &track);
        void noteOffAll();
        void rewind(double beats);
        void markDirty();
        std::string storagePath() const;
        bool load();
        void save();
        float columnLeft(int step) const;
        float rowTop(int track) const;
        void draw();
        void refreshTexts();
        void refreshKeys(const karl::sdk::Input &input);
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);
        void setKeyLabel(int key, const std::string &label, std::string &shown);
        // The bar counter in the middle: beats 1 to 4, beat 1 in amber.
        void drawCounter();

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;

        std::array<Track, TRACKS> _tracks;
        std::vector<Knob> _knobs;
        int _cursorTrack = 0;
        int _cursorStep = 0;
        // Percent: odd 16ths wait this share of half a 16th.
        int _swing;
        float _bpm = 120;

        // The grid: rows one side key high, the knobs on every other line
        // between them.
        float _top = 0;
        float _rowHeight = 0;
        float _gridLeft = 0;
        float _cellWidth = 0;

        Sync _sync;
        bool _enabled = false;
        double _beats = 0;
        // Where the last hits were checked up to, in 16ths.
        double _checked = 0;
        // Mixed into the probability rolls, new on every start.
        uint64_t _seed = 0;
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

        PressKey _play{"play", 0, 2};
        PressKey _toggle{"toggle", 2, 2};
        PressKey _clear{"clear", 4, 1};
        PressKey _metro{"metro", 5, 1};
        bool _metronome = false;

        Mesh _cells;
        Mesh _lines;
        Mesh _counterMesh;
        osg::ref_ptr<osg::Group> _counter;
        osg::ref_ptr<osgText::Text> _beatText;
        int _shownBeat = -2;
    };
}
