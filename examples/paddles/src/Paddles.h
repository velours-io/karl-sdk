#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <cmath>
#include <deque>
#include <random>
#include <string>
#include <vector>

namespace paddles
{
    struct Config
    {
        // Names the saved scores, so two Paddles keep their own.
        std::string id = "paddles";
        int lives = 3;
        int port = 0;
        int channel = 1;
    };

    enum class Phase
    {
        IDLE,
        PLAYING,
        OVER,
    };

    // SURVIVAL: a core hit costs a life, the last core standing wins.
    // ENDLESS: a core hit costs a point, the round runs until it is ended.
    enum class Mode
    {
        SURVIVAL,
        ENDLESS,
    };

    // One player: a knob, its core under the knob and its paddle around it.
    struct Core
    {
        int encoder = -1;
        int row = 0, col = 0;
        float x = 0, y = 0;
        // "A1" is the top left knob: column letter, row number.
        std::string name;
        osg::Vec4 color;
        int note = 60;

        // The knob, in radians, as last read. NAN until the first reading.
        float knob = NAN;
        // Where the paddle sits during the physics substeps: from the last
        // frame's knob towards this one's, so a fast swing still catches.
        float paddle = 0;
        float paddleFrom = 0;
        float turned = 0;
        // How fast the paddle swings, radians a second, anticlockwise.
        float spin = 0;

        // In the round: it had a reading when the round started.
        bool playing = false;
        bool out = false;
        // The how-manieth core to go out, for the ranking.
        int outOrder = 0;
        int lives = 0;
        int hits = 0;

        float paddleFlash = 0;
        float coreFlash = 0;

        osg::ref_ptr<osgText::Text> label;
        std::string shownLabel;
    };

    struct Ball
    {
        osg::Vec2 position;
        // Unit length: the speed is the round's, shared by every ball.
        osg::Vec2 direction;
        // Newest first, one point a frame.
        std::deque<osg::Vec2> trail;
        float born = 0;
    };

    struct Spark
    {
        osg::Vec2 position, velocity;
        float life;
        osg::Vec4 color;
    };

    // A note waiting for its off.
    struct Gate
    {
        int note;
        float left;
    };

    struct Score
    {
        std::string name;
        int hits;
    };

    // A line of the overlay split by knob column.
    struct Lane
    {
        osg::ref_ptr<osg::Geode> backdrop;
        std::vector<osg::ref_ptr<osgText::Text>> cells;
        std::vector<std::string> shown;
    };

    struct Key
    {
        // In "keys" in controls.json.
        const char *role;
        // The BUTTON_TOP slot used when "keys" does not name one.
        int fallbackSlot;
        int span;
        int key = -1;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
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
     * A party game over the whole page, one player per knob. Each knob
     * guards its core (the knob itself) with a short arc paddle that sits at
     * the knob's angle. Balls fly round the arena: a ball the paddle meets is
     * sent back and plays the knob's note, a ball that gets past it hits the
     * core, which loses a life and plays a low note. Out of lives, the core
     * is out. A new ball comes every 20 s and the balls speed up.
     *
     * START: start / end a round. BALLS +: one more ball. RESET: back to the
     * start, ALT + RESET also clears the best scores. MODE: survival or
     * endless, for the next round.
     */
    class Paddles
    {
    public:
        Paddles(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Paddles();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);

    private:
        void buildArena();
        void buildOverlay();
        void readKnobs(const karl::sdk::Input &input, float dt);
        void handleKeys(const karl::sdk::Input &input);
        void startRound();
        void endRound();
        void reset();
        void serve();
        void step(float dt, int substep, int substeps);
        void bounceOffWalls(Ball &ball);
        void collide(Ball &ball, Core &core);
        void deflect(Ball &ball, Core &core, const osg::Vec2 &normal);
        void hitCore(Ball &ball, Core &core, const osg::Vec2 &normal);
        void burst(const osg::Vec2 &at, const osg::Vec2 &normal, const osg::Vec4 &color, int count, float speed);
        int alive() const;
        float ballSpeed() const;
        void play(int note, int velocity, float seconds);
        void noteOffAll();
        std::vector<Score> ranking() const;
        std::vector<Score> &bestOf(Mode mode);
        std::vector<std::string> bestEntries();
        void fillLane(Lane &lane, const std::vector<std::string> &entries);
        void markDirty();
        std::string storagePath() const;
        void load();
        void save();
        void draw();
        void refreshTexts();
        void refreshKeys();
        void setText(osgText::Text *text, std::string &shown, const std::string &value);
        void setKeyColor(Key &key, karl::sdk::Rgb color);
        void setKeyLabel(Key &key, const std::string &label);

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        std::mt19937 _random;
        bool _ready = false;

        // The arena's walls, inside the key label strips.
        float _left = 0, _right = 0, _bottom = 0, _top = 0;
        // Where balls are served: the gaps between four knobs.
        std::vector<osg::Vec2> _serves;
        // Text lines between the knob rows, top first, and the knob columns.
        std::vector<float> _bands;
        std::vector<float> _columns;

        std::vector<Core> _cores;
        std::vector<Ball> _balls;
        std::vector<Spark> _sparks;
        std::vector<Gate> _gates;

        Phase _phase = Phase::IDLE;
        Mode _mode = Mode::SURVIVAL;
        // The mode of the round playing or just played.
        Mode _roundMode = Mode::SURVIVAL;
        int _players = 0;
        int _outCount = 0;
        float _elapsed = 0;
        float _sinceServe = 0;
        std::vector<Score> _results;
        std::vector<Score> _bestSurvival;
        std::vector<Score> _bestEndless;

        bool _alt = false;
        bool _dirty = false;
        float _saveIn = 0;

        Key _start{"start", 0, 2};
        Key _more{"more", 2, 1};
        Key _reset{"reset", 3, 1};
        Key _modeKey{"mode", 4, 1};

        Mesh _lines;
        Mesh _solid;
        Mesh _glow;
        Mesh _sparkLines;
        osg::ref_ptr<osg::Group> _overlay;
        osg::ref_ptr<osgText::Text> _status;
        std::string _shownStatus;
        osg::ref_ptr<osgText::Text> _headline;
        osg::ref_ptr<osgText::Text> _subline;
        std::string _shownHeadline, _shownSubline;
        Lane _resultsLane;
        Lane _bestLane;
    };
}
