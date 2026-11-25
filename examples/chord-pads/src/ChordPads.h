#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace chordpads
{
    struct Config
    {
        // Names the saved settings, so two Chord Pads keep their own.
        std::string id = "chord-pads";
        int velocity = 100;
        int port = 0;
        int channel = 1;
    };

    // What a chord does in the key, which gives its color.
    enum class Function
    {
        TONIC,
        SUBDOMINANT,
        DOMINANT,
        BORROWED,
    };

    // A chord, before it is voiced: its root in semitones above the key's,
    // its notes in semitones above its root, lowest first.
    struct Chord
    {
        int root = 0;
        std::vector<int> intervals;
        // After the note name: "m7", "sus4"...
        std::string suffix;
        std::string numeral;
        Function function = Function::TONIC;
    };

    // A text and what it last showed, so it is only set on a change.
    struct Label
    {
        osg::ref_ptr<osgText::Text> text;
        std::string shown;

        void set(const std::string &value);
    };

    // The six knobs of the top row, left to right.
    enum class Param
    {
        KEY,
        SCALE,
        VOICING,
        OCTAVE,
        STRUM,
        VELOCITY,
    };
    constexpr int PARAMS = 6;

    struct Knob
    {
        Param param = Param::KEY;
        int encoder = -1;
        float x = 0, y = 0;
        // In radians, as last read. NAN until the first reading.
        float angle = NAN;
        // Turn gathered toward the next step, in radians.
        float gathered = 0;
        Label caption;
        Label value;
    };

    struct Pad
    {
        int key = -1;
        bool held = false;
        // The voiced chord as pressed, the notes still to strum in, and the
        // ones sent, which its release turns off.
        std::vector<int> notes;
        std::vector<int> pending;
        std::vector<int> sent;
        float nextIn = 0;
        float gap = 0;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
    };

    // A chord in the history ribbon.
    struct Tile
    {
        std::string name;
        osg::Vec4 color;
        float x = 0;
        float alpha = 0;
        float flash = 1;
        bool leaving = false;
    };

    // Triangles rebuilt every frame: one geometry, drawn in the order added.
    struct Mesh
    {
        osg::ref_ptr<osg::Geometry> geometry;
        osg::ref_ptr<osg::Vec3Array> vertices;
        osg::ref_ptr<osg::Vec4Array> colors;

        void create();
        void clear();
        void add(const osg::Vec3 &vertex, const osg::Vec4 &color);
        void quad(const osg::Vec3 &a, const osg::Vec3 &b, const osg::Vec3 &c, const osg::Vec3 &d,
                  const osg::Vec4 &ca, const osg::Vec4 &cb, const osg::Vec4 &cc, const osg::Vec4 &cd);
        void rect(float x0, float y0, float x1, float y1, const osg::Vec4 &color);
        void disc(float x, float y, float radius, const osg::Vec4 &color);
        // A band from angle a0 to a1 (radians, anticlockwise from 3 o'clock).
        void arc(float x, float y, float r0, float r1, float a0, float a1, const osg::Vec4 &color);
        void commit();
    };

    /**
     * A full page of chord pads. The top keys play the key's seven triads
     * and the first five again an octave up, the left keys its seventh
     * chords and a borrowed bVII, the right keys sus, add9 and 6 colours of
     * I, IV, V and vi. Several pads sound at once; with STRUM the notes roll
     * in low to high, ALT + pad high to low.
     *
     * The top row of knobs: KEY (absolute, a dial of the 12 notes), SCALE,
     * VOICING, OCTAVE, STRUM, VELOCITY. Under them, the last chord's name,
     * its notes on a piano, and a ribbon of the chords played before it.
     */
    class ChordPads
    {
    public:
        ChordPads(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~ChordPads();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);

    private:
        void buildTexts();
        Label makeLabel(float size, karl::sdk::Font font, const osg::Vec3 &at, osgText::Text::AlignmentType align);
        void handleKnobs(const karl::sdk::Input &input);
        void turnKey(const Knob &knob);
        void edit(Param param, int steps);
        void handlePads(const karl::sdk::Input &input);
        void press(int pad, bool downward);
        void release(Pad &pad);
        void releaseAll();
        void noteOn(int note);
        void noteOff(int note);
        void remember(const std::string &name, const osg::Vec4 &color);

        Chord chordOf(int pad) const;
        std::vector<int> voiced(const Chord &chord) const;
        // What the piano shows: the last pad's chord as it sounds.
        std::vector<int> shownNotes() const;
        std::string nameOf(const Chord &chord) const;
        std::string noteName(int pitchClass) const;
        osg::Vec4 colorOf(Function function) const;
        std::string valueOf(Param param) const;

        void markDirty();
        std::string storagePath() const;
        void load();
        void save();

        void animate(float dt);
        void draw();
        void drawKnobs();
        void drawGlow(float x, float y, float halfWidth, float halfHeight, const osg::Vec4 &color);
        void drawPiano(const std::vector<int> &shown, const osg::Vec4 &color);
        void drawRibbon();
        void refreshTexts();
        void refreshKeys();
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;
        // Set by frame, checked by tick: a tick without a frame means the
        // page went away, and its held pads with it.
        bool _showing = false;

        int _key = 0;
        int _scale = 0;
        int _voicing = 0;
        int _octave = 3;
        int _strum = 0;
        int _velocity = 100;
        // The KEY knob picks the note it points at, but only once it has
        // been turned: until then the saved key stays.
        bool _keyLive = false;
        float _keyFirstAngle = NAN;

        std::vector<Knob> _knobs;
        std::vector<Pad> _pads;
        // How many held pads hold each note: its off goes out with the last.
        std::array<int, 128> _noteHolds{};
        // Per note, how lit it is on the piano, and in what color.
        std::array<float, 128> _glow{};
        std::array<osg::Vec4, 128> _glowColor{};

        // The chord shown: the last pad pressed.
        int _current = 0;
        float _flash = 0;
        // The piano's left edge, in white keys from MIDI note 0, and where
        // it is gliding to.
        float _pianoStart = 0;
        int _pianoTarget = 0;
        std::deque<Tile> _tiles;

        bool _dirty = false;
        float _saveIn = 0;

        Mesh _mesh;
        // Where things go, from the knobs: the rows' heights, the piano's
        // left edge and white key width.
        float _rowY[4] = {687, 498, 309, 120};
        float _pianoX = 0;
        Label _name;
        Label _numeral;
        Label _function;
        Label _notes;
        Label _voicingText;
        std::vector<Label> _dial;
        std::vector<Label> _octaveMarks;
        std::vector<Label> _tileTexts;
    };
}
