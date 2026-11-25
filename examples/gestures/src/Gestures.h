#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace gestures
{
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
        // Names the saved loops, so two Gestures keep their own.
        std::string id = "gestures";
        Sync sync = Sync::INTERNAL;
        float bpm = 120;
        // Knob i sends CC ccBase + i.
        int ccBase = 20;
        int port = 0;
        int channel = 1;
    };

    enum class LaneState
    {
        EMPTY,
        // Written while touched, from the first touch until a whole loop has
        // gone by after the last one.
        RECORDING,
        LOOPED,
    };

    // A key pressed once.
    struct PressKey
    {
        const char *role;
        // The BUTTON_TOP slot used when "keys" does not name one.
        int fallbackSlot;
        int key = -1;
        std::string shownLabel = "";
        uint32_t shownColor = 0xffffffff;
    };

    // One knob: a CC and its loop.
    struct Lane
    {
        int encoder = -1;
        float x = 0, y = 0;
        int cc = 0;
        osg::Vec4 hue;

        // The knob, in radians, as last read. NAN until the first reading.
        float knob = NAN;
        // Turn gathered towards the next step, in radians.
        float gathered = 0;
        bool cleared = false;

        // The CC's value now: the knob's, or the loop's while it plays.
        int value = 0;
        // Last value sent, -1 before the first.
        int sent = -1;
        // Value at the last written slot, to draw a line to the next one.
        int written = 0;
        // Seconds since the knob last changed the value.
        float idle = 1e9f;
        // Changed the value this frame, for tick.
        bool moved = false;

        int length = 0; // index into LENGTHS
        LaneState state = LaneState::EMPTY;
        // One value per slot, SLOTS_PER_BEAT a beat, empty when EMPTY.
        std::vector<uint8_t> values;
        // Slots gone by since the last touch, while RECORDING.
        long long sinceTouch = 0;

        osg::ref_ptr<osgText::Text> label;
        std::string shownLabel;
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
     * A gesture looper. Each knob under the surface sends a CC. With REC
     * armed and the clock running, turning a knob records its motion into a
     * loop of 1, 2, 4 or 8 bars; a whole loop after the last touch the lane
     * plays back. Turning a looped lane with REC armed writes over what you
     * touch; without REC it takes over until you let go (half a second).
     *
     * Around each knob, its loop as a ring: one turn is the loop, the
     * distance from the knob is the value.
     *
     * Keys: PLAY (ALT: the sync), REC, CLEAR (held + turn: that lane, ALT:
     * all), LENGTH (press: every lane's length, held + turn: that lane's).
     */
    class Gestures
    {
    public:
        Gestures(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Gestures();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);
        void clock(int tick);
        void event(const std::string &name, const std::string &json);

    private:
        void buildPanel();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input);
        void turn(Lane &lane, int steps);
        void setLength(Lane &lane, int length);
        void clearLane(Lane &lane);
        void finishRecordings();
        void pressPlay();
        void cycleSync();
        bool isRunning() const;
        float tempo() const;
        void advance(float dt);
        void rewind(double beats);
        void play(long long from, long long to);
        void write(Lane &lane, long long from, long long to);
        void send(Lane &lane);
        bool writing(const Lane &lane) const;
        bool glowing(const Lane &lane) const;
        bool punched(const Lane &lane) const;
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        void draw();
        void refreshTexts();
        void refreshKeys();
        void setKeyColor(PressKey &press, karl::sdk::Rgb color);
        void setKeyLabel(PressKey &press, const std::string &label);

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;

        std::vector<Lane> _lanes;
        bool _armed = false;

        Sync _sync;
        // PLAY in INTERNAL and MIDI. In LIVE, Live's own transport decides.
        bool _enabled = false;
        // Song position in beats, and the last slot played or written.
        double _beats = 0;
        long long _slot = 0;
        float _pulse = 0;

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
        PressKey _rec{"rec", 2};
        PressKey _clear{"clear", 3};
        PressKey _lengthKey{"length", 4};
        bool _clearHeld = false;
        bool _lengthHeld = false;
        // A knob changed a length during this LENGTH hold: no cycle on release.
        bool _lengthTurned = false;

        Mesh _fills;
        Mesh _thin;
        Mesh _lines;
        Mesh _dots;
        osg::ref_ptr<osgText::Text> _title;
        osg::ref_ptr<osgText::Text> _status;
        std::string _shownTitle;
        std::string _shownStatus;
    };
}
