#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace setlist
{
    struct Song
    {
        std::string name;
        // On the song's key: "label" in the config, else the name, short.
        std::string label;
        float bpm = 120;
        // Program Change sent on selecting, 0..127 as sent; -1 = none.
        int program = -1;
        std::string notes;
    };

    constexpr int MAX_SONGS = 20;

    struct Config
    {
        // Names the saved state, so two Setlists keep their own.
        std::string id = "setlist";
        std::vector<Song> songs;
        int programChannel = 1;
        int port = 0;
        // KARL sends MIDI clock at the song's tempo, and Start / Stop.
        bool clockOut = true;
    };

    // Made-up songs, for a Setlist with no "songs" in its config.
    std::vector<Song> demoSongs();

    enum class Transport
    {
        STOPPED,
        COUNT_IN,
        PLAYING,
    };

    // One knob read from its absolute angle, turned into steps.
    struct Knob
    {
        int encoder = -1;
        // Radians, as last read. NAN until the first reading.
        float angle = NAN;
        // Turn not yet spent on a step, in radians, clockwise positive.
        float gathered = 0;
        // Seconds its label keeps showing the value after a turn.
        float showValue = 0;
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
        void rect(float x0, float y0, float x1, float y1, const osg::Vec4 &color);
        void commit();
    };

    // A line of text that is only set again when it changes.
    struct Line
    {
        osg::ref_ptr<osgText::Text> text;
        std::string shown;

        void set(const std::string &value);
    };

    // A horizontal band of the display, clear of the knobs and the copper.
    struct Band
    {
        float bottom, top;

        float middle() const { return (bottom + top) / 2; }
        float height() const { return top - bottom; }
    };

    /**
     * A setlist for a show. One key per song: pressing it sends the song's
     * Program Change, sets the tempo of the MIDI clock KARL sends, and shows
     * the song's name and notes. START counts one bar in on the display, then
     * sends MIDI Start; START again stops. PREV / NEXT (or ALT + START) step
     * through the list.
     *
     * Knobs on the top row: scroll the notes, nudge the tempo, text size.
     */
    class Setlist
    {
    public:
        Setlist(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Setlist();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);

    private:
        void layout();
        void claimKeys();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input, float dt);
        int steps(Knob &knob, const karl::sdk::Input &input, float step);
        void select(int index);
        void pressStart();
        void stop();
        void onClockTick(int64_t tick);
        void sendByte(uint8_t byte);
        void wrapNotes();
        int visibleLines() const;
        int linesPerBand() const;
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        void draw();
        void refreshTexts();
        void refreshKeys();
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);
        float measure(const std::string &text, float size, karl::sdk::Font font) const;

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;

        int _current = 0;
        std::vector<bool> _played;

        Transport _transport = Transport::STOPPED;
        // KARL's clock in 24 ppqn ticks, running at the current song's tempo
        // whether the song plays or not. One 0xF8 goes out as it passes each
        // whole tick.
        double _ticks = 0;
        // The tick the count-in started on, and the one MIDI Start came
        // before (the downbeat).
        int64_t _countFrom = 0;
        int64_t _playFrom = 0;
        float _beatFlash = 0;

        bool _dirty = false;
        float _saveIn = 0;

        int _startKey = -1;
        int _prevKey = -1;
        int _nextKey = -1;
        std::vector<int> _songKeys;
        std::vector<uint32_t> _songColors;
        std::string _shownStartLabel;
        uint32_t _startColor = 0xffffffff;
        uint32_t _prevColor = 0xffffffff;
        uint32_t _nextColor = 0xffffffff;

        Knob _scrollKnob;
        Knob _tempoKnob;
        Knob _sizeKnob;
        int _scroll = 0;
        float _textSize = 30;
        std::vector<std::string> _wrapped;

        // The display, from top to bottom: knob labels and the next song,
        // the song's name, two bands of notes, the transport.
        float _left = 0, _right = 0;
        float _topY = 0, _bottomY = 0;
        Band _nameBand{}, _notesBands[2]{};
        std::vector<float> _columns;

        Mesh _shapes;
        Line _name;
        Line _count;
        Line _next;
        Line _tempo;
        Line _program;
        Line _bar;
        Line _state;
        std::vector<Line> _notes;
        float _shownNameSize = 0;
        float _shownNotesSize = 0;
        osg::ref_ptr<osgText::Text> _measureRegular;
        osg::ref_ptr<osgText::Text> _measureBold;
    };
}
