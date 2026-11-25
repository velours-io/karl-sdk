#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <cmath>
#include <string>
#include <vector>

namespace orbits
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
        // Names the saved state, so two Orbits keep their own.
        std::string id = "orbits";
        Sync sync = Sync::INTERNAL;
        float bpm = 120;
        // Scale name, see SCALES in Orbits.cpp, and the note of degree 0.
        std::string scale = "minor-pentatonic";
        int root = 48;
        // Markers snap to this many places around the orbit, 0 = free.
        int snap = 16;
        int velocity = 100;
        int port = 0;
        int channel = 1;
    };

    // What a turn changes: the marker, or with ALT or a held key, one of these.
    enum class Param
    {
        NONE,
        RATE,
        NOTE,
        OCTAVE,
        VELOCITY,
        LENGTH,
        CHANNEL,
        MUTE,
    };

    // A key held to edit one Param of the orbit whose knob turns.
    struct HoldKey
    {
        Param param;
        // In "keys" in controls.json, and the key's label.
        const char *role;
        const char *label;
        // The BUTTON_BOTTOM slot used when "keys" does not name one.
        int fallbackSlot;
        int key = -1;
        uint32_t shownColor = 0xffffffff;
    };

    struct Orbit
    {
        int encoder = -1;
        float x = 0, y = 0;

        // The knob, in radians, as last read. NAN until the first reading.
        float knob = NAN;
        // Added to the knob to give the marker: grows while ALT or a held key
        // borrows the knob, so the marker stays put.
        float offset = 0;
        // Turn gathered for an edit with a held key, in radians.
        float gathered = 0;
        bool muteToggled = false;

        int rate = 0;   // index into RATES
        int degree = 0; // in the scale, 0 .. its size - 1
        int octave = 0; // from the root's, MIN_OCTAVE .. MAX_OCTAVE
        int velocity = 100;
        // How long a note holds, in percent of the time to the orbit's next hit.
        int length = 50;
        int channel = 1;
        bool muted = false;

        float flash = 0;
        // The note playing and the channel it went out on, which a CHANNEL
        // edit may change before its off.
        int sounding = -1;
        int soundingChannel = 1;
        float gateLeft = 0;

        osg::ref_ptr<osgText::Text> label;
        std::string shownLabel;
    };

    // Two orbits that fired together, drawn as a fading line between them.
    struct Link
    {
        int a, b;
        float life;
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
     * One orbit around each knob under the surface. A planet goes round each
     * orbit a set number of times a bar, clockwise from 12 o'clock on the
     * downbeat. The knob turns a marker on its orbit, and the planet plays
     * the orbit's note each time it passes the marker: the knob's angle is
     * where in the cycle the note falls. Orbits that fire together are
     * accented and linked by a line.
     *
     * ALT + turn: how many times a bar. A held key + turn: NOTE, OCTAVE,
     * VELOCITY, LENGTH, MIDI CH, or MUTE (mute or unmute). PLAY: start / stop,
     * ALT + PLAY: the sync. ALT + NOTE: random notes. ALT + MUTE: unmute all.
     */
    class Orbits
    {
    public:
        Orbits(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Orbits();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);
        void clock(int tick);
        void event(const std::string &name, const std::string &json);

    private:
        void buildPanel();
        void handleKnobs(const karl::sdk::Input &input);
        void handleKeys(const karl::sdk::Input &input);
        void edit(Orbit &orbit, Param param, int steps);
        std::string labelOf(const Orbit &orbit) const;
        void pressPlay();
        void cycleSync();
        void randomizeNotes();
        bool isRunning() const;
        float tempo() const;
        // Fraction of a turn, clockwise from 12 o'clock, where the marker sits.
        float markerTurn(const Orbit &orbit) const;
        void advance(float dt);
        void fire(double from, double to);
        void play(Orbit &orbit, int velocity, float seconds);
        void noteOff(Orbit &orbit);
        void noteOffAll();
        // Back to the downbeat, with no backlog of hits.
        void rewind(double beats);
        int noteOf(const Orbit &orbit) const;
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        void draw();
        void refreshTexts();
        void refreshKeys();
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);

        const karl::sdk::Host *_host;
        Config _config;
        const std::vector<int> *_scale;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;

        std::vector<Orbit> _orbits;
        std::vector<Link> _links;

        Sync _sync;
        // PLAY in INTERNAL and MIDI. In LIVE, Live's own transport decides.
        bool _enabled = false;
        // Song position in beats (quarter notes), and where the last hits
        // were checked from.
        double _beats = 0;
        double _checked = 0;
        float _beatFlash = 0;

        // MIDI clock: running between a Start (or the first tick) and a Stop,
        // or half a second of silence. Between ticks the position is
        // interpolated so the planets glide.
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

        int _playKey = -1;
        std::vector<HoldKey> _holdKeys;
        // ALT (RATE), or the held key that turns edit, NONE for the marker.
        Param _editing = Param::NONE;

        Mesh _lines;
        Mesh _markers;
        Mesh _bodies;
        osg::ref_ptr<osgText::Text> _title;
        osg::ref_ptr<osgText::Text> _status;
        std::string _shownStatus;
        std::string _shownPlayLabel;
        uint32_t _shownPlayColor = 0xffffffff;
    };
}
