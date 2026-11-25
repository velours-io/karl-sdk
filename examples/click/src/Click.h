#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace click
{
    // What drives the time: KARL's own tempo, a MIDI clock (incoming, or
    // KARL's Clock control), or Live's transport.
    enum class Sync
    {
        INTERNAL,
        MIDI,
        LIVE,
    };

    // Small marks between the beats, display only.
    enum class Subdivision
    {
        NONE,
        EIGHTHS,
        SIXTEENTHS,
        TRIPLETS,
    };

    struct Section
    {
        std::string name;
        int bars;
    };

    struct Config
    {
        // Names the saved state, so two Clicks keep their own.
        std::string id = "click";
        Sync sync = Sync::INTERNAL;
        float bpm = 120;
        int beats = 4;
        // The song, in order. After the last one it starts over.
        std::vector<Section> sections;
        // A note on each beat, for an audible click.
        bool clickOut = false;
        int clickNote = 37;
        int accentNote = 36;
        int port = 0;
        int channel = 10;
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

    // A knob that edits one setting, turned into steps.
    struct Knob
    {
        int encoder = -1;
        float x = 0, y = 0;
        // Radians, as last read. NAN until the first reading.
        float angle = NAN;
        // Turn gathered toward the next step, so jitter cancels out.
        float gathered = 0;
        // Seconds the readout stays lit after a turn.
        float touched = 0;
        osg::ref_ptr<osgText::Text> readout;
        std::string shownReadout;
    };

    struct Key
    {
        const char *role;
        const char *label;
        // The BUTTON_TOP slot used when "keys" does not name one.
        int fallbackSlot;
        int span;
        int key = -1;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
    };

    // Where things go, from the knob centres: the lanes between knob rows
    // and columns are the only places big shapes can be seen.
    struct Layout
    {
        float colX[6];
        float rowY[4];
        // Between columns: lane 0 left of the first, lane 6 right of the last.
        float laneX[7];
        // Between rows: band 0 under the top row.
        float bandY[3];
        // Above the top row, and under the bottom row.
        float topY;
        float bottomY;
        // The left side, where the texts and the beat cells go.
        float leftX;
        float rightX;
    };

    /**
     * A metronome to read from a drum stool. The beat of the bar fills the
     * right of the screen as a seven segment digit drawn in the lanes between
     * the knobs. On the left: the section of the song, a row of beat cells
     * with optional subdivision marks, and how many bars are left before the
     * next section. The whole screen pulses on each beat, in the section's
     * colour.
     *
     * Knobs on the top row: TEMPO, BEATS, SUBDIVISION, FLASH. Keys: START
     * (ALT + START: the sync), TAP, RESET (first section), PREV, NEXT.
     */
    class Click
    {
    public:
        Click(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Click();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);
        void clock(int tick);
        void event(const std::string &name, const std::string &json);

    private:
        Layout measureLayout() const;
        void buildTexts();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input, float dt);
        void edit(int knob, int steps);
        void pressStart();
        void cycleSync();
        void tap();
        void jumpSection(int by);
        bool isRunning() const;
        float tempo() const;
        void advance(float dt);
        void onBeat();
        void onBar();
        // The count at beat `index` from the start (-1 = before the first),
        // counting bars from the start section.
        void setPosition(long long index);
        void rewind(double beats);
        void playClick(bool accent);
        void clickOff();
        const Section *section(int index) const;
        int barsLeft() const;
        osg::Vec4 sectionColor(int index) const;
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        void draw();
        void drawDigit(float x0, float x1, int digit, const osg::Vec4 &lit, const osg::Vec4 &ghost);
        void drawSegment(const osg::Vec3 &from, const osg::Vec3 &to, const osg::Vec4 &color);
        void drawRect(float x0, float y0, float x1, float y1, const osg::Vec4 &color);
        void refreshTexts();
        void refreshKeys();
        void setText(osgText::Text *text, const std::string &value, std::string &shown);
        void fitText(osgText::Text *text, float size, float width);
        void setKeyColor(Key &key, karl::sdk::Rgb color);
        void setKeyLabel(Key &key, const std::string &label);

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        Layout _layout{};
        bool _ready = false;

        Sync _sync;
        int _beatsPerBar;
        Subdivision _subdivision = Subdivision::NONE;
        int _flash = 60; // percent

        // INTERNAL and MIDI: START. In LIVE, Live's own transport decides.
        bool _enabled = false;
        // Song position in beats (quarter notes), and where the last beat
        // was counted from.
        double _beats = 0;
        double _checked = 0;

        // The count. _beat is 0 based within the bar; before the first beat
        // the bar is -1.
        int _beat = 0;
        int _bar = -1;
        int _section = 0;
        int _barInSection = -1;
        // Where a start counts from: the first section, or the one PREV and
        // NEXT picked while stopped.
        int _startSection = 0;

        // 1 on a beat, fading.
        float _pulse = 0;
        bool _accent = false;

        // MIDI clock: running between a Start (or the first tick) and a Stop,
        // or half a second of silence.
        bool _clockRunning = false;
        double _tickBeats = 0;
        int _lastClockTick = 0;
        float _sinceClockTick = 0;
        float _clockTickSeconds = 60.0f / 120.0f / 24.0f;
        // Live, from "live:transport".
        bool _liveConnected = false;
        bool _livePlaying = false;
        float _liveTempo = 120;

        std::vector<double> _taps;
        float _tapFlash = 0;

        int _sounding = -1;
        float _gateLeft = 0;

        bool _dirty = false;
        float _saveIn = 0;

        std::vector<Knob> _knobs;
        std::vector<Key> _keys;

        Mesh _shapes;
        osg::ref_ptr<osgText::Text> _sectionName;
        osg::ref_ptr<osgText::Text> _barsLeft;
        osg::ref_ptr<osgText::Text> _next;
        osg::ref_ptr<osgText::Text> _barCount;
        osg::ref_ptr<osgText::Text> _tempo;
        osg::ref_ptr<osgText::Text> _syncName;
        std::string _shownSectionName, _shownBarsLeft, _shownNext, _shownBarCount, _shownTempo, _shownSync;
    };
}
