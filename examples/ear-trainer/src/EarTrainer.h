#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace eartrainer
{
    enum class Mode
    {
        INTERVALS,
        CHORDS,
        DEGREES,
    };

    // How an interval is played: low note then high, high then low, or both
    // at once. Chords follow it too (arpeggio up, down, or block).
    enum class Direction
    {
        UP,
        DOWN,
        HARMONIC,
    };

    struct Config
    {
        // Names the saved stats and settings.
        std::string id = "ear-trainer";
        // Where it starts; the last used is saved and wins over these.
        Mode mode = Mode::INTERVALS;
        Direction direction = Direction::UP;
        int velocity = 100;
        int port = 0;
        int channel = 1;
    };

    enum class Phase
    {
        IDLE,     // no question yet
        ASKED,    // played, waiting for an answer
        ANSWERED, // judged, feedback showing
    };

    // How often an answer was the right one, and how often it was named.
    struct Stat
    {
        int right = 0;
        int asked = 0;
    };

    struct Knob
    {
        int encoder = -1;
        float x = 0, y = 0;
        // The knob, in radians, as last read. NAN until the first reading.
        float knob = NAN;
        // Turn gathered toward the next step, in radians.
        float gathered = 0;
    };

    // A note on (velocity > 0) or off, `at` seconds into the sequence.
    struct NoteEvent
    {
        float at;
        int note;
        int velocity;
    };

    struct Question
    {
        int answer = -1;
        // The lowest note: the interval's or chord's root, or the key's tonic.
        int root = 60;
    };

    // A text that only changes when its string does.
    struct Label
    {
        osg::ref_ptr<osgText::Text> text;
        std::string shown;

        void set(const std::string &value);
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
     * Plays an interval, a chord, or a note of a major key after a cadence,
     * over MIDI, and you name it: with the answer keys along the top, or by
     * pointing the DIAL knob at an answer and pressing CHECK. After an
     * answer: CORRECT or the right one, the notes on a keyboard with the
     * interval drawn over them, and per answer how often you got it right.
     * Any answer pressed then plays from the same root, to compare.
     *
     * Knobs: DIFFICULTY (which answers are asked), SPEED, ROOT (low, mid or
     * high register), DIAL. Keys: AGAIN, NEXT, MODE (ALT + MODE clears this
     * mode's stats), DIRECTION, CHECK.
     */
    class EarTrainer
    {
    public:
        EarTrainer(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~EarTrainer();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);

    private:
        bool findGrid();
        void claimKeys();
        void build();
        osgText::Text *addText(float size, karl::sdk::Font font, const osg::Vec3 &at,
                               osgText::Text::AlignmentType alignment);

        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input);
        int turnSteps(Knob &knob, const karl::sdk::Input &input, float step);
        void updateDial();

        void next();
        void again();
        void answer(int index);
        void preview(int index);
        void setMode(Mode mode);
        bool isEnabled(int index) const;
        int answerCount() const;
        std::vector<int> notesOf(int index, int root) const;
        void play(int index, int root, bool withCadence);
        void stopNotes();

        void markDirty();
        std::string storagePath() const;
        void load();
        void save();

        void draw();
        void drawKnobArc(const Knob &knob, float fraction);
        void drawDial();
        void drawKeyboard();
        void drawBars();
        void refreshTexts();
        void refreshKeys();
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);
        void setKeyLabel(int key, const std::string &label, std::string &shown);

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;
        std::mt19937 _random;

        // Knob centres by column and row (row 0 = top), from the host.
        float _columnX[6] = {};
        float _rowY[4] = {};
        float _pitch = 188;

        Knob _difficultyKnob, _speedKnob, _rangeKnob, _dialKnob;
        Mode _mode;
        Direction _direction;
        int _difficulty = 1; // 0..3, see LEVELS
        int _speed = 2;      // into NOTE_SECONDS
        int _range = 1;      // low, mid, high
        int _dialSelected = -1;

        Phase _phase = Phase::IDLE;
        Question _question;
        int _picked = -1;
        float _sinceAnswer = 0;
        // What the keyboard shows: the question once answered, or the answer
        // last heard to compare.
        int _shownAnswer = -1;
        int _shownRoot = 60;

        int _right = 0;
        int _total = 0;
        int _streak = 0;
        int _best = 0;
        // Per mode, per answer.
        std::vector<Stat> _stats[3];

        std::vector<NoteEvent> _sequence;
        size_t _nextEvent = 0;
        float _sequenceTime = 0;
        std::vector<int> _sounding;

        bool _dirty = false;
        float _saveIn = 0;

        int _answerKeys[12];
        // Where each answer's accuracy bar sits: under its key when that is
        // on the top row, under top slot i otherwise.
        float _barX[12];
        uint32_t _answerColors[12];
        std::string _answerLabels[12];
        int _againKey = -1, _nextKey = -1, _modeKey = -1, _directionKey = -1, _checkKey = -1;
        uint32_t _againColor = 0xffffffff, _nextColor = 0xffffffff, _modeColor = 0xffffffff,
                 _directionColor = 0xffffffff, _checkColor = 0xffffffff;
        std::string _modeLabel, _directionLabel;

        Mesh _shapes;
        Mesh _lines;
        Label _prompt, _hint;
        Label _readoutNames[6], _readoutValues[6];
        Label _dialLabels[12];
        Label _barLabels[12];
        Label _noteNames[4];
        Label _arcLabel;
    };
}
