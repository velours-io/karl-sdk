#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace scope
{
    struct Config
    {
        // Names the saved settings, so two scopes keep their own.
        std::string id = "midi-scope";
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
        void quad(float x0, float y0, float x1, float y1, const osg::Vec4 &color);
        void commit();
    };

    // A text that is only touched when what it shows changes.
    struct Label
    {
        osg::ref_ptr<osgText::Text> text = nullptr;
        std::string shown = "";
        osg::Vec4 shownColor = osg::Vec4();

        void set(const std::string &value, const osg::Vec4 &color);
    };

    enum class Setting
    {
        WINDOW,
        CHANNEL,
        PORT,
    };

    // A knob that steps one setting.
    struct Knob
    {
        Setting setting;
        int column;
        // Knob travel per step, in radians.
        float step;
        int encoder = -1;
        float x = 0, y = 0;
        // As last read, in radians. NAN until the first reading.
        float angle = NAN;
        float gathered = 0;
        // Lit for a moment after a change.
        float flash = 0;
        Label label = Label();
    };

    // A key pressed once.
    struct PressKey
    {
        const char *role;
        int fallbackSlot;
        int key = -1;
        std::string shownLabel = "";
        uint32_t shownColor = 0xffffffff;
    };

    struct Note
    {
        double start;
        // INFINITY while held.
        double end;
        uint8_t port, channel, pitch, velocity;
    };

    struct CcPoint
    {
        double time;
        uint8_t value;
    };

    struct CcTrack
    {
        uint8_t port, channel, number;
        double last = 0;
        std::deque<CcPoint> history;
    };

    struct Logged
    {
        double time;
        karl::sdk::MidiMessage message;
    };

    struct Jitter
    {
        double time;
        float ms;
    };

    struct TickSample
    {
        double time;
        int tick;
    };

    // From Start and Stop only: a clock source may go on ticking while
    // stopped, so ticks alone say nothing about it.
    enum class Transport
    {
        UNKNOWN,
        RUNNING,
        STOPPED,
    };

    // Where things go, from the knob centres: the free bands between knob
    // rows, and the strips above the top row and below the bottom one.
    struct Layout
    {
        std::array<float, 4> rowY;
        std::array<float, 6> columnX;
        float headerBottom, headerTop;
        float rollLeft, rollRight, rollBottom, rollTop;
        float ccBottom, ccTop;
        float lowBottom, lowTop;
        float footBottom, footTop;
    };

    /**
     * What comes in over MIDI, for checking a rig. A piano roll of the notes
     * over the last seconds, the 8 most recent CCs as small graphs, the
     * clock's tempo, transport and jitter, a log of the last messages and a
     * light per channel.
     *
     * Knobs (top row): TIME (the roll's window), CHANNEL and PORT filters.
     * Keys: PAUSE freezes the display, CLEAR empties it.
     */
    class Scope
    {
    public:
        Scope(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Scope();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);
        void midiIn(const karl::sdk::MidiMessage &message);
        void clock(int tick);

    private:
        Layout readLayout() const;
        void buildStatic();
        void buildTexts();
        osg::ref_ptr<osgText::Text> addText(float size, karl::sdk::Font font, osgText::Text::AlignmentType alignment,
                                            const osg::Vec3 &position);
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input);
        void edit(Knob &knob, int steps);
        void clear();
        bool passes(int port, int channel) const;
        void noteOn(const karl::sdk::MidiMessage &message, double now);
        void noteOff(const karl::sdk::MidiMessage &message, double now);
        void addCc(const karl::sdk::MidiMessage &message, double now);
        void prune(double now);
        void assignSlots();
        void draw(float dt);
        void drawRoll(float dt);
        void drawCcs();
        void drawClock();
        void drawLog();
        void drawLeds();
        void refreshHeader();
        void refreshKeys();
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        Layout _layout;
        double _now = 0;
        // The time the display shows: now, or the moment PAUSE froze it.
        double _view = 0;

        // The settings: the roll's window in seconds, the channel shown
        // (0 = all) and the port shown (-1 = all).
        int _window = 8;
        int _channel = 0;
        int _port = -1;
        std::vector<Knob> _knobs;

        PressKey _pause{"pause", 0};
        PressKey _clear{"clear", 1};
        bool _paused = false;
        float _clearFlash = 0;

        // Notes by arrival, oldest first. A held note is found by its serial:
        // its place in _notes plus the serial of the front one.
        std::deque<Note> _notes;
        uint64_t _frontSerial = 0;
        std::map<uint32_t, uint64_t> _held;

        std::map<uint32_t, CcTrack> _ccs;
        // The CC in each graph, kept in place while it stays among the most
        // recent, so graphs don't swap around when several move.
        std::array<uint32_t, 8> _slots;

        std::deque<Logged> _log;

        // When each channel last had a message, on any port and per port.
        std::array<double, 16> _seenAny;
        std::array<std::array<double, 16>, 2> _seenPort;

        Transport _transport = Transport::UNKNOWN;
        std::deque<TickSample> _ticks;
        std::deque<Jitter> _jitter;
        float _bpm = 0;

        int _counted = 0;
        float _countSeconds = 0;
        int _rate = 0;

        // The roll's pitch range, eased toward the notes in view.
        float _low = 54, _high = 66;

        bool _dirty = false;
        float _saveIn = 0;

        Mesh _fills;
        Mesh _lines;
        std::vector<Label> _pitchLabels;
        std::array<Label, 8> _ccLabels;
        std::array<Label, 10> _logLabels;
        std::array<Label, 16> _ledLabels;
        Label _bpmLabel;
        Label _clockInfo;
        Label _status;
    };
}
