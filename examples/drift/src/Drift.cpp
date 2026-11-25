#include "Drift.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>

using namespace drift;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;
    constexpr float TOP = PI / 2;

    // The loop in the gap between the four knobs. Their centres are about
    // 133 px from the middle and their rings reach 55 px, so the bits stay
    // within 57 px of it, and the trail and note fit inside the circle.
    constexpr float BITS_RADIUS = 52.0f;
    constexpr float BIT_RADIUS = 5.0f;
    constexpr float PLAYHEAD_RADIUS = 8.5f;
    constexpr float TRAIL_WIDTH = 64.0f;
    constexpr float TRAIL_HEIGHT = 24.0f;
    constexpr float TRAIL_BOTTOM = -22.0f;
    constexpr float NOTE_RISE = 17.0f;
    constexpr float NOTE_SIZE = 16.0f;

    // Rings as KARL draws its own: just outside the knob, 260 degrees from
    // the bottom left, clockwise. The readout sits where KARL's box under a
    // knob is, short enough to stay clear of the loop.
    constexpr float RING_INNER = 49.0f;
    constexpr float RING_OUTER = 55.0f;
    constexpr float RING_START_DEG = 230.0f;
    constexpr float RING_SWEEP_DEG = 260.0f;
    constexpr int RING_SEGMENTS = 64;
    constexpr float READOUT_DROP = 72.5f;
    constexpr float READOUT_SIZE = 14.0f;
    constexpr float TITLE_SIZE = 13.0f;
    constexpr float PANEL_INSET = 6.0f;
    constexpr int DISC_SEGMENTS = 16;

    // Knob travel per step of an edit, in radians. CHANCE covers its range
    // in about half a turn.
    float stepOf(Param param)
    {
        switch (param)
        {
        case Param::CHANCE:
            return 0.03f;
        case Param::LENGTH:
            return 0.3f;
        case Param::RANGE:
        case Param::RATE:
            return 0.6f;
        case Param::GATE:
            return 0.16f;
        }
        return 0.3f;
    }

    constexpr int MIN_LENGTH = 2;
    constexpr int MAX_RANGE = 4;
    constexpr int GATE_STEP = 5;
    constexpr int MIN_GATE = 5;
    constexpr float MIN_GATE_SECONDS = 0.02f;
    // At one half every bit coming round is a coin toss: the loop is gone.
    // Past it the loop would only lock again, inverted every other time.
    constexpr float MAX_FLIP = 0.5f;
    // The bits that make the note, the newest the lowest.
    constexpr int WINDOW = 8;
    constexpr size_t TRAIL_LENGTH = 12;

    constexpr float CLOCK_TIMEOUT = 0.5f;
    constexpr float SAVE_DELAY = 1.0f;
    // A hair before the downbeat, so the step on it plays on start.
    constexpr double EPSILON = 1e-6;

    struct Rate
    {
        double perBeat;
        const char *label;
    };

    const Rate RATES[] = {
        {1, "1/4"},
        {2, "1/8"},
        {4, "1/16"},
        {8, "1/32"},
    };
    constexpr int RATE_COUNT = sizeof(RATES) / sizeof(RATES[0]);

    const std::map<std::string, std::vector<int>> SCALES = {
        {"minor-pentatonic", {0, 3, 5, 7, 10}},
        {"major-pentatonic", {0, 2, 4, 7, 9}},
        {"major", {0, 2, 4, 5, 7, 9, 11}},
        {"minor", {0, 2, 3, 5, 7, 8, 10}},
        {"dorian", {0, 2, 3, 5, 7, 9, 10}},
        {"chromatic", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    };

    const char *const NOTE_NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 DIM(0.27f, 0.28f, 0.32f, 1.0f);
    const osg::Vec4 FAINT(0.16f, 0.17f, 0.2f, 1.0f);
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

    osg::Vec4 noteColor(int note)
    {
        return hsv((note % 12) / 12.0f, 0.65f, 1.0f);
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

    osg::Vec3 around(const osg::Vec3 &center, float angle, float radius)
    {
        return center + osg::Vec3(std::cos(angle), std::sin(angle), 0) * radius;
    }

    std::string noteName(int note)
    {
        return std::string(NOTE_NAMES[note % 12]) + std::to_string(note / 12 - 1);
    }

    std::string syncName(Sync sync)
    {
        return sync == Sync::MIDI ? "midi" : sync == Sync::LIVE ? "live" : "internal";
    }

    // The key "keys" names for the role, or the top row's slot. The bottom
    // row is KARL's page navigation.
    int claimed(const karl::sdk::Host *host, const char *role, int fallbackSlot, int span)
    {
        int key = karl::sdk::configKey(host, role);
        if (key < 0)
        {
            key = host->keyIndex(host, karl::sdk::Edge::TOP, fallbackSlot);
        }
        if (key >= 0)
        {
            host->claimKey(host, key, span);
        }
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

Drift::Drift(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _random(std::random_device{}()), _sync(config.sync)
{
    auto scale = SCALES.find(config.scale);
    if (scale == SCALES.end())
    {
        host->log(host, ("Drift: unknown scale '" + config.scale + "', minor-pentatonic instead.").c_str());
        scale = SCALES.find("minor-pentatonic");
    }
    _scale = &scale->second;

    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    std::vector<Dial> found;
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        Dial dial;
        if (!host->encoderCenter(host, encoder, &dial.x, &dial.y))
        {
            continue;
        }
        if (dial.x >= 0 && dial.y >= 0 && dial.x <= host->width && dial.y <= host->height)
        {
            dial.encoder = encoder;
            found.push_back(dial);
        }
    }
    if (found.size() != DIALS)
    {
        host->log(host, "Drift needs a surface over exactly 4 knobs in a 2x2 block (link and span [2, 2]).");
        return;
    }
    // Top row first, then left to right: CHANCE, LENGTH / RANGE, RATE.
    std::sort(found.begin(), found.end(), [](const Dial &a, const Dial &b)
              { return std::abs(a.y - b.y) > 1 ? a.y > b.y : a.x < b.x; });
    for (int role = 0; role < DIALS; role++)
    {
        _dials[role] = found[role];
        host->claimEncoder(host, found[role].encoder);
        _center += osg::Vec3(found[role].x, found[role].y, 0) * 0.25f;
    }

    // Something to hear on the first PLAY.
    _bits = static_cast<uint16_t>(std::uniform_int_distribution<int>(0, 0xffff)(_random));
    _ready = true;
    load();

    // "keys": {"play": [...], "one": [...], ...}, as the configurator places
    // them; the top row from the left otherwise.
    _play.key = claimed(host, _play.role, _play.fallbackSlot, 2);
    for (PressKey *press : {&_one, &_zero, &_randomKey})
    {
        press->key = claimed(host, press->role, press->fallbackSlot, 1);
    }
    setKeyLabel(_one, "WRITE 1");
    setKeyLabel(_zero, "WRITE 0");
    setKeyLabel(_randomKey, "RANDOM");

    host->subscribe(host, karl::sdk::LIVE_TRANSPORT);
    host->publish(host, karl::sdk::LIVE_TRANSPORT_GET, "{}");

    host->showEncoderBackground(host, false);
    buildPanel();
    auto geode = new osg::Geode;
    _bodies.create(GL_TRIANGLES);
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(1.5f));
    geode->addDrawable(_bodies.geometry);
    geode->addDrawable(_lines.geometry);
    _scene->addChild(geode);
    buildTexts();
    draw();
    refreshTexts();
    refreshKeys();
}

Drift::~Drift()
{
    noteOff();
    // The loop drifts while it plays without asking for a save each time:
    // it is written here, on stop, and after an edit.
    if (_ready)
    {
        save();
    }
}

// A dark panel over the surface, like KARL's squares under its knobs.
void Drift::buildPanel()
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
}

// The readouts under the knobs, the note in the middle of the loop, the name
// between the top knobs and the tempo between the bottom ones: the surface's
// edges may be under the key labels.
void Drift::buildTexts()
{
    for (Dial &dial : _dials)
    {
        dial.readout = _host->makeText(_host, "", READOUT_SIZE, karl::sdk::Font::BOLD);
        dial.readout->setAlignment(osgText::Text::CENTER_CENTER);
        dial.readout->setPosition(osg::Vec3(dial.x, dial.y - READOUT_DROP, 0));
        _scene->addChild(dial.readout);
    }

    _title = _host->makeText(_host, "DRIFT", TITLE_SIZE, karl::sdk::Font::BOLD);
    _title->setAlignment(osgText::Text::CENTER_CENTER);
    _title->setColor(TITLE);
    _title->setPosition(osg::Vec3((_dials[CHANCE].x + _dials[LENGTH].x) / 2, _dials[CHANCE].y, 0));
    _scene->addChild(_title);

    _status = _host->makeText(_host, "", TITLE_SIZE, karl::sdk::Font::BOLD);
    _status->setAlignment(osgText::Text::CENTER_CENTER);
    _status->setColor(TITLE);
    _status->setPosition(osg::Vec3((_dials[RANGE].x + _dials[RATE].x) / 2, _dials[RANGE].y, 0));
    _scene->addChild(_status);

    _note = _host->makeText(_host, "", NOTE_SIZE, karl::sdk::Font::BOLD);
    _note->setAlignment(osgText::Text::CENTER_CENTER);
    _note->setPosition(_center + osg::Vec3(0, NOTE_RISE, 0));
    _scene->addChild(_note);
}

void Drift::frame(const Input &input, float)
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

void Drift::handleKeys(const Input &input)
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
    // Set again every frame while held, so every bit coming round is written
    // until the key is let go, and a tap still writes the next one.
    if (held(keyState(input, _one.key)))
    {
        _pendingWrite = 1;
    }
    else if (held(keyState(input, _zero.key)))
    {
        _pendingWrite = 0;
    }
    if (keyState(input, _randomKey.key) == KeyState::PUSHED)
    {
        randomize();
    }
}

void Drift::handleKnobs(const Input &input)
{
    // RATE turns into GATE with ALT: what was gathered for one is not the
    // other's.
    if (input.alt != _alt)
    {
        _alt = input.alt;
        _dials[RATE].gathered = 0;
    }
    for (int role = 0; role < DIALS; role++)
    {
        Dial &dial = _dials[role];
        const int angle = input.angle[dial.encoder];
        if (angle < 0)
        {
            continue;
        }
        const float knob = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(dial.knob))
        {
            dial.knob = knob;
            continue;
        }
        // Clockwise is a falling angle, and counts up. Gathered, so jitter
        // cancels out.
        dial.gathered -= std::remainder(knob - dial.knob, TWO_PI);
        dial.knob = knob;
        const Param param = role == RATE && _alt ? Param::GATE : static_cast<Param>(role);
        const float step = stepOf(param);
        const int steps = static_cast<int>(dial.gathered / step);
        if (steps != 0)
        {
            dial.gathered -= steps * step;
            edit(param, steps);
        }
    }
}

void Drift::edit(Param param, int steps)
{
    markDirty();
    switch (param)
    {
    case Param::CHANCE:
        _chance = std::clamp(_chance + steps, 0, 100);
        return;
    case Param::LENGTH:
        _length = std::clamp(_length + steps, MIN_LENGTH, MAX_LENGTH);
        _playhead %= _length;
        return;
    case Param::RANGE:
        _range = std::clamp(_range + steps, 1, MAX_RANGE);
        return;
    case Param::RATE:
        _rate = std::clamp(_rate + steps, 0, RATE_COUNT - 1);
        // Counted in the new steps from here, so the change fires nothing.
        _lastStep = stepAt(_beats);
        return;
    case Param::GATE:
        _gate = std::clamp(_gate + steps * GATE_STEP, MIN_GATE, 100);
        return;
    }
}

void Drift::randomize()
{
    const uint16_t bits = static_cast<uint16_t>(std::uniform_int_distribution<int>(0, 0xffff)(_random));
    for (int i = 0; i < MAX_LENGTH; i++)
    {
        if (((bits ^ _bits) >> i) & 1)
        {
            _flash[i] = 1.0f;
        }
    }
    _bits = bits;
    _randomFlash = 1.0f;
    markDirty();
}

void Drift::pressPlay()
{
    if (_sync == Sync::LIVE)
    {
        const std::string json = std::string("{\"playing\": ") + (_livePlaying ? "false" : "true") + "}";
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_SET, json.c_str());
        return;
    }
    _enabled = !_enabled;
    noteOff();
    markDirty();
    if (_enabled && _sync == Sync::INTERNAL)
    {
        rewind(0);
    }
}

void Drift::cycleSync()
{
    noteOff();
    _enabled = false;
    _sync = _sync == Sync::INTERNAL ? Sync::MIDI : _sync == Sync::MIDI ? Sync::LIVE : Sync::INTERNAL;
    if (_sync == Sync::LIVE)
    {
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_GET, "{}");
    }
    markDirty();
}

bool Drift::isRunning() const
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

float Drift::tempo() const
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

double Drift::stepsPerBeat() const
{
    return RATES[_rate].perBeat;
}

long long Drift::stepAt(double beats) const
{
    return static_cast<long long>(std::floor(beats * stepsPerBeat()));
}

void Drift::rewind(double beats)
{
    _beats = beats - EPSILON;
    _lastStep = stepAt(_beats);
}

void Drift::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    for (float &flash : _flash)
    {
        flash = std::max(0.0f, flash - dt * 2.5f);
    }
    _stepFlash = std::max(0.0f, _stepFlash - dt * 5.0f);
    _randomFlash = std::max(0.0f, _randomFlash - dt * 4.0f);
    _beatFlash = std::max(0.0f, _beatFlash - dt * 6.0f);
    if (_sounding >= 0)
    {
        _gateLeft -= dt;
        if (_gateLeft <= 0)
        {
            noteOff();
        }
    }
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

void Drift::advance(float dt)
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
        // A host that pauses sends no Stop: silence is the only sign.
        _sinceClockTick += dt;
        if (_sinceClockTick > CLOCK_TIMEOUT)
        {
            _clockRunning = false;
            noteOff();
            markDirty();
            break;
        }
        // Up to, never onto, the next tick: that one steps when it comes.
        _beats = _tickBeats + std::min(_sinceClockTick / _clockTickSeconds, 0.999f) / 24.0;
        break;
    }
    const long long now = stepAt(_beats);
    if (!isRunning())
    {
        _lastStep = now;
        return;
    }
    if (now <= _lastStep)
    {
        _lastStep = std::min(_lastStep, now);
        return;
    }
    if (std::floor(_beats) > std::floor(before))
    {
        _beatFlash = 1.0f;
    }
    // One step however many went by: a stall skips, it does not race.
    _lastStep = now;
    step();
}

void Drift::step()
{
    _playhead = (_playhead + 1) % _length;
    const uint16_t mask = static_cast<uint16_t>(1u << _playhead);
    const bool was = (_bits & mask) != 0;
    bool bit = was;
    if (_pendingWrite >= 0)
    {
        bit = _pendingWrite == 1;
        _pendingWrite = -1;
    }
    else if (std::uniform_real_distribution<float>(0.0f, 1.0f)(_random) < _chance / 100.0f * MAX_FLIP)
    {
        bit = !bit;
    }
    if (bit != was)
    {
        _bits ^= mask;
        _flash[_playhead] = 1.0f;
    }
    _stepFlash = 1.0f;

    noteOff();
    _sounding = noteNow();
    const float stepSeconds = 60.0f / std::max(20.0f, tempo()) / static_cast<float>(stepsPerBeat());
    _gateLeft = std::max(MIN_GATE_SECONDS, stepSeconds * _gate / 100.0f);
    _host->sendNote(_host, _config.port, _config.channel, _sounding, _config.velocity);
    _trail.push_back(_sounding);
    if (_trail.size() > TRAIL_LENGTH)
    {
        _trail.erase(_trail.begin());
    }
}

// The last WINDOW bits up to the playhead as a number, the newest the lowest
// bit, spread over the scale's notes in RANGE octaves. A loop shorter than
// the window reads round it again.
int Drift::noteNow() const
{
    int value = 0;
    for (int i = 0; i < WINDOW; i++)
    {
        const int position = ((_playhead - i) % _length + _length) % _length;
        value |= ((_bits >> position) & 1) << i;
    }
    const int size = static_cast<int>(_scale->size());
    const int count = _range * size + 1;
    const int index = value * count / (1 << WINDOW);
    const int note = _config.root + 12 * (index / size) + (*_scale)[index % size];
    return std::clamp(note, 0, 127);
}

void Drift::noteOff()
{
    if (_sounding < 0)
    {
        return;
    }
    _host->sendNote(_host, _config.port, _config.channel, _sounding, 0);
    _sounding = -1;
}

void Drift::clock(int tick)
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
        noteOff();
        rewind(_tickBeats + EPSILON);
        return;
    }
    if (tick < 0)
    {
        _clockRunning = false;
        noteOff();
        markDirty();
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
        // A Continue, or a clock already running: from here, no backlog.
        _clockRunning = true;
        _beats = _tickBeats;
        _lastStep = stepAt(_beats);
    }
    _lastClockTick = tick;
    _sinceClockTick = 0;
}

void Drift::event(const std::string &name, const std::string &json)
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
        noteOff();
        markDirty();
    }
    if (started)
    {
        // In step with Live's bars, from its song position.
        rewind(data.value("beats", 0.0));
    }
}

void Drift::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Drift::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void Drift::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Drift: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    _bits = static_cast<uint16_t>(data.value("bits", static_cast<int>(_bits)) & 0xffff);
    _length = std::clamp(data.value("length", _length), MIN_LENGTH, MAX_LENGTH);
    _playhead = std::clamp(data.value("playhead", _playhead), 0, _length - 1);
    _chance = std::clamp(data.value("chance", _chance), 0, 100);
    _range = std::clamp(data.value("range", _range), 1, MAX_RANGE);
    _rate = std::clamp(data.value("rate", _rate), 0, RATE_COUNT - 1);
    _gate = std::clamp(data.value("gate", _gate), MIN_GATE, 100);
    const std::string sync = data.value("sync", std::string());
    if (sync == "internal" || sync == "midi" || sync == "live")
    {
        _sync = sync == "midi" ? Sync::MIDI : sync == "live" ? Sync::LIVE : Sync::INTERNAL;
    }
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Drift::save()
{
    _dirty = false;
    const nlohmann::json data = {
        {"version", 1},
        {"bits", _bits},
        {"length", _length},
        {"playhead", _playhead},
        {"chance", _chance},
        {"range", _range},
        {"rate", _rate},
        {"gate", _gate},
        {"sync", syncName(_sync)},
    };

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Drift: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Drift: could not save " + path + ": " + error.message()).c_str());
    }
}

void Drift::draw()
{
    _bodies.clear();
    _lines.clear();

    auto disc = [&](const osg::Vec3 &center, float radius, const osg::Vec4 &color)
    {
        for (int s = 0; s < DISC_SEGMENTS; s++)
        {
            _bodies.add(center, color);
            _bodies.add(around(center, TWO_PI * s / DISC_SEGMENTS, radius), color);
            _bodies.add(around(center, TWO_PI * (s + 1) / DISC_SEGMENTS, radius), color);
        }
    };
    auto circle = [&](const osg::Vec3 &center, float radius, const osg::Vec4 &color)
    {
        for (int s = 0; s < DISC_SEGMENTS; s++)
        {
            _lines.add(around(center, TWO_PI * s / DISC_SEGMENTS, radius), color);
            _lines.add(around(center, TWO_PI * (s + 1) / DISC_SEGMENTS, radius), color);
        }
    };

    drawRing(_dials[CHANCE], _chance / 100.0f, AMBER);
    drawRing(_dials[LENGTH], (_length - MIN_LENGTH) / float(MAX_LENGTH - MIN_LENGTH), AMBER);
    drawRing(_dials[RANGE], (_range - 1) / float(MAX_RANGE - 1), AMBER);
    if (_alt)
    {
        drawRing(_dials[RATE], (_gate - MIN_GATE) / float(100 - MIN_GATE), GREEN);
    }
    else
    {
        drawRing(_dials[RATE], _rate / float(RATE_COUNT - 1), AMBER);
    }

    // The loop, clockwise from 12 o'clock, all 16 places: the ones past
    // LENGTH as specks. The bits that make the note are bright, the playhead
    // ringed, a flipped bit flashes.
    const int window = std::min(WINDOW, _length);
    for (int i = 0; i < MAX_LENGTH; i++)
    {
        const osg::Vec3 at = around(_center, TOP - TWO_PI * i / MAX_LENGTH, BITS_RADIUS);
        if (i >= _length)
        {
            disc(at, 1.5f, FAINT);
            continue;
        }
        const bool on = ((_bits >> i) & 1) != 0;
        const bool inWindow = (_playhead - i + _length) % _length < window;
        const float flash = _flash[i];
        if (flash > 0)
        {
            disc(at, BIT_RADIUS + 8 * flash, faded(on ? AMBER : WHITE, 0.4f * flash));
        }
        const osg::Vec4 base = on ? AMBER : DIM;
        disc(at, BIT_RADIUS, faded(mix(base, WHITE, flash * 0.8f), inWindow ? 1.0f : 0.45f));
    }
    const osg::Vec3 playhead = around(_center, TOP - TWO_PI * _playhead / MAX_LENGTH, BITS_RADIUS);
    const float presence = isRunning() ? 0.6f + 0.4f * _stepFlash : 0.35f;
    circle(playhead, PLAYHEAD_RADIUS, faded(WHITE, presence));

    // The last notes, newest on the right, sliding left as the next step
    // nears. Low to high over RANGE octaves above the root.
    const float left = _center.x() - TRAIL_WIDTH / 2;
    const float right = _center.x() + TRAIL_WIDTH / 2;
    const float bottom = _center.y() + TRAIL_BOTTOM;
    _lines.add(osg::Vec3(left, bottom, 0), FAINT);
    _lines.add(osg::Vec3(right, bottom, 0), FAINT);
    const float spacing = TRAIL_WIDTH / (TRAIL_LENGTH - 1);
    const float phase = isRunning() ? static_cast<float>(fractional(_beats * stepsPerBeat())) : 0.0f;
    const float span = 12.0f * _range;
    osg::Vec3 previous;
    bool hasPrevious = false;
    for (size_t k = 0; k < _trail.size(); k++)
    {
        const float age = static_cast<float>(_trail.size() - 1 - k) + phase;
        const float x = right - age * spacing;
        if (x < left)
        {
            continue;
        }
        const float height = std::clamp((_trail[k] - _config.root) / span, 0.0f, 1.0f);
        const osg::Vec3 point(x, bottom + 2 + height * (TRAIL_HEIGHT - 2), 0);
        const float alpha = std::clamp((x - left) / (TRAIL_WIDTH * 0.3f), 0.0f, 1.0f);
        const osg::Vec4 color = noteColor(_trail[k]);
        if (hasPrevious)
        {
            _lines.add(previous, faded(color, 0.4f * alpha));
            _lines.add(point, faded(color, 0.4f * alpha));
        }
        const bool newest = k + 1 == _trail.size();
        disc(point, newest ? 2.5f + 1.5f * _stepFlash : 2.0f, faded(color, alpha));
        previous = point;
        hasPrevious = true;
    }

    _bodies.commit();
    _lines.commit();
}

// The value part from the start of the sweep to `progress`, the rest dim.
void Drift::drawRing(const Dial &dial, float progress, const osg::Vec4 &color)
{
    const osg::Vec3 center(dial.x, dial.y, 0);
    auto arc = [&](float from, float to, const osg::Vec4 &c)
    {
        const int segments = std::max(1, static_cast<int>(std::ceil((to - from) * RING_SEGMENTS)));
        for (int s = 0; s < segments; s++)
        {
            const float a0 = (RING_START_DEG - RING_SWEEP_DEG * (from + (to - from) * s / segments)) * PI / 180.0f;
            const float a1 = (RING_START_DEG - RING_SWEEP_DEG * (from + (to - from) * (s + 1) / segments)) * PI / 180.0f;
            const osg::Vec3 in0 = around(center, a0, RING_INNER), out0 = around(center, a0, RING_OUTER);
            const osg::Vec3 in1 = around(center, a1, RING_INNER), out1 = around(center, a1, RING_OUTER);
            for (const osg::Vec3 &v : {in0, out0, out1, in0, out1, in1})
            {
                _bodies.add(v, c);
            }
        }
    };
    progress = std::clamp(progress, 0.0f, 1.0f);
    arc(0.0f, std::max(progress, 0.004f), color);
    if (progress < 1.0f)
    {
        arc(progress, 1.0f, DIM);
    }
}

void Drift::refreshTexts()
{
    const std::string readouts[DIALS] = {
        _chance == 0 ? "LOCKED" : "FLIP " + std::to_string(_chance) + "%",
        std::to_string(_length) + " STEPS",
        std::to_string(_range) + " OCT",
        _alt ? "GATE " + std::to_string(_gate) + "%" : RATES[_rate].label,
    };
    for (int role = 0; role < DIALS; role++)
    {
        setText(*_dials[role].readout, _dials[role].shownReadout, readouts[role]);
        _dials[role].readout->setColor(TEXT);
    }

    const int last = _trail.empty() ? -1 : _trail.back();
    setText(*_note, _shownNote, last < 0 ? "--" : noteName(last));
    _note->setColor(last < 0 ? DIM : mix(noteColor(last), WHITE, _sounding >= 0 ? 0.3f : 0.0f));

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
    setText(*_status, _shownStatus, status);
}

void Drift::refreshKeys()
{
    const bool waiting = _sync == Sync::MIDI && _enabled && !_clockRunning;
    std::string playLabel = isRunning() ? "STOP" : waiting ? "WAITING" : "PLAY";
    if (_sync == Sync::LIVE && !_liveConnected)
    {
        playLabel = "NO LIVE";
    }
    setKeyLabel(_play, playLabel);
    setKeyColor(_play, rgb(isRunning() ? mix(GREEN, WHITE, _beatFlash) : waiting ? AMBER : IDLE_KEY));
    setKeyColor(_one, rgb(_pendingWrite == 1 ? AMBER : IDLE_KEY));
    setKeyColor(_zero, rgb(_pendingWrite == 0 ? WHITE : IDLE_KEY));
    setKeyColor(_randomKey, rgb(mix(IDLE_KEY, WHITE, _randomFlash)));
}

void Drift::setText(osgText::Text &text, std::string &shown, const std::string &value)
{
    if (value == shown)
    {
        return;
    }
    shown = value;
    text.setText(value, osgText::String::ENCODING_UTF8);
}

void Drift::setKeyLabel(PressKey &press, const std::string &label)
{
    if (press.key < 0 || label == press.shownLabel)
    {
        return;
    }
    press.shownLabel = label;
    _host->setLabel(_host, press.key, label.c_str());
}

// Only on a change: a key's color is also its LED.
void Drift::setKeyColor(PressKey &press, karl::sdk::Rgb color)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (press.key < 0 || packed == press.shownColor)
    {
        return;
    }
    press.shownColor = packed;
    _host->setColor(_host, press.key, color);
}
