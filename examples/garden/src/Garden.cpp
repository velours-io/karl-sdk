#include "Garden.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>
#include <osg/Texture2D>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>

using namespace garden;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;

    constexpr float CELL = 10.0f;
    // The gap between cells, drawn as lines over the grid.
    constexpr float GAP = 2.0f;
    // A knob's ring: from just outside the knob to halfway to the next.
    constexpr float RING_INNER = 50.0f;
    constexpr float RING_OUTER = 90.0f;
    // Where a turn draws: two cells thick, in the middle of the ring.
    constexpr float DRAW_RADII[] = {64.0f, 74.0f};
    // Knob travel before a turn draws, so jitter does not.
    constexpr float DRAW_TURN = 0.08f;
    constexpr float LABEL_DROP = 61.0f;
    constexpr float LABEL_SIZE = 12.0f;
    constexpr float STATUS_SIZE = 13.0f;
    constexpr int RING_SEGMENTS = 64;

    // Knob travel per step of an edit, in radians. Velocity and length cover
    // their range in about half a turn.
    float stepOf(Param param)
    {
        switch (param)
        {
        case Param::SPEED:
            return 0.5f;
        case Param::OCTAVE:
            return 0.6f;
        case Param::VELOCITY:
            return 0.025f;
        case Param::LENGTH:
            return 0.08f;
        case Param::CHANNEL:
            return 0.4f;
        default:
            return 0.3f;
        }
    }
    constexpr float MUTE_TURN = 0.3f;

    constexpr int MIN_OCTAVE = -3;
    constexpr int MAX_OCTAVE = 4;
    // Length in percent of a generation: up to four, for notes that ring
    // over the next ones.
    constexpr int LENGTH_STEP = 10;
    constexpr int MIN_LENGTH = 10;
    constexpr int MAX_LENGTH = 400;
    // Louder by this much for each birth over the threshold.
    constexpr int BIRTH_ACCENT = 4;

    constexpr float SEED_DENSITY = 0.22f;
    constexpr float GHOST_SECONDS = 0.5f;
    constexpr float PREVIEW_SECONDS = 0.15f;
    constexpr float CLOCK_TIMEOUT = 0.5f;
    constexpr float SAVE_DELAY = 1.0f;
    constexpr double EPSILON = 1e-6;

    // Birth and survival as bit masks of the live neighbour counts: bit n
    // set = n neighbours.
    struct Rule
    {
        const char *name;
        uint16_t birth;
        uint16_t survive;
        float hue;
    };

    constexpr uint16_t bits(std::initializer_list<int> counts)
    {
        uint16_t mask = 0;
        for (int count : counts)
        {
            mask |= static_cast<uint16_t>(1 << count);
        }
        return mask;
    }

    const Rule RULES[] = {
        {"LIFE", bits({3}), bits({2, 3}), 0.38f},
        {"HIGHLIFE", bits({3, 6}), bits({2, 3}), 0.52f},
        {"SEEDS", bits({2}), bits({}), 0.08f},
        {"DAY NIGHT", bits({3, 6, 7, 8}), bits({3, 4, 6, 7, 8}), 0.64f},
        {"MAZE", bits({3}), bits({1, 2, 3, 4, 5}), 0.80f},
        {"CORAL", bits({3}), bits({4, 5, 6, 7, 8}), 0.95f},
        {"MOVE", bits({3, 6, 8}), bits({2, 4, 5}), 0.15f},
    };
    constexpr int RULE_COUNT = sizeof(RULES) / sizeof(RULES[0]);

    struct Speed
    {
        double perBeat;
        const char *label;
    };

    const Speed SPEEDS[] = {
        {0.25, "1/1"},
        {0.5, "1/2"},
        {1, "1/4"},
        {2, "1/8"},
        {4, "1/16"},
        {8, "1/32"},
    };
    constexpr int SPEED_COUNT = sizeof(SPEEDS) / sizeof(SPEEDS[0]);
    constexpr int DEFAULT_SPEED = 3;

    const std::map<std::string, std::vector<int>> SCALES = {
        {"minor-pentatonic", {0, 3, 5, 7, 10}},
        {"major-pentatonic", {0, 2, 4, 7, 9}},
        {"major", {0, 2, 4, 5, 7, 9, 11}},
        {"minor", {0, 2, 3, 5, 7, 8, 10}},
        {"dorian", {0, 2, 3, 5, 7, 9, 10}},
        {"chromatic", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    };

    const char *const NOTE_NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    const osg::Vec4 BACKGROUND(0.02f, 0.022f, 0.03f, 1.0f);
    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 DIM(0.55f, 0.56f, 0.6f, 1.0f);
    const osg::Vec4 MUTED(0.85f, 0.25f, 0.25f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);

    osg::Vec4 hsv(float h, float s, float v)
    {
        h -= std::floor(h);
        const float i = std::floor(h * 6.0f);
        const float f = h * 6.0f - i;
        const float p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
        switch (static_cast<int>(i) % 6)
        {
        case 0:
            return {v, t, p, 1};
        case 1:
            return {q, v, p, 1};
        case 2:
            return {p, v, t, 1};
        case 3:
            return {p, q, v, 1};
        case 4:
            return {t, p, v, 1};
        default:
            return {v, p, q, 1};
        }
    }

    osg::Vec4 mix(const osg::Vec4 &a, const osg::Vec4 &b, float t)
    {
        return a + (b - a) * std::clamp(t, 0.0f, 1.0f);
    }

    osg::Vec4 faded(osg::Vec4 color, float alpha)
    {
        color.a() = alpha;
        return color;
    }

    karl::sdk::Rgb rgb(const osg::Vec4 &c)
    {
        auto byte = [](float v)
        { return static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return {byte(c.r()), byte(c.g()), byte(c.b())};
    }

    bool held(KeyState state)
    {
        return state == KeyState::PUSHED || state == KeyState::PRESSED || state == KeyState::LONG_PUSHED ||
               state == KeyState::LONG_PRESSED;
    }

    KeyState keyState(const Input &input, int key)
    {
        return key >= 0 && key < karl::sdk::KEYS ? input.key[key] : KeyState::IDLE;
    }

    osg::Vec3 around(const osg::Vec3 &center, float angle, float radius)
    {
        return center + osg::Vec3(std::cos(angle), std::sin(angle), 0) * radius;
    }

    std::string syncName(Sync sync)
    {
        return sync == Sync::MIDI ? "midi" : sync == Sync::LIVE ? "live" : "internal";
    }

    int claimed(const karl::sdk::Host *host, const char *role, int fallbackSlot, int span)
    {
        int key = karl::sdk::configKey(host, role);
        if (key < 0)
        {
            key = host->keyIndex(host, karl::sdk::Edge::BOTTOM, fallbackSlot);
        }
        host->claimKey(host, key, span);
        return key;
    }
}

void Mesh::create(GLenum mode)
{
    geometry = new osg::Geometry;
    geometry->setUseDisplayList(false);
    geometry->setDataVariance(osg::Object::DYNAMIC);
    vertices = new osg::Vec3Array;
    colors = new osg::Vec4Array;
    geometry->setVertexArray(vertices);
    geometry->setColorArray(colors, osg::Array::BIND_PER_VERTEX);
    geometry->addPrimitiveSet(new osg::DrawArrays(mode, 0, 0));
}

void Mesh::clear()
{
    vertices->clear();
    colors->clear();
}

void Mesh::add(const osg::Vec3 &vertex, const osg::Vec4 &color)
{
    vertices->push_back(vertex);
    colors->push_back(color);
}

void Mesh::commit()
{
    static_cast<osg::DrawArrays *>(geometry->getPrimitiveSet(0))->setCount(vertices->size());
    vertices->dirty();
    colors->dirty();
    geometry->dirtyBound();
}

Garden::Garden(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _speed(DEFAULT_SPEED), _sync(config.sync)
{
    auto scale = SCALES.find(config.scale);
    if (scale == SCALES.end())
    {
        host->log(host, ("Garden: unknown scale '" + config.scale + "', minor-pentatonic instead.").c_str());
        scale = SCALES.find("minor-pentatonic");
    }
    _scale = &scale->second;

    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    _columns = static_cast<int>(host->width / CELL);
    _rows = static_cast<int>(host->height / CELL);
    if (_columns < 3 || _rows < 3)
    {
        host->log(host, "Garden needs a surface of at least 30 x 30 px.");
        return;
    }
    _left = (host->width - _columns * CELL) / 2;
    _bottom = (host->height - _rows * CELL) / 2;
    const size_t count = static_cast<size_t>(_columns) * _rows;
    _alive.assign(count, 0);
    _next.assign(count, 0);
    _age.assign(count, 0);
    _born.assign(count, 0);
    _ghost.assign(count, 0.0f);

    // Every knob under the surface listens to its ring. Default notes climb
    // left to right, and two degrees a row up from the bottom.
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        Sensor sensor;
        if (!host->encoderCenter(host, encoder, &sensor.x, &sensor.y))
        {
            continue;
        }
        if (sensor.x >= 0 && sensor.y >= 0 && sensor.x <= host->width && sensor.y <= host->height)
        {
            sensor.encoder = encoder;
            _sensors.push_back(sensor);
        }
    }
    std::vector<float> xs, ys;
    for (const Sensor &sensor : _sensors)
    {
        xs.push_back(sensor.x);
        ys.push_back(sensor.y);
    }
    auto rank = [](std::vector<float> values, float value)
    {
        std::sort(values.begin(), values.end());
        values.erase(std::unique(values.begin(), values.end(), [](float a, float b)
                                 { return std::abs(a - b) < 1; }),
                     values.end());
        return static_cast<int>(std::lower_bound(values.begin(), values.end(), value - 1) - values.begin());
    };
    const int size = static_cast<int>(_scale->size());
    for (Sensor &sensor : _sensors)
    {
        host->claimEncoder(host, sensor.encoder);
        const int position = rank(xs, sensor.x) + 2 * rank(ys, sensor.y);
        sensor.degree = position % size;
        sensor.octave = std::min(position / size, MAX_OCTAVE);
        sensor.velocity = config.velocity;
        sensor.channel = config.channel;
        for (int row = 0; row < _rows; row++)
        {
            for (int column = 0; column < _columns; column++)
            {
                const float dx = _left + (column + 0.5f) * CELL - sensor.x;
                const float dy = _bottom + (row + 0.5f) * CELL - sensor.y;
                const float distance = std::sqrt(dx * dx + dy * dy);
                if (distance >= RING_INNER && distance <= RING_OUTER)
                {
                    sensor.cells.push_back(row * _columns + column);
                }
            }
        }
    }
    _ready = true;
    load();

    _play.key = claimed(host, _play.role, _play.fallbackSlot, 2);
    for (PressKey *press : {&_seed, &_clear, &_ruleKey})
    {
        press->key = claimed(host, press->role, press->fallbackSlot, 1);
    }
    setKeyLabel(_seed, "SEED");
    setKeyLabel(_clear, "CLEAR");
    _holdKeys = {
        {Param::SPEED, "speed", "SPEED", 5},
        {Param::NOTE, "note", "NOTE", 6},
        {Param::OCTAVE, "octave", "OCTAVE", 7},
        {Param::VELOCITY, "velocity", "VELOCITY", 8},
        {Param::LENGTH, "length", "LENGTH", 9},
        {Param::CHANNEL, "channel", "MIDI CH", 10},
        {Param::MUTE, "mute", "MUTE", 11},
    };
    for (HoldKey &hold : _holdKeys)
    {
        hold.key = claimed(host, hold.role, hold.fallbackSlot, 1);
        host->setLabel(host, hold.key, hold.label);
    }

    host->subscribe(host, karl::sdk::LIVE_TRANSPORT);
    host->publish(host, karl::sdk::LIVE_TRANSPORT_GET, "{}");
    host->showEncoderBackground(host, false);

    buildGrid();
    buildSensors();
    seed();
    drawCells(0);
    drawSensors();
    refreshTexts();
    refreshKeys();
}

Garden::~Garden()
{
    noteOffAll();
    if (_dirty)
    {
        save();
    }
}

// The cells as one texture, a texel each, drawn without filtering so they
// stay square; dark lines over it make the gaps.
void Garden::buildGrid()
{
    _image = new osg::Image;
    _image->allocateImage(_columns, _rows, 1, GL_RGBA, GL_UNSIGNED_BYTE);
    _image->setDataVariance(osg::Object::DYNAMIC);
    auto texture = new osg::Texture2D(_image);
    texture->setFilter(osg::Texture::MIN_FILTER, osg::Texture::NEAREST);
    texture->setFilter(osg::Texture::MAG_FILTER, osg::Texture::NEAREST);
    texture->setWrap(osg::Texture::WRAP_S, osg::Texture::CLAMP_TO_EDGE);
    texture->setWrap(osg::Texture::WRAP_T, osg::Texture::CLAMP_TO_EDGE);
    texture->setResizeNonPowerOfTwoHint(false);
    texture->setDataVariance(osg::Object::DYNAMIC);

    const float x0 = _left, y0 = _bottom, x1 = _left + _columns * CELL, y1 = _bottom + _rows * CELL;
    auto quad = new osg::Geometry;
    auto vertices = new osg::Vec3Array;
    auto coords = new osg::Vec2Array;
    for (const auto &[v, t] : {std::pair{osg::Vec3(x0, y0, 0), osg::Vec2(0, 0)}, std::pair{osg::Vec3(x1, y0, 0), osg::Vec2(1, 0)},
                               std::pair{osg::Vec3(x1, y1, 0), osg::Vec2(1, 1)}, std::pair{osg::Vec3(x0, y0, 0), osg::Vec2(0, 0)},
                               std::pair{osg::Vec3(x1, y1, 0), osg::Vec2(1, 1)}, std::pair{osg::Vec3(x0, y1, 0), osg::Vec2(0, 1)}})
    {
        vertices->push_back(v);
        coords->push_back(t);
    }
    auto white = new osg::Vec4Array;
    white->push_back(WHITE);
    quad->setVertexArray(vertices);
    quad->setTexCoordArray(0, coords);
    quad->setColorArray(white, osg::Array::BIND_OVERALL);
    quad->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLES, 0, vertices->size()));
    quad->getOrCreateStateSet()->setTextureAttributeAndModes(0, texture, osg::StateAttribute::ON);

    Mesh gaps;
    gaps.create(GL_LINES);
    for (int column = 0; column <= _columns; column++)
    {
        gaps.add(osg::Vec3(x0 + column * CELL, y0, 0), BACKGROUND);
        gaps.add(osg::Vec3(x0 + column * CELL, y1, 0), BACKGROUND);
    }
    for (int row = 0; row <= _rows; row++)
    {
        gaps.add(osg::Vec3(x0, y0 + row * CELL, 0), BACKGROUND);
        gaps.add(osg::Vec3(x1, y0 + row * CELL, 0), BACKGROUND);
    }
    gaps.commit();
    gaps.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(GAP));

    auto geode = new osg::Geode;
    geode->addDrawable(quad);
    geode->addDrawable(gaps.geometry);
    _scene->addChild(geode);
}

void Garden::buildSensors()
{
    _rings.create(GL_TRIANGLES);
    auto geode = new osg::Geode;
    geode->addDrawable(_rings.geometry);
    _scene->addChild(geode);

    for (Sensor &sensor : _sensors)
    {
        sensor.label = _host->makeText(_host, "", LABEL_SIZE, karl::sdk::Font::BOLD);
        sensor.label->setAlignment(osgText::Text::CENTER_CENTER);
        sensor.label->setBackdropType(osgText::Text::OUTLINE);
        sensor.label->setBackdropColor(osg::Vec4(0, 0, 0, 1));
        sensor.label->setPosition(osg::Vec3(sensor.x, sensor.y - LABEL_DROP, 0));
        _scene->addChild(sensor.label);
    }

    // The edges are under the key labels: the status goes in the gap between
    // the top left four knobs, or the top left corner without one.
    std::vector<float> xs, ys;
    for (const Sensor &sensor : _sensors)
    {
        xs.push_back(sensor.x);
        ys.push_back(sensor.y);
    }
    auto distinct = [](std::vector<float> &values)
    {
        std::sort(values.begin(), values.end());
        values.erase(std::unique(values.begin(), values.end(), [](float a, float b)
                                 { return std::abs(a - b) < 1; }),
                     values.end());
    };
    distinct(xs);
    distinct(ys);
    osg::Vec3 at(12, _host->height - 40, 0);
    auto alignment = osgText::Text::LEFT_CENTER;
    if (xs.size() >= 2 && ys.size() >= 2)
    {
        at = osg::Vec3((xs[0] + xs[1]) / 2, (ys[ys.size() - 1] + ys[ys.size() - 2]) / 2, 0);
        alignment = osgText::Text::CENTER_CENTER;
    }
    _status = _host->makeText(_host, "", STATUS_SIZE, karl::sdk::Font::BOLD);
    _status->setAlignment(alignment);
    _status->setBackdropType(osgText::Text::OUTLINE);
    _status->setBackdropColor(osg::Vec4(0, 0, 0, 1));
    _status->setColor(DIM);
    _status->setPosition(at);
    _scene->addChild(_status);
}

void Garden::frame(const Input &input, float dt)
{
    if (!_ready)
    {
        return;
    }
    handleKeys(input);
    handleKnobs(input);
    drawCells(dt);
    drawSensors();
    refreshTexts();
    refreshKeys();
}

void Garden::handleKeys(const Input &input)
{
    if (keyState(input, _play.key) == KeyState::PUSHED)
    {
        if (input.alt)
        {
            cycleSync();
        }
        else
        {
            pressPlay();
        }
    }
    if (keyState(input, _seed.key) == KeyState::PUSHED)
    {
        seed();
    }
    if (keyState(input, _clear.key) == KeyState::PUSHED)
    {
        clear();
    }
    if (keyState(input, _ruleKey.key) == KeyState::PUSHED)
    {
        _rule = ((_rule + (input.alt ? -1 : 1)) % RULE_COUNT + RULE_COUNT) % RULE_COUNT;
        markDirty();
    }

    _editing = input.alt ? Param::ERASE : Param::DRAW;
    for (const HoldKey &hold : _holdKeys)
    {
        if (held(keyState(input, hold.key)))
        {
            _editing = hold.param;
            break;
        }
    }
    if (_editing != Param::MUTE)
    {
        for (Sensor &sensor : _sensors)
        {
            sensor.muteToggled = false;
        }
    }
}

void Garden::handleKnobs(const Input &input)
{
    const bool drawing = _editing == Param::DRAW || _editing == Param::ERASE;
    for (Sensor &sensor : _sensors)
    {
        const int angle = input.angle[sensor.encoder];
        if (angle < 0)
        {
            continue;
        }
        const float knob = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(sensor.knob))
        {
            sensor.knob = knob;
            sensor.drawn = knob;
            continue;
        }
        const float turned = std::remainder(knob - sensor.knob, TWO_PI);
        sensor.knob = knob;

        if (drawing)
        {
            sensor.gathered = 0;
            // Draws where the knob points, along the way it turned.
            if (std::isnan(sensor.drawn))
            {
                sensor.drawn = knob;
            }
            if (std::abs(std::remainder(knob - sensor.drawn, TWO_PI)) >= DRAW_TURN)
            {
                paint(sensor, sensor.drawn, knob, _editing == Param::DRAW);
                sensor.drawn = knob;
            }
            continue;
        }
        // A held key borrows the knob: the next drawing starts from here.
        sensor.drawn = NAN;
        // Clockwise is a falling angle, and counts up.
        sensor.gathered -= turned;
        if (_editing == Param::MUTE)
        {
            if (!sensor.muteToggled && std::abs(sensor.gathered) >= MUTE_TURN)
            {
                sensor.muted = !sensor.muted;
                sensor.muteToggled = true;
                if (sensor.muted)
                {
                    noteOff(sensor);
                }
                markDirty();
            }
            continue;
        }
        const float step = stepOf(_editing);
        const int steps = static_cast<int>(sensor.gathered / step);
        if (steps != 0)
        {
            sensor.gathered -= steps * step;
            edit(sensor, _editing, steps);
        }
    }
}

// Live (or dead) cells along the knob's ring, from one angle to another,
// the short way round.
void Garden::paint(Sensor &sensor, float from, float to, bool alive)
{
    const float sweep = std::remainder(to - from, TWO_PI);
    for (float radius : DRAW_RADII)
    {
        const int steps = std::max(1, static_cast<int>(std::ceil(std::abs(sweep) * radius / (CELL * 0.5f))));
        for (int s = 0; s <= steps; s++)
        {
            const osg::Vec3 point = around(osg::Vec3(sensor.x, sensor.y, 0), from + sweep * s / steps, radius);
            const int cell = cellAt(point.x(), point.y());
            if (cell < 0)
            {
                continue;
            }
            if (alive && !_alive[cell])
            {
                _age[cell] = 0;
            }
            if (!alive && _alive[cell])
            {
                _ghost[cell] = 1.0f;
            }
            _alive[cell] = alive ? 1 : 0;
        }
    }
}

int Garden::cellAt(float x, float y) const
{
    const int column = static_cast<int>(std::floor((x - _left) / CELL));
    const int row = static_cast<int>(std::floor((y - _bottom) / CELL));
    if (column < 0 || row < 0 || column >= _columns || row >= _rows)
    {
        return -1;
    }
    return row * _columns + column;
}

void Garden::edit(Sensor &sensor, Param param, int steps)
{
    markDirty();
    if (param == Param::SPEED)
    {
        _speed = std::clamp(_speed + steps, 0, SPEED_COUNT - 1);
        // From here at the new speed, without a burst of owed generations.
        _lastStep = static_cast<long long>(std::floor(_beats * SPEEDS[_speed].perBeat));
        return;
    }
    const int size = static_cast<int>(_scale->size());
    switch (param)
    {
    case Param::NOTE:
    {
        // Past the top of the scale goes on into the next octave, and back.
        const int top = (MAX_OCTAVE - MIN_OCTAVE + 1) * size - 1;
        const int position = std::clamp((sensor.octave - MIN_OCTAVE) * size + sensor.degree + steps, 0, top);
        sensor.octave = position / size + MIN_OCTAVE;
        sensor.degree = position % size;
        break;
    }
    case Param::OCTAVE:
        sensor.octave = std::clamp(sensor.octave + steps, MIN_OCTAVE, MAX_OCTAVE);
        break;
    case Param::VELOCITY:
        sensor.velocity = std::clamp(sensor.velocity + steps, 1, 127);
        break;
    case Param::LENGTH:
        sensor.length = std::clamp(sensor.length + steps * LENGTH_STEP, MIN_LENGTH, MAX_LENGTH);
        return;
    case Param::CHANNEL:
        sensor.channel = std::clamp(sensor.channel + steps, 1, 16);
        return;
    default:
        return;
    }
    // Heard while choosing, when nothing runs.
    if (!isRunning() && !sensor.muted)
    {
        play(sensor, sensor.velocity, PREVIEW_SECONDS);
    }
}

void Garden::seed()
{
    std::random_device device;
    std::mt19937 random(device());
    std::bernoulli_distribution coin(SEED_DENSITY);
    for (size_t i = 0; i < _alive.size(); i++)
    {
        if (coin(random))
        {
            _alive[i] = 1;
            _age[i] = 0;
        }
    }
}

void Garden::clear()
{
    for (size_t i = 0; i < _alive.size(); i++)
    {
        if (_alive[i])
        {
            _ghost[i] = 1.0f;
        }
        _alive[i] = 0;
    }
    noteOffAll();
}

// One generation, wrapping at the edges.
void Garden::step()
{
    const Rule &rule = RULES[_rule];
    for (int row = 0; row < _rows; row++)
    {
        const int up = ((row + 1) % _rows) * _columns;
        const int down = ((row + _rows - 1) % _rows) * _columns;
        const int here = row * _columns;
        for (int column = 0; column < _columns; column++)
        {
            const int left = (column + _columns - 1) % _columns;
            const int right = (column + 1) % _columns;
            const int neighbours = _alive[up + left] + _alive[up + column] + _alive[up + right] + _alive[here + left] +
                                   _alive[here + right] + _alive[down + left] + _alive[down + column] + _alive[down + right];
            const int cell = here + column;
            const uint16_t mask = static_cast<uint16_t>(1 << neighbours);
            _next[cell] = _alive[cell] ? ((rule.survive & mask) != 0) : ((rule.birth & mask) != 0);
        }
    }
    for (size_t i = 0; i < _alive.size(); i++)
    {
        _born[i] = _next[i] && !_alive[i];
        if (_born[i])
        {
            _age[i] = 0;
        }
        else if (_next[i] && _age[i] < UINT16_MAX)
        {
            _age[i]++;
        }
        if (_alive[i] && !_next[i])
        {
            _ghost[i] = 1.0f;
        }
    }
    _alive.swap(_next);
}

// Each knob counts the births in its ring. Those at the threshold or over
// play, the busiest first, up to `voices` of them.
void Garden::listen()
{
    std::vector<Sensor *> playing;
    for (Sensor &sensor : _sensors)
    {
        sensor.births = 0;
        for (int cell : sensor.cells)
        {
            sensor.births += _born[cell];
        }
        if (!sensor.muted && sensor.births >= _config.threshold)
        {
            playing.push_back(&sensor);
        }
    }
    std::sort(playing.begin(), playing.end(), [](const Sensor *a, const Sensor *b)
              { return a->births > b->births; });
    if (static_cast<int>(playing.size()) > _config.voices)
    {
        playing.resize(_config.voices);
    }
    for (Sensor *sensor : playing)
    {
        const int velocity = sensor->velocity + (sensor->births - _config.threshold) * BIRTH_ACCENT;
        const float gate = std::max(0.03f, stepSeconds() * sensor->length / 100.0f);
        play(*sensor, std::clamp(velocity, 1, 127), gate);
        sensor->flash = 1.0f;
    }
}

void Garden::pressPlay()
{
    if (_sync == Sync::LIVE)
    {
        const std::string json = std::string("{\"playing\": ") + (_livePlaying ? "false" : "true") + "}";
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_SET, json.c_str());
        return;
    }
    _enabled = !_enabled;
    noteOffAll();
    if (_enabled && _sync == Sync::INTERNAL)
    {
        rewind(0);
    }
}

void Garden::cycleSync()
{
    noteOffAll();
    _enabled = false;
    _sync = _sync == Sync::INTERNAL ? Sync::MIDI : _sync == Sync::MIDI ? Sync::LIVE : Sync::INTERNAL;
    if (_sync == Sync::LIVE)
    {
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_GET, "{}");
    }
    markDirty();
}

bool Garden::isRunning() const
{
    switch (_sync)
    {
    case Sync::INTERNAL:
        return _enabled;
    case Sync::MIDI:
        return _enabled && _clockRunning;
    case Sync::LIVE:
        return _livePlaying;
    }
    return false;
}

float Garden::tempo() const
{
    switch (_sync)
    {
    case Sync::INTERNAL:
        return _config.bpm;
    case Sync::MIDI:
        return 60.0f / (_clockTickSeconds * 24.0f);
    case Sync::LIVE:
        return _liveTempo;
    }
    return _config.bpm;
}

float Garden::stepSeconds() const
{
    return 60.0f / std::max(20.0f, tempo()) / static_cast<float>(SPEEDS[_speed].perBeat);
}

void Garden::rewind(double beats)
{
    _beats = beats - EPSILON;
    _lastStep = static_cast<long long>(std::floor(_beats * SPEEDS[_speed].perBeat));
}

void Garden::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    for (Sensor &sensor : _sensors)
    {
        sensor.flash = std::max(0.0f, sensor.flash - dt * 4.0f);
        if (sensor.sounding >= 0)
        {
            sensor.gateLeft -= dt;
            if (sensor.gateLeft <= 0)
            {
                noteOff(sensor);
            }
        }
    }
    _beatFlash = std::max(0.0f, _beatFlash - dt * 6.0f);
    if (_dirty)
    {
        _saveIn -= dt;
        if (_saveIn <= 0)
        {
            save();
        }
    }
    advance(dt);
}

void Garden::advance(float dt)
{
    const double before = _beats;
    switch (_sync)
    {
    case Sync::INTERNAL:
        if (_enabled)
        {
            _beats += dt * _config.bpm / 60.0;
        }
        break;
    case Sync::LIVE:
        if (_livePlaying)
        {
            _beats += dt * _liveTempo / 60.0;
        }
        break;
    case Sync::MIDI:
        if (!_clockRunning)
        {
            break;
        }
        _sinceClockTick += dt;
        if (_sinceClockTick > CLOCK_TIMEOUT)
        {
            _clockRunning = false;
            noteOffAll();
            break;
        }
        _beats = _tickBeats + std::min(_sinceClockTick / _clockTickSeconds, 0.999f) / 24.0;
        break;
    }
    const long long now = static_cast<long long>(std::floor(_beats * SPEEDS[_speed].perBeat));
    if (!isRunning() || now <= _lastStep)
    {
        _lastStep = std::min(_lastStep, now);
        if (!isRunning())
        {
            _lastStep = now;
        }
        return;
    }
    if (std::floor(_beats) > std::floor(before))
    {
        _beatFlash = 1.0f;
    }
    // One generation however many steps went by: a stall skips, it does not
    // race.
    _lastStep = now;
    step();
    listen();
}

void Garden::play(Sensor &sensor, int velocity, float seconds)
{
    noteOff(sensor);
    sensor.sounding = noteOf(sensor);
    sensor.soundingChannel = sensor.channel;
    sensor.gateLeft = seconds;
    _host->sendNote(_host, _config.port, sensor.channel, sensor.sounding, velocity);
}

void Garden::noteOff(Sensor &sensor)
{
    if (sensor.sounding < 0)
    {
        return;
    }
    _host->sendNote(_host, _config.port, sensor.soundingChannel, sensor.sounding, 0);
    sensor.sounding = -1;
}

void Garden::noteOffAll()
{
    for (Sensor &sensor : _sensors)
    {
        noteOff(sensor);
    }
}

int Garden::noteOf(const Sensor &sensor) const
{
    const int note = _config.root + 12 * sensor.octave + (*_scale)[sensor.degree];
    return std::clamp(note, 0, 127);
}

void Garden::clock(int tick)
{
    if (!_ready || _sync != Sync::MIDI)
    {
        return;
    }
    if (tick == 0)
    {
        _clockRunning = true;
        _lastClockTick = 0;
        _sinceClockTick = 0;
        _tickBeats = -1.0 / 24.0;
        noteOffAll();
        rewind(_tickBeats + EPSILON);
        return;
    }
    if (tick < 0)
    {
        _clockRunning = false;
        noteOffAll();
        return;
    }
    if (_clockRunning && tick > _lastClockTick && _sinceClockTick > 0 && _sinceClockTick < CLOCK_TIMEOUT)
    {
        const float measured = _sinceClockTick / (tick - _lastClockTick);
        _clockTickSeconds += (measured - _clockTickSeconds) * 0.1f;
    }
    _tickBeats = (tick - 1) / 24.0;
    if (!_clockRunning)
    {
        _clockRunning = true;
        _beats = _tickBeats;
        _lastStep = static_cast<long long>(std::floor(_beats * SPEEDS[_speed].perBeat));
    }
    _lastClockTick = tick;
    _sinceClockTick = 0;
}

void Garden::event(const std::string &name, const std::string &json)
{
    if (name != karl::sdk::LIVE_TRANSPORT)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(json, nullptr, false);
    if (!data.is_object())
    {
        return;
    }
    _liveConnected = data.value("connected", false);
    _liveTempo = data.value("tempo", _liveTempo);
    const bool playing = _liveConnected && data.value("playing", false);
    const bool started = playing && !_livePlaying;
    const bool stopped = !playing && _livePlaying;
    _livePlaying = playing;
    if (_sync != Sync::LIVE)
    {
        return;
    }
    if (stopped)
    {
        noteOffAll();
    }
    if (started)
    {
        rewind(data.value("beats", 0.0));
    }
}

void Garden::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Garden::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

// The settings, not the cells: a garden grows again from a fresh seed.
void Garden::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Garden: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    const std::string rule = data.value("rule", std::string());
    for (int i = 0; i < RULE_COUNT; i++)
    {
        if (rule == RULES[i].name)
        {
            _rule = i;
        }
    }
    _speed = std::clamp(data.value("speed", _speed), 0, SPEED_COUNT - 1);
    const std::string sync = data.value("sync", std::string());
    if (sync == "internal" || sync == "midi" || sync == "live")
    {
        _sync = sync == "midi" ? Sync::MIDI : sync == "live" ? Sync::LIVE : Sync::INTERNAL;
    }
    if (!data.contains("knobs") || !data["knobs"].is_array())
    {
        return;
    }
    const auto &knobs = data["knobs"];
    const int size = static_cast<int>(_scale->size());
    for (size_t i = 0; i < knobs.size() && i < _sensors.size(); i++)
    {
        if (!knobs[i].is_object())
        {
            continue;
        }
        Sensor &sensor = _sensors[i];
        // Version 1 had no octave: its degree ran on up the octaves.
        const int degree = std::max(0, knobs[i].value("degree", sensor.degree));
        sensor.degree = degree % size;
        sensor.octave = std::clamp(knobs[i].value("octave", degree / size), MIN_OCTAVE, MAX_OCTAVE);
        sensor.velocity = std::clamp(knobs[i].value("velocity", sensor.velocity), 1, 127);
        sensor.length = std::clamp(knobs[i].value("length", sensor.length), MIN_LENGTH, MAX_LENGTH);
        sensor.channel = std::clamp(knobs[i].value("channel", sensor.channel), 1, 16);
        sensor.muted = knobs[i].value("muted", sensor.muted);
    }
}

void Garden::save()
{
    _dirty = false;
    nlohmann::json knobs = nlohmann::json::array();
    for (const Sensor &sensor : _sensors)
    {
        knobs.push_back({{"degree", sensor.degree},
                         {"octave", sensor.octave},
                         {"velocity", sensor.velocity},
                         {"length", sensor.length},
                         {"channel", sensor.channel},
                         {"muted", sensor.muted}});
    }
    const nlohmann::json data = {
        {"version", 2}, {"rule", RULES[_rule].name}, {"speed", _speed}, {"sync", syncName(_sync)}, {"knobs", knobs}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Garden: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Garden: could not save " + path + ": " + error.message()).c_str());
    }
}

// Newborn cells near white, growing into the rule's colour and darkening
// with age; the dead leave a short afterglow.
void Garden::drawCells(float dt)
{
    const float hue = RULES[_rule].hue;
    const osg::Vec4 young = hsv(hue, 0.25f, 1.0f);
    const osg::Vec4 grown = hsv(hue, 0.7f, 0.85f);
    const osg::Vec4 old = hsv(hue + 0.06f, 0.75f, 0.35f);
    const osg::Vec4 glow = hsv(hue, 0.8f, 0.3f);
    // Stopped, everything a little dimmer.
    const float presence = isRunning() ? 1.0f : 0.7f;

    unsigned char *pixels = _image->data();
    for (size_t i = 0; i < _alive.size(); i++)
    {
        osg::Vec4 color = BACKGROUND;
        if (_alive[i])
        {
            const float age = _age[i];
            color = age < 3 ? mix(young, grown, age / 3.0f) : mix(grown, old, (age - 3) / 30.0f);
            color = mix(BACKGROUND, color, presence);
        }
        else if (_ghost[i] > 0)
        {
            _ghost[i] = std::max(0.0f, _ghost[i] - dt / GHOST_SECONDS);
            color = mix(BACKGROUND, glow, _ghost[i]);
        }
        const karl::sdk::Rgb c = rgb(color);
        pixels[i * 4 + 0] = c.r;
        pixels[i * 4 + 1] = c.g;
        pixels[i * 4 + 2] = c.b;
        pixels[i * 4 + 3] = 255;
    }
    _image->dirty();
}

// A thin circle at the edge of each ring, lit in the note's colour when the
// knob plays, red when muted.
void Garden::drawSensors()
{
    _rings.clear();
    for (const Sensor &sensor : _sensors)
    {
        const osg::Vec3 center(sensor.x, sensor.y, 0);
        const osg::Vec4 hue = hsv((noteOf(sensor) % 12) / 12.0f, 0.65f, 1.0f);
        const osg::Vec4 color = sensor.muted ? faded(MUTED, 0.45f) : faded(mix(hue, WHITE, sensor.flash * 0.5f), 0.18f + 0.8f * sensor.flash);
        const float inner = RING_OUTER - 1.5f - 2.5f * sensor.flash;
        const float outer = RING_OUTER + 1.5f + 2.5f * sensor.flash;
        for (int s = 0; s < RING_SEGMENTS; s++)
        {
            const float a0 = TWO_PI * s / RING_SEGMENTS, a1 = TWO_PI * (s + 1) / RING_SEGMENTS;
            _rings.add(around(center, a0, inner), color);
            _rings.add(around(center, a0, outer), color);
            _rings.add(around(center, a1, outer), color);
            _rings.add(around(center, a0, inner), color);
            _rings.add(around(center, a1, outer), color);
            _rings.add(around(center, a1, inner), color);
        }
    }
    _rings.commit();
}

void Garden::refreshTexts()
{
    for (Sensor &sensor : _sensors)
    {
        const std::string text = labelOf(sensor);
        if (text != sensor.shownLabel)
        {
            sensor.shownLabel = text;
            sensor.label->setText(text, osgText::String::ENCODING_UTF8);
        }
        sensor.label->setColor(sensor.muted ? MUTED : TEXT);
    }

    const int bpm = static_cast<int>(std::lround(tempo()));
    std::string clock;
    switch (_sync)
    {
    case Sync::INTERNAL:
        clock = std::to_string(bpm) + " BPM";
        break;
    case Sync::MIDI:
        clock = _clockRunning ? "MIDI " + std::to_string(bpm) : "MIDI --";
        break;
    case Sync::LIVE:
        clock = _liveConnected ? "LIVE " + std::to_string(bpm) : "LIVE --";
        break;
    }
    const std::string status = std::string(RULES[_rule].name) + "\n" + SPEEDS[_speed].label + "  " + clock;
    if (status != _shownStatus)
    {
        _shownStatus = status;
        _status->setText(status, osgText::String::ENCODING_UTF8);
    }
    _status->setColor(_editing == Param::SPEED ? TEXT : DIM);
}

// Nothing over the cells, except what a held key edits, and MUTED.
std::string Garden::labelOf(const Sensor &sensor) const
{
    const int note = noteOf(sensor);
    const std::string name = std::string(NOTE_NAMES[note % 12]) + std::to_string(note / 12 - 1);
    switch (_editing)
    {
    case Param::NOTE:
    case Param::OCTAVE:
        return sensor.muted ? "MUTED" : name;
    case Param::VELOCITY:
        return "VEL " + std::to_string(sensor.velocity);
    case Param::LENGTH:
        return "LEN " + std::to_string(sensor.length) + "%";
    case Param::CHANNEL:
        return "CH " + std::to_string(sensor.channel);
    case Param::MUTE:
        return sensor.muted ? "MUTED" : name;
    default:
        return sensor.muted ? "MUTED" : "";
    }
}

void Garden::refreshKeys()
{
    const bool waiting = _sync == Sync::MIDI && _enabled && !_clockRunning;
    std::string playLabel = isRunning() ? "STOP" : waiting ? "WAITING" : "PLAY";
    if (_sync == Sync::LIVE && !_liveConnected)
    {
        playLabel = "NO LIVE";
    }
    setKeyLabel(_play, playLabel);
    const osg::Vec4 playColor = isRunning() ? mix(GREEN, WHITE, _beatFlash) : waiting ? AMBER : IDLE_KEY;
    setKeyColor(_play.key, rgb(playColor), _play.shownColor);

    setKeyLabel(_ruleKey, RULES[_rule].name);
    setKeyColor(_ruleKey.key, rgb(hsv(RULES[_rule].hue, 0.7f, 0.9f)), _ruleKey.shownColor);
    setKeyColor(_seed.key, rgb(IDLE_KEY), _seed.shownColor);
    setKeyColor(_clear.key, rgb(IDLE_KEY), _clear.shownColor);
    for (HoldKey &hold : _holdKeys)
    {
        const osg::Vec4 lit = hold.param == Param::MUTE ? AMBER : WHITE;
        setKeyColor(hold.key, rgb(_editing == hold.param ? lit : IDLE_KEY), hold.shownColor);
    }
}

void Garden::setKeyLabel(PressKey &press, const std::string &label)
{
    if (label == press.shownLabel)
    {
        return;
    }
    press.shownLabel = label;
    _host->setLabel(_host, press.key, label.c_str());
}

// Only on a change: a key's color is also its LED.
void Garden::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}
