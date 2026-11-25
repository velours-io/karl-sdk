#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osg/Image>
#include <osgText/Text>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace garden
{
    enum class Sync
    {
        INTERNAL,
        MIDI,
        LIVE,
    };

    struct Config
    {
        // Names the saved settings.
        std::string id = "garden";
        Sync sync = Sync::INTERNAL;
        float bpm = 120;
        std::string scale = "minor-pentatonic";
        int root = 48;
        // Births in a knob's ring, in one generation, that play its note.
        int threshold = 3;
        // Most notes in one generation: the knobs with the most births win.
        int voices = 4;
        // Each knob's starting velocity.
        int velocity = 100;
        int port = 0;
        int channel = 1;
    };

    // What a turn does: draw cells, or with ALT erase them, or with a held
    // key edit something.
    enum class Param
    {
        DRAW,
        ERASE,
        SPEED,
        NOTE,
        OCTAVE,
        VELOCITY,
        LENGTH,
        CHANNEL,
        MUTE,
    };

    // A key held to edit with the knobs.
    struct HoldKey
    {
        Param param;
        const char *role;
        const char *label;
        int fallbackSlot;
        int key = -1;
        uint32_t shownColor = 0xffffffff;
    };

    // A key pressed once.
    struct PressKey
    {
        const char *role;
        int fallbackSlot;
        int key = -1;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
    };

    // A knob: it listens to the ring of cells around it, and draws in it.
    struct Sensor
    {
        int encoder = -1;
        float x = 0, y = 0;
        // The cells whose centre is in its ring.
        std::vector<int> cells;

        float knob = NAN;
        // Where the last drawing or erasing stopped, in radians.
        float drawn = NAN;
        float gathered = 0;
        bool muteToggled = false;

        int degree = 0; // in the scale, 0 .. its size - 1
        int octave = 0; // from the root's
        int velocity = 100;
        // How long a note holds, in percent of a generation.
        int length = 90;
        int channel = 1;
        bool muted = false;

        float flash = 0;
        int births = 0;
        // The note playing and the channel it went out on.
        int sounding = -1;
        int soundingChannel = 1;
        float gateLeft = 0;

        osg::ref_ptr<osgText::Text> label;
        std::string shownLabel;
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
     * A cellular automaton over the whole page, one generation per step of
     * the clock. Each knob listens to the ring of cells around it: when
     * enough cells are born there in one generation, it plays its note,
     * at its velocity, a little louder for more births. Turning a knob draws
     * live cells along its ring; ALT + turn erases them.
     *
     * Keys: PLAY (ALT: the sync), SEED (random cells), CLEAR, RULE (ALT:
     * back). Held + turn: SPEED (generations per beat), and for the knob
     * turned: NOTE, OCTAVE, VELOCITY, LENGTH, MIDI CH, MUTE.
     */
    class Garden
    {
    public:
        Garden(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Garden();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);
        void clock(int tick);
        void event(const std::string &name, const std::string &json);

    private:
        void buildGrid();
        void buildSensors();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input);
        void paint(Sensor &sensor, float from, float to, bool alive);
        void edit(Sensor &sensor, Param param, int steps);
        std::string labelOf(const Sensor &sensor) const;
        void seed();
        void clear();
        void step();
        void listen();
        void pressPlay();
        void cycleSync();
        bool isRunning() const;
        float tempo() const;
        float stepSeconds() const;
        void advance(float dt);
        void rewind(double beats);
        void play(Sensor &sensor, int velocity, float seconds);
        void noteOff(Sensor &sensor);
        void noteOffAll();
        int noteOf(const Sensor &sensor) const;
        int cellAt(float x, float y) const;
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        void drawCells(float dt);
        void drawSensors();
        void refreshTexts();
        void refreshKeys();
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);
        void setKeyLabel(PressKey &press, const std::string &label);

        const karl::sdk::Host *_host;
        Config _config;
        const std::vector<int> *_scale;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;

        // The grid, row 0 at the bottom, wrapping at the edges.
        int _columns = 0;
        int _rows = 0;
        float _left = 0, _bottom = 0;
        std::vector<uint8_t> _alive;
        std::vector<uint8_t> _next;
        std::vector<uint16_t> _age;
        // Born this generation, for the knobs' rings.
        std::vector<uint8_t> _born;
        // A dead cell's fading afterglow, 0..1.
        std::vector<float> _ghost;
        osg::ref_ptr<osg::Image> _image;

        std::vector<Sensor> _sensors;
        int _rule = 0;
        int _speed = 0;

        Sync _sync;
        bool _enabled = false;
        double _beats = 0;
        long long _lastStep = 0;

        bool _clockRunning = false;
        double _tickBeats = 0;
        int _lastClockTick = 0;
        float _sinceClockTick = 0;
        float _clockTickSeconds = 60.0f / 120.0f / 24.0f;
        bool _liveConnected = false;
        bool _livePlaying = false;
        float _liveTempo = 120;
        float _beatFlash = 0;

        bool _dirty = false;
        float _saveIn = 0;

        PressKey _play{"play", 0};
        PressKey _seed{"seed", 2};
        PressKey _clear{"clear", 3};
        PressKey _ruleKey{"rule", 4};
        std::vector<HoldKey> _holdKeys;
        Param _editing = Param::DRAW;

        Mesh _rings;
        osg::ref_ptr<osgText::Text> _status;
        std::string _shownStatus;
    };
}
