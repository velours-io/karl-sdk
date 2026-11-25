#include "Gestures.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace gestures;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;
    constexpr float TOP = PI / 2;

    // Around each knob, inside its 188 x 189 px square: the knob covers
    // 48 px, the value arc hugs it, the loop's ring goes from the floor
    // (value 0) to the ceiling (127), bar ticks sit just outside, and the
    // readout goes under it, in the band between two rows of rings.
    constexpr float ARC_INNER = 50.0f;
    constexpr float ARC_OUTER = 54.0f;
    constexpr float FLOOR_RADIUS = 57.0f;
    constexpr float CEILING_RADIUS = 80.0f;
    constexpr float EMPTY_RADIUS = (FLOOR_RADIUS + CEILING_RADIUS) / 2;
    constexpr float TICK_INNER = 83.0f;
    constexpr float TICK_OUTER = 87.0f;
    constexpr float DOT_RADIUS = 4.5f;
    constexpr float HALO_RADIUS = 10.0f;
    constexpr float GLOW_WIDTH = 4.0f;
    constexpr float LABEL_DROP = 89.0f;
    constexpr float LABEL_SIZE = 12.0f;
    constexpr float TITLE_SIZE = 13.0f;
    constexpr float PANEL_INSET = 6.0f;
    constexpr int RING_SEGMENTS = 192;
    constexpr int ARC_SEGMENTS = 64;
    constexpr int DASHES = 24;
    constexpr int DISC_SEGMENTS = 16;

    // Half a turn covers 0..127.
    constexpr float VALUE_STEP = PI / 127.0f;
    constexpr float LENGTH_TURN = 0.35f;
    constexpr float CLEAR_TURN = 0.3f;

    // A hand off the knob this long gives the lane back to its loop.
    constexpr float RELEASE_SECONDS = 0.5f;
    constexpr float CLOCK_TIMEOUT = 0.5f;
    constexpr float SAVE_DELAY = 1.0f;
    constexpr double BEATS_PER_BAR = 4.0;
    constexpr int SLOTS_PER_BEAT = 96;

    const int LENGTHS[] = {1, 2, 4, 8}; // bars
    constexpr int LENGTH_COUNT = sizeof(LENGTHS) / sizeof(LENGTHS[0]);

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 DIM_TEXT(0.62f, 0.63f, 0.66f, 1.0f);
    const osg::Vec4 REFERENCE(0.40f, 0.41f, 0.45f, 1.0f);
    const osg::Vec4 RED(1.0f, 0.22f, 0.20f, 1.0f);
    const osg::Vec4 DARK_RED(0.45f, 0.06f, 0.05f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);
    const osg::Vec4 PANEL(0.03f, 0.032f, 0.045f, 1.0f);
    const osg::Vec4 PANEL_EDGE(0.16f, 0.17f, 0.2f, 1.0f);
    const osg::Vec4 TITLE(0.55f, 0.56f, 0.6f, 1.0f);

    osg::Vec4 hsv(float h, float s, float v)
    {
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

    double fractional(double value)
    {
        return value - std::floor(value);
    }

    // A slot of the song (negative before a MIDI clock's downbeat) in a loop
    // of `size` slots.
    long long wrap(long long slot, long long size)
    {
        return ((slot % size) + size) % size;
    }

    osg::Vec3 around(const osg::Vec3 &center, float angle, float radius)
    {
        return center + osg::Vec3(std::cos(angle), std::sin(angle), 0) * radius;
    }

    // Clockwise from 12 o'clock, `turn` 0..1 of the way round.
    float angleOfTurn(double turn)
    {
        return TOP - TWO_PI * static_cast<float>(turn);
    }

    float radiusOf(float value)
    {
        return FLOOR_RADIUS + (CEILING_RADIUS - FLOOR_RADIUS) * value / 127.0f;
    }

    int slotsOf(int length)
    {
        return LENGTHS[length] * static_cast<int>(BEATS_PER_BAR) * SLOTS_PER_BEAT;
    }

    std::string barsLabel(int length)
    {
        return std::to_string(LENGTHS[length]) + (LENGTHS[length] == 1 ? " BAR" : " BARS");
    }

    // The internal clock: seconds since the first Gestures asked, shared by
    // every Gestures in KARL, so their bars line up.
    double sharedSeconds()
    {
        static const auto start = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    std::string syncName(Sync sync)
    {
        return sync == Sync::MIDI ? "midi" : sync == Sync::LIVE ? "live" : "internal";
    }

    // "keys" names the key, else the top row: KARL's page links are on the
    // bottom one.
    int claimed(const karl::sdk::Host *host, const char *role, int fallbackSlot, int span)
    {
        int key = karl::sdk::configKey(host, role);
        if (key < 0)
        {
            key = host->keyIndex(host, karl::sdk::Edge::TOP, fallbackSlot);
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

Gestures::Gestures(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _sync(config.sync)
{
    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    // Every knob under the surface is a lane: top row first, then left to
    // right.
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        Lane lane;
        if (!host->encoderCenter(host, encoder, &lane.x, &lane.y))
        {
            continue;
        }
        if (lane.x >= 0 && lane.y >= 0 && lane.x <= host->width && lane.y <= host->height)
        {
            lane.encoder = encoder;
            _lanes.push_back(lane);
        }
    }
    if (_lanes.empty())
    {
        host->log(host, "Gestures needs a surface over at least one knob (link and span, or x, y, width, height).");
        return;
    }
    std::sort(_lanes.begin(), _lanes.end(), [](const Lane &a, const Lane &b)
              { return std::abs(a.y - b.y) > 1 ? a.y > b.y : a.x < b.x; });

    // One CC each, all of them in 0..127. Hues from yellow round to violet:
    // red is for recording.
    const int count = static_cast<int>(_lanes.size());
    const int ccBase = std::clamp(config.ccBase, 0, 128 - count);
    for (int i = 0; i < count; i++)
    {
        Lane &lane = _lanes[i];
        host->claimEncoder(host, lane.encoder);
        lane.cc = ccBase + i;
        lane.hue = hsv(0.13f + 0.72f * i / std::max(1, count - 1), 0.6f, 1.0f);
        lane.value = 64;
        lane.written = lane.value;
    }
    _ready = true;
    load();

    _play.key = claimed(host, _play.role, _play.fallbackSlot, 2);
    for (PressKey *press : {&_rec, &_clear, &_lengthKey})
    {
        press->key = claimed(host, press->role, press->fallbackSlot, 1);
    }
    setKeyLabel(_rec, "REC");
    setKeyLabel(_clear, "CLEAR");

    host->subscribe(host, karl::sdk::LIVE_TRANSPORT);
    host->publish(host, karl::sdk::LIVE_TRANSPORT_GET, "{}");
    host->showEncoderBackground(host, false);

    buildPanel();
    auto geode = new osg::Geode;
    _fills.create(GL_TRIANGLES);
    _thin.create(GL_LINES);
    _thin.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(1.0f));
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(2.0f));
    _dots.create(GL_TRIANGLES);
    geode->addDrawable(_fills.geometry);
    geode->addDrawable(_thin.geometry);
    geode->addDrawable(_lines.geometry);
    geode->addDrawable(_dots.geometry);
    _scene->addChild(geode);

    for (Lane &lane : _lanes)
    {
        lane.label = host->makeText(host, "", LABEL_SIZE, karl::sdk::Font::BOLD);
        lane.label->setAlignment(osgText::Text::CENTER_CENTER);
        lane.label->setBackdropType(osgText::Text::OUTLINE);
        lane.label->setBackdropColor(osg::Vec4(0, 0, 0, 1));
        lane.label->setPosition(osg::Vec3(lane.x, lane.y - LABEL_DROP, 0));
        _scene->addChild(lane.label);
    }
    draw();
    refreshTexts();
    refreshKeys();
}

Gestures::~Gestures()
{
    if (_dirty)
    {
        save();
    }
}

// A dark panel over the surface. The name and the tempo go in the gaps
// between four knobs, on the line of the top row's readouts.
void Gestures::buildPanel()
{
    const float x0 = PANEL_INSET, y0 = PANEL_INSET;
    const float x1 = _host->width - PANEL_INSET, y1 = _host->height - PANEL_INSET;

    Mesh panel;
    panel.create(GL_TRIANGLES);
    for (const auto &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0),
                          osg::Vec3(x0, y0, 0), osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0)})
    {
        panel.add(v, PANEL);
    }
    panel.commit();
    Mesh edge;
    edge.create(GL_LINE_LOOP);
    for (const auto &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0)})
    {
        edge.add(v, PANEL_EDGE);
    }
    edge.commit();

    auto geode = new osg::Geode;
    geode->addDrawable(panel.geometry);
    geode->addDrawable(edge.geometry);
    _scene->addChild(geode);

    std::vector<float> xs, ys;
    for (const Lane &lane : _lanes)
    {
        xs.push_back(lane.x);
        ys.push_back(lane.y);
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

    // A single row or column has no gap: the top corners then.
    osg::Vec3 titleAt(x0 + 10, y1 - 14, 0), statusAt(x1 - 10, y1 - 14, 0);
    auto titleAlign = osgText::Text::LEFT_CENTER, statusAlign = osgText::Text::RIGHT_CENTER;
    if (xs.size() >= 2 && ys.size() >= 2)
    {
        const size_t n = xs.size();
        const float lineY = ys.back() - LABEL_DROP;
        const float stack = n == 2 ? 16.0f : 0.0f;
        titleAt = osg::Vec3((xs[0] + xs[1]) / 2, lineY + stack, 0);
        statusAt = osg::Vec3((xs[n - 2] + xs[n - 1]) / 2, lineY - stack, 0);
        titleAlign = statusAlign = osgText::Text::CENTER_CENTER;
    }

    _title = _host->makeText(_host, "", TITLE_SIZE, karl::sdk::Font::BOLD);
    _title->setAlignment(titleAlign);
    _title->setPosition(titleAt);
    _scene->addChild(_title);

    _status = _host->makeText(_host, "", TITLE_SIZE, karl::sdk::Font::BOLD);
    _status->setAlignment(statusAlign);
    _status->setColor(TITLE);
    _status->setPosition(statusAt);
    _scene->addChild(_status);
}

void Gestures::frame(const Input &input, float)
{
    if (!_ready)
    {
        return;
    }
    handleKeys(input);
    handleKnobs(input);
    draw();
    refreshTexts();
    refreshKeys();
}

void Gestures::handleKeys(const Input &input)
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

    if (keyState(input, _rec.key) == KeyState::PUSHED)
    {
        _armed = !_armed;
        if (!_armed)
        {
            finishRecordings();
        }
    }

    const KeyState clear = keyState(input, _clear.key);
    if (clear == KeyState::PUSHED && input.alt)
    {
        for (Lane &lane : _lanes)
        {
            clearLane(lane);
        }
    }

    const KeyState length = keyState(input, _lengthKey.key);
    if (length == KeyState::PUSHED)
    {
        _lengthTurned = false;
    }
    // A press without a turn: every lane to the next length.
    if (length == KeyState::RELEASED && !_lengthTurned)
    {
        const int next = (_lanes.front().length + 1) % LENGTH_COUNT;
        for (Lane &lane : _lanes)
        {
            setLength(lane, next);
        }
    }

    // What the knobs did towards a value is not carried into an edit, or
    // back.
    const bool clearHeld = held(clear);
    const bool lengthHeld = held(length) && !clearHeld;
    if (clearHeld != _clearHeld || lengthHeld != _lengthHeld)
    {
        for (Lane &lane : _lanes)
        {
            lane.gathered = 0;
            lane.cleared = false;
        }
    }
    _clearHeld = clearHeld;
    _lengthHeld = lengthHeld;
}

void Gestures::handleKnobs(const Input &input)
{
    for (Lane &lane : _lanes)
    {
        const int angle = input.angle[lane.encoder];
        if (angle < 0)
        {
            continue;
        }
        const float knob = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(lane.knob))
        {
            lane.knob = knob;
            continue;
        }
        // Clockwise is a falling angle, and counts up. Gathered, so jitter
        // cancels out.
        lane.gathered -= std::remainder(knob - lane.knob, TWO_PI);
        lane.knob = knob;

        if (_clearHeld)
        {
            if (!lane.cleared && std::abs(lane.gathered) >= CLEAR_TURN)
            {
                clearLane(lane);
                lane.cleared = true;
            }
            continue;
        }
        if (_lengthHeld)
        {
            const int steps = static_cast<int>(lane.gathered / LENGTH_TURN);
            if (steps != 0)
            {
                lane.gathered -= steps * LENGTH_TURN;
                setLength(lane, std::clamp(lane.length + steps, 0, LENGTH_COUNT - 1));
                _lengthTurned = true;
            }
            continue;
        }
        const int steps = static_cast<int>(lane.gathered / VALUE_STEP);
        if (steps != 0)
        {
            lane.gathered -= steps * VALUE_STEP;
            turn(lane, steps);
        }
    }
}

void Gestures::turn(Lane &lane, int steps)
{
    const int value = std::clamp(lane.value + steps, 0, 127);
    if (value == lane.value)
    {
        return;
    }
    // A first touch with REC armed starts the loop: the whole of it holds
    // the value the knob left, until the hand writes over it.
    if (_armed && isRunning() && lane.state == LaneState::EMPTY)
    {
        lane.values.assign(slotsOf(lane.length), static_cast<uint8_t>(lane.value));
        lane.state = LaneState::RECORDING;
        lane.written = lane.value;
        lane.sinceTouch = 0;
        markDirty();
    }
    lane.value = value;
    lane.idle = 0;
    lane.moved = true;
    send(lane);
}

// Longer repeats the loop, shorter keeps its start.
void Gestures::setLength(Lane &lane, int length)
{
    if (length == lane.length)
    {
        return;
    }
    if (!lane.values.empty())
    {
        std::vector<uint8_t> values(slotsOf(length));
        for (size_t i = 0; i < values.size(); i++)
        {
            values[i] = lane.values[i % lane.values.size()];
        }
        lane.values = std::move(values);
    }
    lane.length = length;
    markDirty();
}

void Gestures::clearLane(Lane &lane)
{
    if (lane.state == LaneState::EMPTY)
    {
        return;
    }
    lane.state = LaneState::EMPTY;
    lane.values.clear();
    lane.sinceTouch = 0;
    markDirty();
}

void Gestures::finishRecordings()
{
    for (Lane &lane : _lanes)
    {
        if (lane.state == LaneState::RECORDING)
        {
            lane.state = LaneState::LOOPED;
        }
    }
}

void Gestures::pressPlay()
{
    if (_sync == Sync::LIVE)
    {
        const std::string json = std::string("{\"playing\": ") + (_livePlaying ? "false" : "true") + "}";
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_SET, json.c_str());
        return;
    }
    // The clock runs on: starting joins it where it is, on the same bars as
    // any other Gestures already playing.
    _enabled = !_enabled;
}

void Gestures::cycleSync()
{
    _enabled = false;
    _sync = _sync == Sync::INTERNAL ? Sync::MIDI : _sync == Sync::MIDI ? Sync::LIVE : Sync::INTERNAL;
    if (_sync == Sync::LIVE)
    {
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_GET, "{}");
    }
    markDirty();
}

bool Gestures::isRunning() const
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

float Gestures::tempo() const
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

// The next tick plays and writes from the slot at `beats` on.
void Gestures::rewind(double beats)
{
    _beats = beats;
    _slot = static_cast<long long>(std::floor(_beats * SLOTS_PER_BEAT)) - 1;
}

void Gestures::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    _pulse += dt;
    if (_dirty)
    {
        _saveIn -= dt;
        if (_saveIn <= 0)
        {
            save();
        }
    }
    advance(dt);

    const long long now = static_cast<long long>(std::floor(_beats * SLOTS_PER_BEAT));
    if (!isRunning())
    {
        finishRecordings();
    }
    else if (now > _slot)
    {
        play(_slot, now);
    }
    _slot = now;
    for (Lane &lane : _lanes)
    {
        lane.idle += dt;
        lane.moved = false;
    }
}

void Gestures::advance(float dt)
{
    switch (_sync)
    {
    case Sync::INTERNAL:
        _beats = sharedSeconds() * _config.bpm / 60.0;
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
        // A host that pauses sends no Stop: silence is the only sign.
        _sinceClockTick += dt;
        if (_sinceClockTick > CLOCK_TIMEOUT)
        {
            _clockRunning = false;
            break;
        }
        // Up to, never onto, the next tick.
        _beats = _tickBeats + std::min(_sinceClockTick / _clockTickSeconds, 0.999f) / 24.0;
        break;
    }
}

// The slots after `from` up to `to`: each lane writes, holds what the hand
// gives, or plays its loop.
void Gestures::play(long long from, long long to)
{
    for (Lane &lane : _lanes)
    {
        if (lane.state == LaneState::EMPTY)
        {
            continue;
        }
        if (lane.state == LaneState::RECORDING)
        {
            lane.sinceTouch = lane.moved ? 0 : lane.sinceTouch + (to - from);
            if (lane.sinceTouch >= static_cast<long long>(lane.values.size()))
            {
                lane.state = LaneState::LOOPED;
            }
        }
        if (writing(lane))
        {
            write(lane, from, to);
            continue;
        }
        if (punched(lane))
        {
            lane.written = lane.value;
            continue;
        }
        lane.value = lane.values[wrap(to, static_cast<long long>(lane.values.size()))];
        lane.written = lane.value;
        send(lane);
    }
}

// A straight line from the value at the last written slot to the knob's now,
// so a fast turn leaves no steps between frames.
void Gestures::write(Lane &lane, long long from, long long to)
{
    const long long size = static_cast<long long>(lane.values.size());
    const long long count = std::min(to - from, size);
    for (long long i = 1; i <= count; i++)
    {
        const float t = static_cast<float>(i) / count;
        const float value = lane.written + (lane.value - lane.written) * t;
        lane.values[wrap(to - count + i, size)] = static_cast<uint8_t>(std::lround(value));
    }
    lane.written = lane.value;
    markDirty();
}

void Gestures::send(Lane &lane)
{
    if (lane.value == lane.sent)
    {
        return;
    }
    lane.sent = lane.value;
    _host->sendCC(_host, _config.port, _config.channel, lane.cc, lane.value);
}

// A hand on a recording lane, or on a looped one with REC armed (overdub).
// Without a hand, the lane plays what it holds: the first pass's untouched
// slots keep the value it started from.
bool Gestures::writing(const Lane &lane) const
{
    if (!isRunning() || lane.idle >= RELEASE_SECONDS)
    {
        return false;
    }
    return lane.state == LaneState::RECORDING || (lane.state == LaneState::LOOPED && _armed);
}

// Red on screen: writing, or recording and waiting for a hand.
bool Gestures::glowing(const Lane &lane) const
{
    return writing(lane) || lane.state == LaneState::RECORDING;
}

// A hand on a looped lane without REC: it plays the knob, the loop waits.
bool Gestures::punched(const Lane &lane) const
{
    return lane.state == LaneState::LOOPED && !_armed && lane.idle < RELEASE_SECONDS;
}

void Gestures::clock(int tick)
{
    if (!_ready || _sync != Sync::MIDI)
    {
        return;
    }
    if (tick == 0)
    {
        // Start: the downbeat is the first tick that follows.
        _clockRunning = true;
        _lastClockTick = 0;
        _sinceClockTick = 0;
        _tickBeats = -1.0 / 24.0;
        rewind(_tickBeats);
        return;
    }
    if (tick < 0)
    {
        _clockRunning = false;
        return;
    }
    if (_clockRunning && tick > _lastClockTick && _sinceClockTick > 0 && _sinceClockTick < CLOCK_TIMEOUT)
    {
        const float measured = _sinceClockTick / (tick - _lastClockTick);
        _clockTickSeconds += (measured - _clockTickSeconds) * 0.1f;
    }
    // Tick 1 is the downbeat.
    _tickBeats = (tick - 1) / 24.0;
    if (!_clockRunning)
    {
        // A Continue, or a clock already running: from here.
        _clockRunning = true;
        _beats = _tickBeats;
        _slot = static_cast<long long>(std::floor(_beats * SLOTS_PER_BEAT));
    }
    _lastClockTick = tick;
    _sinceClockTick = 0;
}

void Gestures::event(const std::string &name, const std::string &json)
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
    _livePlaying = playing;
    if (_sync == Sync::LIVE && started)
    {
        // On Live's bars, from its song position.
        rewind(data.value("beats", 0.0));
    }
}

void Gestures::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Gestures::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

// A loop whose size does not match its length is dropped: the lane keeps
// its length and starts empty.
void Gestures::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object() || !data.contains("lanes") || !data["lanes"].is_array())
    {
        _host->log(_host, ("Gestures: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    const auto &saved = data["lanes"];
    for (size_t i = 0; i < saved.size() && i < _lanes.size(); i++)
    {
        if (!saved[i].is_object())
        {
            continue;
        }
        Lane &lane = _lanes[i];
        const int bars = saved[i].value("bars", LENGTHS[lane.length]);
        const int *found = std::find(LENGTHS, LENGTHS + LENGTH_COUNT, bars);
        lane.length = found == LENGTHS + LENGTH_COUNT ? lane.length : static_cast<int>(found - LENGTHS);
        lane.value = std::clamp(saved[i].value("value", lane.value), 0, 127);
        lane.written = lane.value;
        if (!saved[i].contains("values") || !saved[i]["values"].is_array() ||
            saved[i]["values"].size() != static_cast<size_t>(slotsOf(lane.length)))
        {
            continue;
        }
        lane.values.clear();
        for (const auto &value : saved[i]["values"])
        {
            lane.values.push_back(static_cast<uint8_t>(std::clamp(value.is_number_integer() ? value.get<int>() : 0, 0, 127)));
        }
        lane.state = LaneState::LOOPED;
    }
    const std::string sync = data.value("sync", std::string());
    if (sync == "internal" || sync == "midi" || sync == "live")
    {
        _sync = sync == "midi" ? Sync::MIDI : sync == "live" ? Sync::LIVE : Sync::INTERNAL;
    }
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Gestures::save()
{
    _dirty = false;
    nlohmann::json lanes = nlohmann::json::array();
    for (const Lane &lane : _lanes)
    {
        nlohmann::json saved = {{"bars", LENGTHS[lane.length]}, {"value", lane.value}};
        if (lane.state != LaneState::EMPTY)
        {
            saved["values"] = lane.values;
        }
        lanes.push_back(saved);
    }
    const nlohmann::json data = {{"version", 1}, {"lanes", lanes}, {"sync", syncName(_sync)}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump()))
        {
            _host->log(_host, ("Gestures: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Gestures: could not save " + path + ": " + error.message()).c_str());
    }
}

void Gestures::draw()
{
    _fills.clear();
    _thin.clear();
    _lines.clear();
    _dots.clear();

    auto disc = [&](const osg::Vec3 &center, float radius, const osg::Vec4 &color)
    {
        for (int s = 0; s < DISC_SEGMENTS; s++)
        {
            _dots.add(center, color);
            _dots.add(around(center, TWO_PI * s / DISC_SEGMENTS, radius), color);
            _dots.add(around(center, TWO_PI * (s + 1) / DISC_SEGMENTS, radius), color);
        }
    };
    // A band between two radii, `from` to `to` of a turn, into `mesh`.
    auto band = [](Mesh &mesh, const osg::Vec3 &center, float inner, float outer, double from, double to,
                   int segments, const osg::Vec4 &color)
    {
        for (int s = 0; s < segments; s++)
        {
            const float a0 = angleOfTurn(from + (to - from) * s / segments);
            const float a1 = angleOfTurn(from + (to - from) * (s + 1) / segments);
            mesh.add(around(center, a0, inner), color);
            mesh.add(around(center, a0, outer), color);
            mesh.add(around(center, a1, outer), color);
            mesh.add(around(center, a0, inner), color);
            mesh.add(around(center, a1, outer), color);
            mesh.add(around(center, a1, inner), color);
        }
    };

    const float presence = isRunning() ? 1.0f : 0.4f;
    const float glow = 0.6f + 0.4f * std::sin(_pulse * 8.0f);
    std::vector<float> radii(RING_SEGMENTS);
    for (const Lane &lane : _lanes)
    {
        const osg::Vec3 center(lane.x, lane.y, 0);
        const bool isWriting = glowing(lane);
        const bool isPunched = punched(lane);
        const bool touched = lane.idle < RELEASE_SECONDS;
        const osg::Vec4 color = isWriting ? RED : lane.hue;
        const int bars = LENGTHS[lane.length];
        const double playTurn = fractional(_beats / (bars * BEATS_PER_BAR));
        const float playAngle = angleOfTurn(playTurn);

        // The value, as a knob's ring from 12 o'clock.
        band(_fills, center, ARC_INNER, ARC_OUTER, 0, 1, ARC_SEGMENTS, faded(REFERENCE, 0.25f));
        if (lane.value > 0)
        {
            band(_fills, center, ARC_INNER, ARC_OUTER, 0, lane.value / 127.0, ARC_SEGMENTS,
                 touched ? WHITE : faded(color, 0.85f));
        }

        // One tick a bar, the loop's start at 12 o'clock brighter.
        for (int b = 0; b < bars; b++)
        {
            const float angle = angleOfTurn(static_cast<double>(b) / bars);
            const osg::Vec4 tick = b == 0 ? faded(TEXT, 0.7f) : faded(REFERENCE, 0.8f);
            _thin.add(around(center, angle, TICK_INNER), tick);
            _thin.add(around(center, angle, TICK_OUTER), tick);
        }

        if (lane.state == LaneState::EMPTY)
        {
            for (int s = 0; s < DASHES; s++)
            {
                const double turn = static_cast<double>(s) / DASHES;
                _thin.add(around(center, angleOfTurn(turn), EMPTY_RADIUS), faded(lane.hue, 0.3f));
                _thin.add(around(center, angleOfTurn(turn + 0.5 / DASHES), EMPTY_RADIUS), faded(lane.hue, 0.3f));
            }
            disc(around(center, playAngle, EMPTY_RADIUS), DOT_RADIUS - 1, faded(lane.hue, 0.35f * presence));
            continue;
        }

        // The loop, each segment at the mean of its slots.
        const size_t size = lane.values.size();
        for (int s = 0; s < RING_SEGMENTS; s++)
        {
            const size_t first = size * s / RING_SEGMENTS;
            const size_t last = std::max(first + 1, size * (s + 1) / RING_SEGMENTS);
            float sum = 0;
            for (size_t i = first; i < last; i++)
            {
                sum += lane.values[i];
            }
            radii[s] = radiusOf(sum / (last - first));
        }
        const float strength = isPunched ? 0.45f : 1.0f;
        for (int s = 0; s < RING_SEGMENTS; s++)
        {
            const int next = (s + 1) % RING_SEGMENTS;
            const float a0 = angleOfTurn(static_cast<double>(s) / RING_SEGMENTS);
            const float a1 = angleOfTurn(static_cast<double>(s + 1) / RING_SEGMENTS);
            const osg::Vec3 f0 = around(center, a0, FLOOR_RADIUS), f1 = around(center, a1, FLOOR_RADIUS);
            const osg::Vec3 c0 = around(center, a0, radii[s]), c1 = around(center, a1, radii[next]);
            const osg::Vec4 fill = faded(color, (isWriting ? 0.24f : 0.16f) * strength);
            _fills.add(f0, fill);
            _fills.add(c0, fill);
            _fills.add(c1, fill);
            _fills.add(f0, fill);
            _fills.add(c1, fill);
            _fills.add(f1, fill);
            if (isWriting)
            {
                const osg::Vec4 halo = faded(RED, 0.22f * glow);
                _fills.add(around(center, a0, radii[s] - GLOW_WIDTH), halo);
                _fills.add(around(center, a0, radii[s] + GLOW_WIDTH), halo);
                _fills.add(around(center, a1, radii[next] + GLOW_WIDTH), halo);
                _fills.add(around(center, a0, radii[s] - GLOW_WIDTH), halo);
                _fills.add(around(center, a1, radii[next] + GLOW_WIDTH), halo);
                _fills.add(around(center, a1, radii[next] - GLOW_WIDTH), halo);
            }
            _thin.add(f0, faded(color, 0.25f * strength));
            _thin.add(f1, faded(color, 0.25f * strength));
            _lines.add(c0, faded(color, 0.95f * strength));
            _lines.add(c1, faded(color, 0.95f * strength));
        }

        // The playhead, at the value it sends now.
        _thin.add(around(center, playAngle, FLOOR_RADIUS - 3), faded(WHITE, 0.3f * presence));
        _thin.add(around(center, playAngle, CEILING_RADIUS + 1), faded(WHITE, 0.3f * presence));
        const osg::Vec3 head = around(center, playAngle, radiusOf(static_cast<float>(lane.value)));
        if (isWriting)
        {
            disc(head, HALO_RADIUS, faded(RED, 0.35f * glow));
        }
        disc(head, DOT_RADIUS, faded(mix(color, WHITE, 0.5f), presence));
    }

    _fills.commit();
    _thin.commit();
    _lines.commit();
    _dots.commit();
}

void Gestures::refreshTexts()
{
    for (Lane &lane : _lanes)
    {
        std::string text = "CC " + std::to_string(lane.cc) + "  " + std::to_string(lane.value);
        if (_lengthHeld)
        {
            text = barsLabel(lane.length);
        }
        else if (_clearHeld)
        {
            text = lane.state == LaneState::EMPTY ? "EMPTY" : "CLEAR";
        }
        if (text != lane.shownLabel)
        {
            lane.shownLabel = text;
            lane.label->setText(text, osgText::String::ENCODING_UTF8);
        }
        lane.label->setColor(glowing(lane) ? RED : lane.state == LaneState::EMPTY ? DIM_TEXT : TEXT);
    }

    const std::string title = _armed ? "REC" : "GESTURES";
    if (title != _shownTitle)
    {
        _shownTitle = title;
        _title->setText(title, osgText::String::ENCODING_UTF8);
        _title->setColor(_armed ? RED : TITLE);
    }

    const int bpm = static_cast<int>(std::lround(tempo()));
    std::string status;
    switch (_sync)
    {
    case Sync::INTERNAL:
        status = std::to_string(bpm) + " BPM";
        break;
    case Sync::MIDI:
        status = _clockRunning ? "MIDI " + std::to_string(bpm) : "MIDI --";
        break;
    case Sync::LIVE:
        status = _liveConnected ? "LIVE " + std::to_string(bpm) : "LIVE --";
        break;
    }
    if (status != _shownStatus)
    {
        _shownStatus = status;
        _status->setText(status, osgText::String::ENCODING_UTF8);
    }
}

void Gestures::refreshKeys()
{
    const bool waiting = _sync == Sync::MIDI && _enabled && !_clockRunning;
    std::string playLabel = isRunning() ? "STOP" : waiting ? "WAITING" : "PLAY";
    if (_sync == Sync::LIVE && !_liveConnected)
    {
        playLabel = "NO LIVE";
    }
    setKeyLabel(_play, playLabel);
    const bool onBeat = fractional(_beats) < 0.25;
    setKeyColor(_play, rgb(isRunning() ? (onBeat ? WHITE : GREEN) : waiting ? AMBER : IDLE_KEY));

    // Armed: red, blinking on the beat while a lane writes.
    const bool anyWriting = std::any_of(_lanes.begin(), _lanes.end(), [this](const Lane &lane)
                                        { return glowing(lane); });
    const osg::Vec4 rec = !_armed ? IDLE_KEY : anyWriting && fractional(_beats) >= 0.5 ? DARK_RED : RED;
    setKeyColor(_rec, rgb(rec));

    setKeyColor(_clear, rgb(_clearHeld ? AMBER : IDLE_KEY));

    const int first = _lanes.front().length;
    const bool same = std::all_of(_lanes.begin(), _lanes.end(), [first](const Lane &lane)
                                  { return lane.length == first; });
    setKeyLabel(_lengthKey, same ? "LEN " + std::to_string(LENGTHS[first]) : "LENGTH");
    setKeyColor(_lengthKey, rgb(_lengthHeld ? WHITE : IDLE_KEY));
}

// Only on a change: a key's color is also its LED.
void Gestures::setKeyColor(PressKey &press, karl::sdk::Rgb color)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == press.shownColor)
    {
        return;
    }
    press.shownColor = packed;
    _host->setColor(_host, press.key, color);
}

void Gestures::setKeyLabel(PressKey &press, const std::string &label)
{
    if (label == press.shownLabel)
    {
        return;
    }
    press.shownLabel = label;
    _host->setLabel(_host, press.key, label.c_str());
}
