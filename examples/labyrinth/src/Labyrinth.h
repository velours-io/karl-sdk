#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace labyrinth
{
    struct Config
    {
        // Names the saved best times, so two Labyrinths keep their own.
        std::string id = "labyrinth";
        // Scale name, see SCALES in Labyrinth.cpp, and the note of degree 0.
        std::string scale = "minor-pentatonic";
        int root = 48;
        int port = 0;
        int channel = 1;
        // The knobs that tilt the board, as [row, col], row 0 = top.
        std::array<int, 2> tiltX = {3, 0};
        std::array<int, 2> tiltY = {3, 1};
    };

    enum class Size
    {
        SMALL,
        MEDIUM,
        LARGE,
    };
    constexpr int SIZE_COUNT = 3;

    // Where the maze may go: inside the key label strips on every edge.
    struct Area
    {
        float left, bottom, width, height;
    };

    // A run of wall, a capsule of WALL_HALF around a to b.
    struct Wall
    {
        osg::Vec2 a, b;
        // Seconds before this wall may play again, so a ball resting on it
        // does not buzz.
        float cooldown = 0;
    };

    struct Maze
    {
        int columns = 0, rows = 0;
        osg::Vec2 origin;
        float cellWidth = 0, cellHeight = 0;
        float ballRadius = 0, holeRadius = 0, goalRadius = 0;
        std::vector<Wall> walls;
        std::vector<osg::Vec2> holes;
        osg::Vec2 start, goal;
    };

    // Where a wall was hit, glowing out.
    struct Impact
    {
        osg::Vec2 at;
        float strength;
        float life;
    };

    struct Particle
    {
        osg::Vec2 at, velocity;
        float life, span;
        osg::Vec4 color;
    };

    // A note to start later (the goal's arpeggio), or one to stop.
    struct Note
    {
        float in;
        int note;
        int velocity;
        float length;
    };

    struct TiltKnob
    {
        int encoder = -1;
        osg::Vec2 center;
        // Radians, as last read, and the angle that means level. NAN until
        // the first reading.
        float knob = NAN;
        float zero = NAN;
        // The board's tilt on this axis, in radians, smoothed.
        float tilt = 0;
    };

    enum class Phase
    {
        ROLLING,
        FALLING,
        SOLVED,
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
     * A board under the glass with a ball on it. Two knobs tilt it, the ball
     * rolls through a maze from the start to the goal, and every wall it hits
     * plays a note: the wall's place across the board picks the scale degree,
     * its height the octave, the impact the velocity. A hole sends the ball
     * back to the start.
     *
     * NEW MAZE: the next maze. CENTER: the knobs' present angles are level.
     * RESET: the ball back to the start, the clock to zero. SIZE: small,
     * medium or large, with a new maze.
     */
    class Labyrinth
    {
    public:
        Labyrinth(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Labyrinth();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);

    private:
        void buildFloor();
        void buildTexts();
        void handleKeys(const karl::sdk::Input &input);
        void readTilt(const karl::sdk::Input &input, float dt);
        void newMaze();
        void restart();
        void roll(float dt);
        void collide();
        void hitWall(Wall &wall, const osg::Vec2 &at, float speed);
        void solve();
        void fall(const osg::Vec2 &hole);
        void play(int note, int velocity, float length);
        void stopAll();
        int noteAt(const osg::Vec2 &at) const;
        void update(float dt);
        void draw();
        void drawWalls();
        void drawMarks();
        void drawBall();
        void drawSparks();
        void drawInstruments();
        void drawPlates();
        void refreshTexts();
        void refreshKeys();
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);
        float roomAround(const osg::Vec2 &at) const;
        std::string storagePath() const;
        void load();
        void save();

        const karl::sdk::Host *_host;
        Config _config;
        const std::vector<int> *_scale;
        osg::ref_ptr<osg::Group> _scene;
        // The board KARL's key bars frame, and the maze inside it, in by the
        // walls' glow.
        Area _floor{};
        Area _area{};
        std::vector<osg::Vec2> _knobs;
        TiltKnob _tiltX, _tiltY;

        Size _size = Size::MEDIUM;
        int _mazeNumber = 1;
        std::array<float, SIZE_COUNT> _best{}; // seconds, 0 = none yet
        Maze _maze;

        Phase _phase = Phase::ROLLING;
        float _phaseTime = 0;
        osg::Vec2 _ball, _velocity;
        // Where the ball went down: a hole or the goal.
        osg::Vec2 _sink;
        bool _timing = false;
        float _elapsed = 0;
        bool _newBest = false;
        float _time = 0;

        std::vector<osg::Vec2> _trail;
        std::vector<Impact> _impacts;
        std::vector<Particle> _particles;
        std::vector<Note> _queued;
        std::vector<Note> _sounding;
        float _centerFlash = 0;

        int _newKey = -1;
        int _centerKey = -1;
        int _resetKey = -1;
        int _sizeKey = -1;
        uint32_t _newColor = 0xffffffff;
        uint32_t _centerColor = 0xffffffff;
        uint32_t _resetColor = 0xffffffff;
        uint32_t _sizeColor = 0xffffffff;
        std::string _shownSizeLabel;

        Mesh _walls;
        Mesh _marks;
        Mesh _trailMesh;
        Mesh _ballMesh;
        Mesh _sparks;
        Mesh _instruments;
        Mesh _plates;
        osg::Vec2 _hudAt, _messageAt;
        osg::ref_ptr<osgText::Text> _hud;
        osg::ref_ptr<osgText::Text> _message;
        osg::ref_ptr<osgText::Text> _detail;
        std::string _shownHud;
        std::string _shownMessage;
        std::string _shownDetail;
    };
}
