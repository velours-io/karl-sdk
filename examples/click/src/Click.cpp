#include "Click.h"

#include <osg/BlendFunc>
#include <osg/Geode>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace click;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;

    // The digit's segments: thick enough to read across a room, thin enough
    // for the 39 px lane between the top knobs and the top key labels.
    constexpr float SEGMENT_HALF = 17.0f;
    constexpr float SEGMENT_GAP = 5.0f;

    constexpr float SECTION_SIZE = 72.0f;
    constexpr float BARS_LEFT_SIZE = 44.0f;
    constexpr float NEXT_SIZE = 22.0f;
    constexpr float STATUS_SIZE = 20.0f;
    constexpr float READOUT_SIZE = 15.0f;
    // Big glyphs need a sharper texture than osgText's default 32 px.
    constexpr unsigned BIG_FONT_RESOLUTION = 128;

    constexpr float CELL_GAP = 10.0f;
    constexpr float TICK_HALF = 3.0f;

    // Knob travel per step, in radians. Tempo covers about 125 BPM a turn.
    constexpr float TEMPO_STEP = 0.05f;
    constexpr float BEATS_STEP = 0.35f;
    constexpr float SUBDIVISION_STEP = 0.5f;
    constexpr float FLASH_STEP = 0.12f;
    constexpr int FLASH_INCREMENT = 5;
    constexpr float TOUCHED_SECONDS = 1.2f;

    constexpr int MAX_BEATS = 12;
    constexpr float PULSE_DECAY = 4.0f;
    constexpr float ACCENT_PULSE = 0.6f;
    constexpr float BEAT_PULSE = 0.3f;
    constexpr float CLICK_SECONDS = 0.05f;
    constexpr int ACCENT_VELOCITY = 127;
    constexpr int BEAT_VELOCITY = 100;
    // Taps further apart than this start a new count.
    constexpr double TAP_TIMEOUT = 2.0;
    constexpr size_t TAPS_KEPT = 5;
    constexpr float CLOCK_TIMEOUT = 0.5f;
    constexpr float SAVE_DELAY = 1.0f;
    // A hair before the beat, so a start plays its first beat at once.
    constexpr double EPSILON = 1e-6;
    // A jump of more beats than this in one frame is not counted out.
    constexpr long long MAX_CATCH_UP = 4;

    enum KnobIndex
    {
        TEMPO,
        BEATS,
        SUBDIVISION,
        FLASH,
    };

    enum KeyIndex
    {
        START,
        TAP,
        RESET,
        PREV,
        NEXT,
    };

    // Segments a..g, bit 0 = a: top, upper right, lower right, bottom, lower
    // left, upper left, middle.
    constexpr uint8_t DIGITS[10] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 LABEL(0.55f, 0.56f, 0.6f, 1.0f);
    const osg::Vec4 BACKGROUND(0.015f, 0.016f, 0.022f, 1.0f);
    const osg::Vec4 CELL_IDLE(0.11f, 0.115f, 0.13f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 DIM_GREEN(0.08f, 0.30f, 0.14f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 RED(1.0f, 0.22f, 0.18f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);

    const osg::Vec4 SECTION_COLORS[] = {
        {1.0f, 0.62f, 0.18f, 1.0f},
        {0.25f, 0.72f, 1.0f, 1.0f},
        {0.95f, 0.32f, 0.58f, 1.0f},
        {0.40f, 0.90f, 0.45f, 1.0f},
        {0.68f, 0.45f, 1.0f, 1.0f},
        {1.0f, 0.86f, 0.30f, 1.0f},
        {0.20f, 0.88f, 0.84f, 1.0f},
        {1.0f, 0.45f, 0.35f, 1.0f},
    };
    constexpr int SECTION_COLOR_COUNT = sizeof(SECTION_COLORS) / sizeof(SECTION_COLORS[0]);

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

    KeyState keyState(const Input &input, int key)
    {
        return key >= 0 && key < karl::sdk::KEYS ? input.key[key] : KeyState::IDLE;
    }

    double fractional(double value)
    {
        return value - std::floor(value);
    }

    double nowSeconds()
    {
        static const auto start = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    std::string syncName(Sync sync)
    {
        return sync == Sync::MIDI ? "midi" : sync == Sync::LIVE ? "live" : "internal";
    }

    int ticksPerBeat(Subdivision subdivision)
    {
        switch (subdivision)
        {
        case Subdivision::EIGHTHS:
            return 2;
        case Subdivision::SIXTEENTHS:
            return 4;
        case Subdivision::TRIPLETS:
            return 3;
        default:
            return 0;
        }
    }

    std::string subdivisionLabel(Subdivision subdivision)
    {
        switch (subdivision)
        {
        case Subdivision::EIGHTHS:
            return "8THS";
        case Subdivision::SIXTEENTHS:
            return "16THS";
        case Subdivision::TRIPLETS:
            return "TRIPLETS";
        default:
            return "OFF";
        }
    }

    float stepOf(int knob)
    {
        switch (knob)
        {
        case TEMPO:
            return TEMPO_STEP;
        case BEATS:
            return BEATS_STEP;
        case SUBDIVISION:
            return SUBDIVISION_STEP;
        default:
            return FLASH_STEP;
        }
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

Click::Click(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _sync(config.sync), _beatsPerBar(config.beats)
{
    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    // The top row, left to right: TEMPO, BEATS, SUBDIVISION, FLASH.
    for (int col = 0; col < 4; col++)
    {
        Knob knob;
        knob.encoder = host->encoderIndex(host, 0, col);
        if (knob.encoder < 0 || !host->encoderCenter(host, knob.encoder, &knob.x, &knob.y))
        {
            host->log(host, "Click needs the whole page (\"footprint\": page), with the top row of knobs.");
            return;
        }
        _knobs.push_back(knob);
    }
    _layout = measureLayout();
    for (const Knob &knob : _knobs)
    {
        host->claimEncoder(host, knob.encoder);
    }

    // "keys": {"start": [...], "tap": [...], ...}, as the configurator places
    // them; the top row from the left otherwise.
    _keys = {
        {"start", "START", 0, 2},
        {"tap", "TAP", 2, 1},
        {"reset", "RESET", 3, 1},
        {"prev", "PREV", 4, 1},
        {"next", "NEXT", 5, 1},
    };
    for (Key &key : _keys)
    {
        key.key = karl::sdk::configKey(host, key.role);
        if (key.key < 0)
        {
            key.key = host->keyIndex(host, karl::sdk::Edge::TOP, key.fallbackSlot);
        }
        host->claimKey(host, key.key, key.span);
        setKeyLabel(key, key.label);
    }

    _ready = true;
    load();
    setPosition(-1);

    host->subscribe(host, karl::sdk::LIVE_TRANSPORT);
    host->publish(host, karl::sdk::LIVE_TRANSPORT_GET, "{}");

    host->showEncoderBackground(host, false);
    auto geode = new osg::Geode;
    _shapes.create(GL_TRIANGLES);
    geode->addDrawable(_shapes.geometry);
    _scene->addChild(geode);
    buildTexts();
    draw();
    refreshTexts();
    refreshKeys();
}

Click::~Click()
{
    clickOff();
    if (_dirty)
    {
        save();
    }
}

// From the knob centres, so it follows the unit (about x = 165 + 188 * col,
// y = 687 - 189 * row on the real one).
Layout Click::measureLayout() const
{
    Layout layout{};
    for (int col = 0; col < 6; col++)
    {
        float y = 0;
        _host->encoderCenter(_host, _host->encoderIndex(_host, 0, col), &layout.colX[col], &y);
    }
    for (int row = 0; row < 4; row++)
    {
        float x = 0;
        _host->encoderCenter(_host, _host->encoderIndex(_host, row, 0), &x, &layout.rowY[row]);
    }
    const float pitch = layout.colX[1] - layout.colX[0];
    layout.laneX[0] = layout.colX[0] - pitch / 2;
    layout.laneX[6] = layout.colX[5] + pitch / 2;
    for (int i = 1; i < 6; i++)
    {
        layout.laneX[i] = (layout.colX[i - 1] + layout.colX[i]) / 2;
    }
    for (int i = 0; i < 3; i++)
    {
        layout.bandY[i] = (layout.rowY[i] + layout.rowY[i + 1]) / 2;
    }
    // Between the knobs (48 px) and the key label bars (26 px) at the edges.
    constexpr float KNOB_RADIUS = 48.0f;
    constexpr float KEY_BAR = 26.0f;
    layout.topY = (layout.rowY[0] + KNOB_RADIUS + _host->height - KEY_BAR) / 2;
    layout.bottomY = (KEY_BAR + layout.rowY[3] - KNOB_RADIUS) / 2;
    // Clear of the LEFT key labels, and of the tens bar of the digit.
    layout.leftX = layout.colX[0] - 75;
    layout.rightX = layout.laneX[3] - 25;
    return layout;
}

void Click::buildTexts()
{
    auto make = [&](float size, const osg::Vec3 &at, osgText::Text::AlignmentType align)
    {
        osg::ref_ptr<osgText::Text> text = _host->makeText(_host, "", size, karl::sdk::Font::BOLD);
        text->setAlignment(align);
        text->setPosition(at);
        if (size >= NEXT_SIZE)
        {
            text->setFontResolution(BIG_FONT_RESOLUTION, BIG_FONT_RESOLUTION);
        }
        _scene->addChild(text);
        return text;
    };
    const Layout &l = _layout;
    // The section name and the countdown are big enough that the copper
    // running down the lanes between knob columns (x = 263, 451) only shows
    // as a hairline through them; the beat cells get the clean middle band.
    _sectionName = make(SECTION_SIZE, osg::Vec3(l.leftX, l.bandY[0], 0), osgText::Text::LEFT_CENTER);
    _barsLeft = make(BARS_LEFT_SIZE, osg::Vec3(l.leftX, l.bandY[2] + 16, 0), osgText::Text::LEFT_CENTER);
    _next = make(NEXT_SIZE, osg::Vec3(l.leftX, l.bandY[2] - 30, 0), osgText::Text::LEFT_CENTER);
    _next->setColor(LABEL);
    // Under the bottom row, one per knob column, between the copper lanes.
    _barCount = make(STATUS_SIZE, osg::Vec3(l.colX[0], l.bottomY, 0), osgText::Text::CENTER_CENTER);
    _tempo = make(STATUS_SIZE, osg::Vec3(l.colX[1], l.bottomY, 0), osgText::Text::CENTER_CENTER);
    _syncName = make(STATUS_SIZE, osg::Vec3(l.colX[2], l.bottomY, 0), osgText::Text::CENTER_CENTER);
    // Each knob's setting above it, under the top key labels.
    for (Knob &knob : _knobs)
    {
        knob.readout = make(READOUT_SIZE, osg::Vec3(knob.x, l.topY, 0), osgText::Text::CENTER_CENTER);
    }
}

void Click::frame(const Input &input, float dt)
{
    if (!_ready)
    {
        return;
    }
    handleKeys(input);
    handleKnobs(input, dt);
    draw();
    refreshTexts();
    refreshKeys();
}

void Click::handleKeys(const Input &input)
{
    auto pushed = [&](int index)
    { return keyState(input, _keys[index].key) == KeyState::PUSHED; };

    if (pushed(START))
    {
        if (input.alt)
        {
            cycleSync();
        }
        else
        {
            pressStart();
        }
    }
    if (pushed(TAP))
    {
        tap();
    }
    if (pushed(RESET))
    {
        _startSection = 0;
        if (isRunning())
        {
            _section = 0;
            _barInSection = -1;
        }
        else
        {
            setPosition(-1);
        }
    }
    if (pushed(PREV))
    {
        jumpSection(-1);
    }
    if (pushed(NEXT))
    {
        jumpSection(1);
    }
}

void Click::handleKnobs(const Input &input, float dt)
{
    for (size_t i = 0; i < _knobs.size(); i++)
    {
        Knob &knob = _knobs[i];
        knob.touched = std::max(0.0f, knob.touched - dt);
        const int angle = input.angle[knob.encoder];
        if (angle < 0)
        {
            continue;
        }
        const float radians = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(knob.angle))
        {
            knob.angle = radians;
            continue;
        }
        // Clockwise is a falling angle, and counts up. Gathered, so jitter
        // cancels out.
        knob.gathered -= std::remainder(radians - knob.angle, TWO_PI);
        knob.angle = radians;
        const float step = stepOf(static_cast<int>(i));
        const int steps = static_cast<int>(knob.gathered / step);
        if (steps == 0)
        {
            continue;
        }
        knob.gathered -= steps * step;
        knob.touched = TOUCHED_SECONDS;
        edit(static_cast<int>(i), steps);
    }
}

void Click::edit(int knob, int steps)
{
    markDirty();
    switch (knob)
    {
    case TEMPO:
        _config.bpm = std::clamp(std::round(_config.bpm) + steps, 20.0f, 300.0f);
        return;
    case BEATS:
        _beatsPerBar = std::clamp(_beatsPerBar + steps, 1, MAX_BEATS);
        if (!isRunning())
        {
            setPosition(-1);
            return;
        }
        // Past the new end of the bar: the next beat starts a new one.
        _beat = std::min(_beat, _beatsPerBar - 1);
        return;
    case SUBDIVISION:
        _subdivision = static_cast<Subdivision>(std::clamp(static_cast<int>(_subdivision) + steps, 0, 3));
        return;
    case FLASH:
        _flash = std::clamp(_flash + steps * FLASH_INCREMENT, 0, 100);
        return;
    default:
        return;
    }
}

void Click::pressStart()
{
    if (_sync == Sync::LIVE)
    {
        const std::string json = std::string("{\"playing\": ") + (_livePlaying ? "false" : "true") + "}";
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_SET, json.c_str());
        return;
    }
    _enabled = !_enabled;
    clickOff();
    if (_sync == Sync::MIDI && _enabled && _clockRunning)
    {
        // Joins the clock in phase with its bars, counted from its Start.
        setPosition(static_cast<long long>(std::floor(_beats)));
        _checked = _beats;
        return;
    }
    setPosition(-1);
    if (_sync == Sync::INTERNAL)
    {
        _beats = -EPSILON;
        _checked = _beats;
    }
}

void Click::cycleSync()
{
    clickOff();
    _enabled = false;
    _sync = _sync == Sync::INTERNAL ? Sync::MIDI : _sync == Sync::MIDI ? Sync::LIVE : Sync::INTERNAL;
    if (_sync == Sync::LIVE)
    {
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_GET, "{}");
    }
    setPosition(-1);
    markDirty();
}

// The average of the last few taps sets the internal tempo.
void Click::tap()
{
    _tapFlash = 1.0f;
    const double now = nowSeconds();
    if (!_taps.empty() && now - _taps.back() > TAP_TIMEOUT)
    {
        _taps.clear();
    }
    _taps.push_back(now);
    if (_taps.size() > TAPS_KEPT)
    {
        _taps.erase(_taps.begin());
    }
    if (_taps.size() < 2)
    {
        return;
    }
    const double interval = (_taps.back() - _taps.front()) / static_cast<double>(_taps.size() - 1);
    _config.bpm = std::clamp(static_cast<float>(std::round(60.0 / interval)), 20.0f, 300.0f);
    markDirty();
}

// Running, from the next bar. Stopped, it picks where the next start counts
// from.
void Click::jumpSection(int by)
{
    const int count = static_cast<int>(_config.sections.size());
    if (count == 0)
    {
        return;
    }
    if (isRunning())
    {
        _section = ((_section + by) % count + count) % count;
        _barInSection = -1;
        return;
    }
    _startSection = ((_startSection + by) % count + count) % count;
    setPosition(-1);
}

bool Click::isRunning() const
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

float Click::tempo() const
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

void Click::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    _pulse = std::max(0.0f, _pulse - dt * PULSE_DECAY);
    _tapFlash = std::max(0.0f, _tapFlash - dt * PULSE_DECAY);
    if (_sounding >= 0)
    {
        _gateLeft -= dt;
        if (_gateLeft <= 0)
        {
            clickOff();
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

void Click::advance(float dt)
{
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
            clickOff();
            setPosition(-1);
            break;
        }
        // Up to, never onto, the next tick: that one counts when it comes.
        _beats = _tickBeats + std::min(_sinceClockTick / _clockTickSeconds, 0.999f) / 24.0;
        break;
    }
    if (!isRunning())
    {
        _checked = _beats;
        return;
    }
    const auto from = static_cast<long long>(std::floor(_checked));
    const auto to = static_cast<long long>(std::floor(_beats));
    _checked = _beats;
    if (to - from > MAX_CATCH_UP)
    {
        setPosition(to);
        return;
    }
    for (long long beat = from; beat < to; beat++)
    {
        onBeat();
    }
}

void Click::onBeat()
{
    _beat++;
    if (_beat >= _beatsPerBar)
    {
        _beat = 0;
        onBar();
    }
    _accent = _beat == 0;
    _pulse = 1.0f;
    playClick(_accent);
}

void Click::onBar()
{
    _bar++;
    _barInSection++;
    const Section *current = section(_section);
    if (current && _barInSection >= current->bars)
    {
        _section = (_section + 1) % static_cast<int>(_config.sections.size());
        _barInSection = 0;
    }
}

void Click::setPosition(long long index)
{
    if (index < 0)
    {
        _beat = _beatsPerBar - 1;
        _bar = -1;
        _section = _startSection;
        _barInSection = -1;
        return;
    }
    _bar = static_cast<int>(index / _beatsPerBar);
    _beat = static_cast<int>(index % _beatsPerBar);
    _section = _startSection;
    _barInSection = _bar;
    if (_config.sections.empty())
    {
        return;
    }
    int total = 0;
    for (const Section &s : _config.sections)
    {
        total += s.bars;
    }
    _barInSection %= total;
    while (_barInSection >= _config.sections[_section].bars)
    {
        _barInSection -= _config.sections[_section].bars;
        _section = (_section + 1) % static_cast<int>(_config.sections.size());
    }
}

void Click::rewind(double beats)
{
    _beats = beats - EPSILON;
    _checked = _beats;
    setPosition(static_cast<long long>(std::floor(_beats)));
}

void Click::playClick(bool accent)
{
    if (!_config.clickOut)
    {
        return;
    }
    clickOff();
    _sounding = accent ? _config.accentNote : _config.clickNote;
    _gateLeft = CLICK_SECONDS;
    _host->sendNote(_host, _config.port, _config.channel, _sounding, accent ? ACCENT_VELOCITY : BEAT_VELOCITY);
}

void Click::clickOff()
{
    if (_sounding < 0)
    {
        return;
    }
    _host->sendNote(_host, _config.port, _config.channel, _sounding, 0);
    _sounding = -1;
}

const Section *Click::section(int index) const
{
    if (index < 0 || index >= static_cast<int>(_config.sections.size()))
    {
        return nullptr;
    }
    return &_config.sections[index];
}

int Click::barsLeft() const
{
    const Section *current = section(_section);
    return current ? current->bars - std::max(_barInSection, 0) : 0;
}

osg::Vec4 Click::sectionColor(int index) const
{
    return SECTION_COLORS[std::max(index, 0) % SECTION_COLOR_COUNT];
}

void Click::clock(int tick)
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
        _beats = _tickBeats;
        _checked = _beats;
        clickOff();
        setPosition(-1);
        return;
    }
    if (tick < 0)
    {
        _clockRunning = false;
        clickOff();
        setPosition(-1);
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
        _checked = _beats;
        setPosition(static_cast<long long>(std::floor(_beats)));
    }
    _lastClockTick = tick;
    _sinceClockTick = 0;
}

void Click::event(const std::string &name, const std::string &json)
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
        clickOff();
        setPosition(-1);
    }
    if (started)
    {
        // In phase with Live's bars, from its song position.
        rewind(data.value("beats", 0.0));
    }
}

void Click::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Click::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

// What the knobs set wins over the control's options, as on a hardware box.
void Click::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Click: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    _config.bpm = std::clamp(data.value("bpm", _config.bpm), 20.0f, 300.0f);
    _beatsPerBar = std::clamp(data.value("beats", _beatsPerBar), 1, MAX_BEATS);
    _subdivision = static_cast<Subdivision>(std::clamp(data.value("subdivision", 0), 0, 3));
    _flash = std::clamp(data.value("flash", _flash), 0, 100);
    const std::string sync = data.value("sync", std::string());
    if (sync == "internal" || sync == "midi" || sync == "live")
    {
        _sync = sync == "midi" ? Sync::MIDI : sync == "live" ? Sync::LIVE : Sync::INTERNAL;
    }
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Click::save()
{
    _dirty = false;
    const nlohmann::json data = {{"version", 1},
                                 {"bpm", _config.bpm},
                                 {"beats", _beatsPerBar},
                                 {"subdivision", static_cast<int>(_subdivision)},
                                 {"flash", _flash},
                                 {"sync", syncName(_sync)}};
    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Click: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Click: could not save " + path + ": " + error.message()).c_str());
    }
}

void Click::draw()
{
    _shapes.clear();
    const Layout &l = _layout;
    const bool running = isRunning();
    const osg::Vec4 color = sectionColor(_section);

    // The whole screen pulses on the beat, harder on the one.
    const float strength = (_accent ? ACCENT_PULSE : BEAT_PULSE) * _flash / 100.0f;
    const float pulse = running ? _pulse * _pulse * strength : 0.0f;
    drawRect(0, 0, _host->width, _host->height, mix(BACKGROUND, color, pulse));

    // The beat, as one digit two knob columns wide and the full height,
    // its segments in the lanes between the knobs. The copper runs down the
    // same lanes: on a lit segment it is a hairline through a solid bar.
    // Stopped, it waits on the 1.
    const int number = running ? _beat + 1 : 1;
    const osg::Vec4 ghost = faded(WHITE, 0.06f);
    osg::Vec4 lit = faded(TEXT, 0.3f);
    if (running)
    {
        lit = mix(_beat == 0 ? color : TEXT, WHITE, _pulse * 0.4f);
    }
    drawDigit(l.laneX[4], l.laneX[6], number % 10, lit, ghost);
    // 10 to 12: the tens' 1 alone, a lane to the left.
    if (_beatsPerBar >= 10)
    {
        const osg::Vec4 tens = number >= 10 ? lit : ghost;
        const float x = l.laneX[3];
        drawSegment(osg::Vec3(x, l.topY, 0), osg::Vec3(x, l.bandY[1], 0), tens);
        drawSegment(osg::Vec3(x, l.bandY[1], 0), osg::Vec3(x, l.bottomY, 0), tens);
    }

    // The beat cells, in the band between the middle rows: the only one
    // with no copper across it.
    const int ticks = ticksPerBeat(_subdivision);
    const float width = l.rightX - l.leftX;
    const float cell = (width - CELL_GAP * (_beatsPerBar - 1)) / _beatsPerBar;
    const float y = l.bandY[1];
    const float cellBottom = ticks > 0 ? y - 14 : y - 27;
    const float cellTop = ticks > 0 ? y + 40 : y + 27;
    const int tickNow = static_cast<int>(fractional(_beats) * ticks);
    for (int i = 0; i < _beatsPerBar; i++)
    {
        const float x0 = l.leftX + i * (cell + CELL_GAP);
        const osg::Vec4 beatColor = i == 0 ? color : TEXT;
        osg::Vec4 fill = i == 0 ? mix(CELL_IDLE, color, 0.25f) : CELL_IDLE;
        if (running && i == _beat)
        {
            fill = mix(beatColor, WHITE, _pulse * 0.5f);
        }
        else if (running && i < _beat)
        {
            fill = mix(CELL_IDLE, beatColor, 0.3f);
        }
        drawRect(x0, cellBottom, x0 + cell, cellTop, fill);
        for (int t = 0; t < ticks; t++)
        {
            const float tx = x0 + cell * t / ticks;
            const bool now = running && i == _beat && t == tickNow;
            drawRect(std::max(x0, tx - TICK_HALF), y - 38, std::min(x0 + cell, tx + TICK_HALF), y - 24,
                     now ? WHITE : CELL_IDLE);
        }
    }
    _shapes.commit();
}

void Click::drawDigit(float x0, float x1, int digit, const osg::Vec4 &lit, const osg::Vec4 &ghost)
{
    const Layout &l = _layout;
    const osg::Vec3 topLeft(x0, l.topY, 0), topRight(x1, l.topY, 0);
    const osg::Vec3 midLeft(x0, l.bandY[1], 0), midRight(x1, l.bandY[1], 0);
    const osg::Vec3 bottomLeft(x0, l.bottomY, 0), bottomRight(x1, l.bottomY, 0);
    const osg::Vec3 segments[7][2] = {
        {topLeft, topRight},
        {topRight, midRight},
        {midRight, bottomRight},
        {bottomLeft, bottomRight},
        {midLeft, bottomLeft},
        {topLeft, midLeft},
        {midLeft, midRight},
    };
    const uint8_t mask = DIGITS[std::clamp(digit, 0, 9)];
    for (int s = 0; s < 7; s++)
    {
        drawSegment(segments[s][0], segments[s][1], (mask >> s) & 1 ? lit : ghost);
    }
}

// A bar with pointed ends, as on a seven segment display.
void Click::drawSegment(const osg::Vec3 &from, const osg::Vec3 &to, const osg::Vec4 &color)
{
    osg::Vec3 along = to - from;
    along.normalize();
    const osg::Vec3 across(-along.y(), along.x(), 0);
    const osg::Vec3 a = from + along * SEGMENT_GAP;
    const osg::Vec3 b = to - along * SEGMENT_GAP;
    const osg::Vec3 a1 = a + (along + across) * SEGMENT_HALF;
    const osg::Vec3 a2 = a + (along - across) * SEGMENT_HALF;
    const osg::Vec3 b1 = b + (across - along) * SEGMENT_HALF;
    const osg::Vec3 b2 = b - (along + across) * SEGMENT_HALF;
    for (const osg::Vec3 &v : {a, a1, b1, a, b1, b, a, b, b2, a, b2, a2})
    {
        _shapes.add(v, color);
    }
}

void Click::drawRect(float x0, float y0, float x1, float y1, const osg::Vec4 &color)
{
    for (const osg::Vec3 &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0),
                               osg::Vec3(x0, y0, 0), osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0)})
    {
        _shapes.add(v, color);
    }
}

void Click::refreshTexts()
{
    const bool running = isRunning();
    const Layout &l = _layout;
    const float width = l.rightX - l.leftX;
    const int bar = std::max(_bar, 0) + 1;
    const Section *current = section(_section);

    const std::string name = current ? current->name : "BAR " + std::to_string(bar);
    if (name != _shownSectionName)
    {
        setText(_sectionName, name, _shownSectionName);
        fitText(_sectionName, SECTION_SIZE, width);
    }
    _sectionName->setColor(current ? sectionColor(_section) : TEXT);

    std::string left;
    osg::Vec4 leftColor = TEXT;
    if (current)
    {
        const int bars = barsLeft();
        left = bars == 1 ? "LAST BAR" : std::to_string(bars) + " BARS LEFT";
        if (bars == 1)
        {
            leftColor = running ? mix(RED, WHITE, _pulse * 0.6f) : RED;
        }
        else if (bars == 2)
        {
            leftColor = AMBER;
        }
    }
    if (left != _shownBarsLeft)
    {
        setText(_barsLeft, left, _shownBarsLeft);
        fitText(_barsLeft, BARS_LEFT_SIZE, width);
    }
    _barsLeft->setColor(leftColor);

    const Section *following = section((_section + 1) % std::max<int>(1, static_cast<int>(_config.sections.size())));
    setText(_next, following ? "NEXT  " + following->name : "", _shownNext);

    setText(_barCount, "BAR " + std::to_string(bar), _shownBarCount);
    _barCount->setColor(running ? TEXT : LABEL);

    const bool tempoKnown = _sync == Sync::INTERNAL || (_sync == Sync::MIDI && _clockRunning) ||
                            (_sync == Sync::LIVE && _liveConnected);
    const std::string bpm = tempoKnown ? std::to_string(static_cast<int>(std::lround(tempo()))) : "--";
    setText(_tempo, bpm + " BPM", _shownTempo);
    _tempo->setColor(running ? TEXT : LABEL);

    std::string sync = "INTERNAL";
    osg::Vec4 syncColor = LABEL;
    if (_sync == Sync::MIDI)
    {
        sync = _clockRunning ? "MIDI CLOCK" : "NO CLOCK";
        syncColor = _clockRunning ? LABEL : AMBER;
    }
    if (_sync == Sync::LIVE)
    {
        sync = _liveConnected ? "LIVE" : "NO LIVE";
        syncColor = _liveConnected ? LABEL : AMBER;
    }
    setText(_syncName, sync, _shownSync);
    _syncName->setColor(syncColor);

    const std::string readouts[4] = {
        "TEMPO " + std::to_string(static_cast<int>(std::lround(_config.bpm))),
        "BEATS " + std::to_string(_beatsPerBar),
        "SUB " + subdivisionLabel(_subdivision),
        "FLASH " + std::to_string(_flash) + "%",
    };
    for (size_t i = 0; i < _knobs.size(); i++)
    {
        Knob &knob = _knobs[i];
        setText(knob.readout, readouts[i], knob.shownReadout);
        knob.readout->setColor(knob.touched > 0 ? WHITE : LABEL);
    }
}

void Click::refreshKeys()
{
    const bool running = isRunning();
    const bool waiting = _sync == Sync::MIDI && _enabled && !_clockRunning;
    Key &start = _keys[START];
    std::string label = running ? "STOP" : waiting ? "WAITING" : "START";
    if (_sync == Sync::LIVE && !_liveConnected)
    {
        label = "NO LIVE";
    }
    setKeyLabel(start, label);
    osg::Vec4 color = waiting ? AMBER : IDLE_KEY;
    if (running)
    {
        color = mix(DIM_GREEN, _accent ? WHITE : GREEN, _pulse);
    }
    setKeyColor(start, rgb(color));
    setKeyColor(_keys[TAP], rgb(mix(IDLE_KEY, WHITE, _tapFlash)));
    for (int i : {RESET, PREV, NEXT})
    {
        setKeyColor(_keys[i], rgb(IDLE_KEY));
    }
}

void Click::setText(osgText::Text *text, const std::string &value, std::string &shown)
{
    if (value == shown)
    {
        return;
    }
    shown = value;
    text->setText(value, osgText::String::ENCODING_UTF8);
}

// Shrinks a long name to fit its band.
void Click::fitText(osgText::Text *text, float size, float width)
{
    text->setCharacterSize(size);
    const osg::BoundingBox box = text->getBoundingBox();
    const float measured = box.valid() ? box.xMax() - box.xMin() : 0.0f;
    if (measured > width)
    {
        text->setCharacterSize(size * width / measured);
    }
}

// Only on a change: a key's color is also its LED.
void Click::setKeyColor(Key &key, karl::sdk::Rgb color)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == key.shownColor)
    {
        return;
    }
    key.shownColor = packed;
    _host->setColor(_host, key.key, color);
}

void Click::setKeyLabel(Key &key, const std::string &label)
{
    if (label == key.shownLabel)
    {
        return;
    }
    key.shownLabel = label;
    _host->setLabel(_host, key.key, label.c_str());
}
