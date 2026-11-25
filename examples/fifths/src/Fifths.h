#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <cmath>
#include <string>
#include <vector>

namespace fifths
{
    struct Config
    {
        // Names the saved state, so two Fifths keep their own.
        std::string id = "fifths";
        int velocity = 100;
        int port = 0;
        int channel = 1;
        // Time between the notes of a chord, low to high, in ms.
        int strum = 0;
    };

    enum class Extension
    {
        TRIAD,
        SEVENTH,
        NINTH,
        SUS2,
        SUS4,
    };

    enum class Voicing
    {
        ROOT,
        FIRST,
        SECOND,
        THIRD,
        // The second note from the bottom up an octave: 1 5 3, 1 5 7 3...
        OPEN,
    };

    struct Chord
    {
        int degree = 0;
        // MIDI notes, low to high, as they are played.
        std::vector<int> notes;
        // "Am7", and with the bass when it is not the root, "Am7/C".
        std::string name;
        std::string slashName;
    };

    // A few vertices rebuilt every frame: one geometry, one primitive.
    struct Mesh
    {
        osg::ref_ptr<osg::Geometry> geometry;
        osg::ref_ptr<osg::Vec3Array> vertices;
        osg::ref_ptr<osg::Vec4Array> colors;

        void create(GLenum mode, int bin);
        void clear();
        void add(const osg::Vec3 &vertex, const osg::Vec4 &color);
        void commit();
    };

    struct Knob
    {
        int encoder = -1;
        float x = 0, y = 0;
        // In radians, as last read. NAN until the first reading.
        float angle = NAN;
        // Turn not yet spent on a step, in radians.
        float gathered = 0;
    };

    struct ChordKey
    {
        int key = -1;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
    };

    // The chord sounding, its notes going out one by one when strummed.
    struct Sounding
    {
        Chord chord;
        size_t sent = 0;
        float nextIn = 0;
        int channel = 1;

        bool active() const { return !chord.notes.empty(); }
    };

    /**
     * Chords on the circle of fifths, on a 2x2 block of knobs. The top left
     * knob points at a key on the wheel drawn around it. The top right picks
     * major or minor and the chord (triad, 7th, 9th, sus2, sus4), the bottom
     * left the voicing (root, inversions, open), the bottom right the octave,
     * ALT + turn the strum.
     *
     * Seven keys play the key's diatonic chords, I to vii, while held. HOLD
     * latches: a chord sounds until the next, or until its key is pressed
     * again. The gap between the knobs shows the chord and its notes.
     */
    class Fifths
    {
    public:
        Fifths(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Fifths();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);

    private:
        bool findKnobs();
        void buildTexts();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input);
        void pointKey(const karl::sdk::Input &input);
        Chord chordOf(int degree) const;
        void play(int degree);
        void stop();
        void strum(float dt);
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        void draw(const Chord &shown, bool lit);
        void refreshTexts(const Chord &shown, bool lit, bool alt);
        void refreshKeys();
        void setText(osgText::Text *text, std::string &shown, const std::string &value);
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;

        Knob _keyKnob;
        Knob _chordKnob;
        Knob _voicingKnob;
        Knob _octaveKnob;

        // The sector the key knob points at, 0 = C, clockwise in fifths.
        int _key = 0;
        bool _minor = false;
        Extension _extension = Extension::TRIAD;
        Voicing _voicing = Voicing::ROOT;
        int _octave = 3;
        int _strum = 0;
        bool _latched = false;

        Sounding _sounding;
        // The chord shown while none sounds: the last one played, as the
        // knobs set it now.
        int _lastDegree = 0;
        // Set by frame, read by the tick after: false means the page is not
        // showing, and a held chord would never see its key come up.
        bool _visible = false;

        bool _dirty = false;
        float _saveIn = 0;

        ChordKey _chordKeys[7];
        int _holdKey = -1;
        uint32_t _shownHoldColor = 0xffffffff;

        Mesh _fill;
        Mesh _lines;
        Mesh _piano;
        osg::ref_ptr<osgText::Text> _majorLabels[12];
        osg::ref_ptr<osgText::Text> _minorLabels[12];
        osg::ref_ptr<osgText::Text> _title;
        osg::ref_ptr<osgText::Text> _name;
        osg::ref_ptr<osgText::Text> _notes;
        osg::ref_ptr<osgText::Text> _chordLabel;
        osg::ref_ptr<osgText::Text> _voicingLabel;
        osg::ref_ptr<osgText::Text> _octaveLabel;
        std::string _shownTitle, _shownName, _shownNotes, _shownChord, _shownVoicing, _shownOctave;
    };
}
