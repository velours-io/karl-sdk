#include "Orbits.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <chrono>
#include <random>

using namespace orbits;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;
    constexpr float TOP = PI / 2;

    // Around each knob: the knob covers 48 px, its neighbours are about
    // 200 px away. The label sits in the band between knob and orbit.
    constexpr float ORBIT_RADIUS = 76.0f;
    constexpr float MARKER_INNER = 68.0f;
    constexpr float MARKER_OUTER = 84.0f;
    constexpr float PLANET_RADIUS = 6.0f;
    constexpr float HALO_RADIUS = 16.0f;
    constexpr float TRAIL_TURN = 0.2f;
    constexpr float TRAIL_WIDTH = 2.5f;
    constexpr float LABEL_DROP = 61.0f;
    constexpr float LABEL_SIZE = 12.0f;
    constexpr float TITLE_SIZE = 13.0f;
    constexpr float PANEL_INSET = 6.0f;
    constexpr int CIRCLE_SEGMENTS = 72;
    constexpr int DISC_SEGMENTS = 16;

    // Knob travel per step of an edit, in radians. Velocity and length cover
    // their range in about half a turn.
    float stepOf(Param param)
    {
        switch (param)
        {
        case Param::RATE:
            return 0.35f;
        case Param::NOTE:
            return 0.3f;
        case Param::OCTAVE:
            return 0.6f;
        case Param::VELOCITY:
            return 0.025f;
        case Param::LENGTH:
            return 0.16f;
        case Param::CHANNEL:
            return 0.4f;
        default:
            return 0.3f;
        }
    }
    constexpr float MUTE_TURN = 0.3f;

    constexpr int MIN_OCTAVE = -3;
    constexpr int MAX_OCTAVE = 4;
    constexpr int LENGTH_STEP = 5;
    constexpr int MIN_LENGTH = 5;
    constexpr int MAX_LENGTH = 100;
    constexpr float MIN_GATE = 0.02f;

    constexpr int ACCENT = 24;
    constexpr float PREVIEW_SECONDS = 0.15f;
    constexpr float LINK_SECONDS = 0.6f;
    constexpr float CLOCK_TIMEOUT = 0.5f;
    constexpr float SAVE_DELAY = 1.0f;
    constexpr double BEATS_PER_BAR = 4.0;
    // A hair before the downbeat, so what sits on it plays on start.
    constexpr double EPSILON = 1e-6;

    struct Rate
    {
        double perBar;
        const char *label;
    };

    const Rate RATES[] = {
        {0.25, "4 BARS"},
        {0.5, "2 BARS"},
        {1, "1/BAR"},
        {2, "2/BAR"},
        {3, "3/BAR"},
        {4, "4/BAR"},
        {5, "5/BAR"},
        {6, "6/BAR"},
        {7, "7/BAR"},
        {8, "8/BAR"},
        {9, "9/BAR"},
        {10, "10/BAR"},
        {11, "11/BAR"},
        {12, "12/BAR"},
        {13, "13/BAR"},
        {14, "14/BAR"},
        {15, "15/BAR"},
        {16, "16/BAR"},
    };
    constexpr int RATE_COUNT = sizeof(RATES) / sizeof(RATES[0]);
    // RATES index of once a bar.
    constexpr int ONCE_A_BAR = 2;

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
    const osg::Vec4 MUTED(0.32f, 0.33f, 0.36f, 1.0f);
    const osg::Vec4 REFERENCE(0.40f, 0.41f, 0.45f, 1.0f);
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

    // The point at `angle` (radians, anticlockwise from 3 o'clock) on a
    // circle of `radius` around `center`.
    osg::Vec3 around(const osg::Vec3 &center, float angle, float radius)
    {
        return center + osg::Vec3(std::cos(angle), std::sin(angle), 0) * radius;
    }

    // Clockwise from 12 o'clock, `turn` 0..1 of the way round.
    float angleOfTurn(double turn)
    {
        return TOP - TWO_PI * static_cast<float>(turn);
    }

    // The internal clock: seconds since the first Orbits asked, one for every
    // Orbits in KARL, running whether they play or not. Same tempo, same bars.
    double sharedSeconds()
    {
        static const auto start = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    std::string syncName(Sync sync)
    {
        return sync == Sync::MIDI ? "midi" : sync == Sync::LIVE ? "live" : "internal";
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

Orbits::Orbits(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _sync(config.sync)
{
    auto scale = SCALES.find(config.scale);
    if (scale == SCALES.end())
    {
        host->log(host, ("Orbits: unknown scale '" + config.scale + "', minor-pentatonic instead.").c_str());
        scale = SCALES.find("minor-pentatonic");
    }
    _scale = &scale->second;

    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    // Every knob under the surface is an orbit: top row first, then left to
    // right.
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        Orbit orbit;
        if (!host->encoderCenter(host, encoder, &orbit.x, &orbit.y))
        {
            continue;
        }
        if (orbit.x >= 0 && orbit.y >= 0 && orbit.x <= host->width && orbit.y <= host->height)
        {
            orbit.encoder = encoder;
            _orbits.push_back(orbit);
        }
    }
    if (_orbits.empty())
    {
        host->log(host, "Orbits needs a surface over at least one knob (link and span, or x, y, width, height).");
        return;
    }
    std::sort(_orbits.begin(), _orbits.end(), [](const Orbit &a, const Orbit &b)
              { return std::abs(a.y - b.y) > 1 ? a.y > b.y : a.x < b.x; });

    // Something to hear on the first PLAY: 1, 2, 3... times a bar, up the
    // scale, all meeting again on the downbeat.
    const int size = static_cast<int>(_scale->size());
    for (size_t i = 0; i < _orbits.size(); i++)
    {
        host->claimEncoder(host, _orbits[i].encoder);
        _orbits[i].rate = std::min(ONCE_A_BAR + static_cast<int>(i), RATE_COUNT - 1);
        _orbits[i].degree = static_cast<int>(i) % size;
        _orbits[i].octave = std::min(static_cast<int>(i) / size, MAX_OCTAVE);
        _orbits[i].velocity = config.velocity;
        _orbits[i].channel = config.channel;
    }
    _ready = true;
    load();

    // "keys": {"play": [...], "note": [...], ...}, as the configurator places
    // them; the bottom row from the left otherwise.
    _playKey = karl::sdk::configKey(host, "play");
    if (_playKey < 0)
    {
        _playKey = host->keyIndex(host, karl::sdk::Edge::BOTTOM, 0);
    }
    host->claimKey(host, _playKey, 2);
    _holdKeys = {
        {Param::NOTE, "note", "NOTE", 2},
        {Param::OCTAVE, "octave", "OCTAVE", 3},
        {Param::VELOCITY, "velocity", "VELOCITY", 4},
        {Param::LENGTH, "length", "LENGTH", 5},
        {Param::CHANNEL, "channel", "MIDI CH", 6},
        {Param::MUTE, "mute", "MUTE", 7},
    };
    for (HoldKey &hold : _holdKeys)
    {
        hold.key = karl::sdk::configKey(host, hold.role);
        if (hold.key < 0)
        {
            hold.key = host->keyIndex(host, karl::sdk::Edge::BOTTOM, hold.fallbackSlot);
        }
        host->claimKey(host, hold.key, 1);
        host->setLabel(host, hold.key, hold.label);
    }

    host->subscribe(host, karl::sdk::LIVE_TRANSPORT);
    host->publish(host, karl::sdk::LIVE_TRANSPORT_GET, "{}");

    host->showEncoderBackground(host, false);
    buildPanel();
    auto geode = new osg::Geode;
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(1.5f));
    _markers.create(GL_LINES);
    _markers.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(3.0f));
    _bodies.create(GL_TRIANGLES);
    geode->addDrawable(_lines.geometry);
    geode->addDrawable(_bodies.geometry);
    geode->addDrawable(_markers.geometry);
    _scene->addChild(geode);

    for (Orbit &orbit : _orbits)
    {
        orbit.label = host->makeText(host, "", LABEL_SIZE, karl::sdk::Font::BOLD);
        orbit.label->setAlignment(osgText::Text::CENTER_CENTER);
        orbit.label->setPosition(osg::Vec3(orbit.x, orbit.y - LABEL_DROP, 0));
        _scene->addChild(orbit.label);
    }
    draw();
    refreshTexts();
    refreshKeys();
}

Orbits::~Orbits()
{
    noteOffAll();
    if (_dirty)
    {
        save();
    }
}

// A dark panel over the surface, the name in the top left corner and the
// tempo in the top right, both clear of the orbits.
void Orbits::buildPanel()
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

    // The corners are taken by the orbits. The free spots are the gaps
    // between four knobs: the name in the first, the tempo in the last (one
    // above the other when there is only one). A single row or column has no
    // gap and keeps the corners.
    std::vector<float> xs, ys;
    for (const Orbit &orbit : _orbits)
    {
        xs.push_back(orbit.x);
        ys.push_back(orbit.y);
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

    osg::Vec3 titleAt(x0 + 10, y1 - 14, 0), statusAt(x1 - 10, y1 - 14, 0);
    auto titleAlign = osgText::Text::LEFT_CENTER, statusAlign = osgText::Text::RIGHT_CENTER;
    if (xs.size() >= 2 && ys.size() >= 2)
    {
        const size_t n = xs.size();
        const float gapY = (ys[ys.size() - 1] + ys[ys.size() - 2]) / 2;
        const float stack = n == 2 ? 9.0f : 0.0f;
        titleAt = osg::Vec3((xs[0] + xs[1]) / 2, gapY + stack, 0);
        statusAt = osg::Vec3((xs[n - 2] + xs[n - 1]) / 2, gapY - stack, 0);
        titleAlign = statusAlign = osgText::Text::CENTER_CENTER;
    }

    _title = _host->makeText(_host, "ORBITS", TITLE_SIZE, karl::sdk::Font::BOLD);
    _title->setAlignment(titleAlign);
    _title->setColor(TITLE);
    _title->setPosition(titleAt);
    _scene->addChild(_title);

    _status = _host->makeText(_host, "", TITLE_SIZE, karl::sdk::Font::BOLD);
    _status->setAlignment(statusAlign);
    _status->setColor(TITLE);
    _status->setPosition(statusAt);
    _scene->addChild(_status);
}

void Orbits::frame(const Input &input, float)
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

void Orbits::handleKeys(const Input &input)
{
    if (keyState(input, _playKey) == KeyState::PUSHED)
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

    // ALT wins, then the first held key in _holdKeys' order.
    _editing = input.alt ? Param::RATE : Param::NONE;
    for (const HoldKey &hold : _holdKeys)
    {
        const KeyState state = keyState(input, hold.key);
        if (input.alt && state == KeyState::PUSHED)
        {
            if (hold.param == Param::NOTE)
            {
                randomizeNotes();
            }
            if (hold.param == Param::MUTE)
            {
                for (Orbit &orbit : _orbits)
                {
                    orbit.muted = false;
                }
                markDirty();
            }
        }
        if (_editing == Param::NONE && held(state))
        {
            _editing = hold.param;
        }
    }
    if (_editing != Param::MUTE)
    {
        for (Orbit &orbit : _orbits)
        {
            orbit.muteToggled = false;
        }
    }
}

void Orbits::handleKnobs(const Input &input)
{
    const bool borrowed = _editing != Param::NONE;
    for (Orbit &orbit : _orbits)
    {
        const int angle = input.angle[orbit.encoder];
        if (angle < 0)
        {
            continue;
        }
        const float knob = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(orbit.knob))
        {
            orbit.knob = knob;
            continue;
        }
        const float turned = std::remainder(knob - orbit.knob, TWO_PI);
        orbit.knob = knob;
        if (!borrowed)
        {
            orbit.gathered = 0;
            continue;
        }
        // The marker holds still while a key borrows the knob. Clockwise is
        // a falling angle, and counts up. Gathered, so jitter cancels out.
        orbit.offset -= turned;
        orbit.gathered -= turned;
        if (_editing == Param::MUTE)
        {
            if (!orbit.muteToggled && std::abs(orbit.gathered) >= MUTE_TURN)
            {
                orbit.muted = !orbit.muted;
                orbit.muteToggled = true;
                if (orbit.muted)
                {
                    noteOff(orbit);
                }
                markDirty();
            }
            continue;
        }
        const float step = stepOf(_editing);
        const int steps = static_cast<int>(orbit.gathered / step);
        if (steps != 0)
        {
            orbit.gathered -= steps * step;
            edit(orbit, _editing, steps);
        }
    }
}

void Orbits::edit(Orbit &orbit, Param param, int steps)
{
    markDirty();
    const int size = static_cast<int>(_scale->size());
    switch (param)
    {
    case Param::RATE:
        orbit.rate = std::clamp(orbit.rate + steps, 0, RATE_COUNT - 1);
        return;
    case Param::NOTE:
    {
        // Past the top of the scale goes on into the next octave, and back.
        const int top = (MAX_OCTAVE - MIN_OCTAVE + 1) * size - 1;
        const int position = std::clamp((orbit.octave - MIN_OCTAVE) * size + orbit.degree + steps, 0, top);
        orbit.octave = position / size + MIN_OCTAVE;
        orbit.degree = position % size;
        break;
    }
    case Param::OCTAVE:
        orbit.octave = std::clamp(orbit.octave + steps, MIN_OCTAVE, MAX_OCTAVE);
        break;
    case Param::VELOCITY:
        orbit.velocity = std::clamp(orbit.velocity + steps, 1, 127);
        break;
    case Param::LENGTH:
        orbit.length = std::clamp(orbit.length + steps * LENGTH_STEP, MIN_LENGTH, MAX_LENGTH);
        return;
    case Param::CHANNEL:
        orbit.channel = std::clamp(orbit.channel + steps, 1, 16);
        return;
    default:
        return;
    }
    // Heard while choosing, when nothing runs.
    if (!isRunning() && !orbit.muted)
    {
        play(orbit, orbit.velocity, PREVIEW_SECONDS);
    }
}

void Orbits::randomizeNotes()
{
    std::random_device device;
    std::mt19937 random(device());
    // Within two octaves above the root, where most of it stays musical.
    std::uniform_int_distribution<int> degree(0, static_cast<int>(_scale->size()) - 1), octave(0, 1);
    for (Orbit &orbit : _orbits)
    {
        orbit.degree = degree(random);
        orbit.octave = octave(random);
    }
    markDirty();
}

void Orbits::pressPlay()
{
    if (_sync == Sync::LIVE)
    {
        const std::string json = std::string("{\"playing\": ") + (_livePlaying ? "false" : "true") + "}";
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_SET, json.c_str());
        return;
    }
    // The clock runs on: starting joins it where it is, in phase with any
    // other Orbits already playing.
    _enabled = !_enabled;
    noteOffAll();
}

void Orbits::cycleSync()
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

bool Orbits::isRunning() const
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

float Orbits::tempo() const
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

float Orbits::markerTurn(const Orbit &orbit) const
{
    if (std::isnan(orbit.knob))
    {
        return 0;
    }
    double turn = fractional((TOP - (orbit.knob + orbit.offset)) / TWO_PI);
    if (_config.snap > 0)
    {
        turn = fractional(std::round(turn * _config.snap) / _config.snap);
    }
    return static_cast<float>(turn);
}

void Orbits::rewind(double beats)
{
    _beats = beats - EPSILON;
    _checked = _beats;
}

void Orbits::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    for (Orbit &orbit : _orbits)
    {
        orbit.flash = std::max(0.0f, orbit.flash - dt * 4.0f);
        if (orbit.sounding >= 0)
        {
            orbit.gateLeft -= dt;
            if (orbit.gateLeft <= 0)
            {
                noteOff(orbit);
            }
        }
    }
    for (Link &link : _links)
    {
        link.life -= dt / LINK_SECONDS;
    }
    _links.erase(std::remove_if(_links.begin(), _links.end(), [](const Link &link)
                                { return link.life <= 0; }),
                 _links.end());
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

void Orbits::advance(float dt)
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
            noteOffAll();
            break;
        }
        // Up to, never onto, the next tick: that one fires when it comes.
        _beats = _tickBeats + std::min(_sinceClockTick / _clockTickSeconds, 0.999f) / 24.0;
        break;
    }
    // Time that went by while stopped (a MIDI clock before PLAY) is not
    // owed: it would fire every orbit at once.
    if (!isRunning() || _beats <= _checked)
    {
        _checked = _beats;
        return;
    }
    fire(_checked, _beats);
    _checked = _beats;
}

// Every orbit whose planet passed its marker between `from` and `to`. Hits
// in the same frame are together to the ear: they are accented and linked.
void Orbits::fire(double from, double to)
{
    if (std::floor(to) > std::floor(from))
    {
        _beatFlash = 1.0f;
    }
    std::vector<int> hits;
    for (size_t i = 0; i < _orbits.size(); i++)
    {
        const Orbit &orbit = _orbits[i];
        const double perBar = RATES[orbit.rate].perBar;
        const double marker = markerTurn(orbit);
        // The marker counts as it is now, so moving it never fires.
        const double before = from / BEATS_PER_BAR * perBar - marker;
        const double after = to / BEATS_PER_BAR * perBar - marker;
        if (std::floor(after) > std::floor(before) && !orbit.muted)
        {
            hits.push_back(static_cast<int>(i));
        }
    }
    const int accent = hits.size() > 1 ? ACCENT : 0;
    for (size_t h = 0; h < hits.size(); h++)
    {
        Orbit &orbit = _orbits[hits[h]];
        // Its length is a share of the time to its next hit.
        const float period = 60.0f / std::max(20.0f, tempo()) * BEATS_PER_BAR / RATES[orbit.rate].perBar;
        play(orbit, std::clamp(orbit.velocity + accent, 1, 127), std::max(MIN_GATE, period * orbit.length / 100.0f));
        orbit.flash = 1.0f;
        if (h > 0)
        {
            _links.push_back({hits[h - 1], hits[h], 1.0f});
        }
    }
}

void Orbits::play(Orbit &orbit, int velocity, float seconds)
{
    noteOff(orbit);
    orbit.sounding = noteOf(orbit);
    orbit.soundingChannel = orbit.channel;
    orbit.gateLeft = seconds;
    _host->sendNote(_host, _config.port, orbit.channel, orbit.sounding, velocity);
}

void Orbits::noteOff(Orbit &orbit)
{
    if (orbit.sounding < 0)
    {
        return;
    }
    // Another orbit on the same note may still hold it: that one's off
    // comes later and wins, which is what you hear on a mono note anyway.
    _host->sendNote(_host, _config.port, orbit.soundingChannel, orbit.sounding, 0);
    orbit.sounding = -1;
}

void Orbits::noteOffAll()
{
    for (Orbit &orbit : _orbits)
    {
        noteOff(orbit);
    }
}

int Orbits::noteOf(const Orbit &orbit) const
{
    const int note = _config.root + 12 * orbit.octave + (*_scale)[orbit.degree];
    return std::clamp(note, 0, 127);
}

void Orbits::clock(int tick)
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
    // Tick 1 is the downbeat.
    _tickBeats = (tick - 1) / 24.0;
    if (!_clockRunning)
    {
        // A Continue, or a clock already running: from here, no backlog.
        _clockRunning = true;
        _beats = _tickBeats;
        _checked = _beats;
    }
    _lastClockTick = tick;
    _sinceClockTick = 0;
}

void Orbits::event(const std::string &name, const std::string &json)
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
        // In phase with Live's bars, from its song position.
        rewind(data.value("beats", 0.0));
    }
}

void Orbits::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Orbits::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

// The markers are not saved: they are where the knobs point.
void Orbits::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object() || !data.contains("orbits") || !data["orbits"].is_array())
    {
        _host->log(_host, ("Orbits: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    const auto &saved = data["orbits"];
    const int size = static_cast<int>(_scale->size());
    for (size_t i = 0; i < saved.size() && i < _orbits.size(); i++)
    {
        if (!saved[i].is_object())
        {
            continue;
        }
        Orbit &orbit = _orbits[i];
        orbit.rate = std::clamp(saved[i].value("rate", orbit.rate), 0, RATE_COUNT - 1);
        // Version 1 had no octave: its degree ran on up the octaves.
        const int degree = std::max(0, saved[i].value("degree", orbit.degree));
        const int octave = saved[i].value("octave", degree / size);
        orbit.degree = degree % size;
        orbit.octave = std::clamp(octave, MIN_OCTAVE, MAX_OCTAVE);
        orbit.velocity = std::clamp(saved[i].value("velocity", orbit.velocity), 1, 127);
        orbit.length = std::clamp(saved[i].value("length", orbit.length), MIN_LENGTH, MAX_LENGTH);
        orbit.channel = std::clamp(saved[i].value("channel", orbit.channel), 1, 16);
        orbit.muted = saved[i].value("muted", orbit.muted);
    }
    const std::string sync = data.value("sync", std::string());
    if (sync == "internal" || sync == "midi" || sync == "live")
    {
        _sync = sync == "midi" ? Sync::MIDI : sync == "live" ? Sync::LIVE : Sync::INTERNAL;
    }
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Orbits::save()
{
    _dirty = false;
    nlohmann::json saved = nlohmann::json::array();
    for (const Orbit &orbit : _orbits)
    {
        saved.push_back({{"rate", orbit.rate},
                         {"degree", orbit.degree},
                         {"octave", orbit.octave},
                         {"velocity", orbit.velocity},
                         {"length", orbit.length},
                         {"channel", orbit.channel},
                         {"muted", orbit.muted}});
    }
    const nlohmann::json data = {{"version", 2}, {"orbits", saved}, {"sync", syncName(_sync)}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Orbits: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Orbits: could not save " + path + ": " + error.message()).c_str());
    }
}

void Orbits::draw()
{
    _lines.clear();
    _markers.clear();
    _bodies.clear();

    auto disc = [&](const osg::Vec3 &center, float radius, const osg::Vec4 &color)
    {
        for (int s = 0; s < DISC_SEGMENTS; s++)
        {
            _bodies.add(center, color);
            _bodies.add(around(center, TWO_PI * s / DISC_SEGMENTS, radius), color);
            _bodies.add(around(center, TWO_PI * (s + 1) / DISC_SEGMENTS, radius), color);
        }
    };

    for (const Orbit &orbit : _orbits)
    {
        const osg::Vec3 center(orbit.x, orbit.y, 0);
        const osg::Vec4 hue = orbit.muted ? MUTED : hsv((noteOf(orbit) % 12) / 12.0f, 0.65f, 1.0f);

        // The orbit, faint, with the downbeat at 12 o'clock and, when the
        // markers snap, where they can land.
        const osg::Vec4 path = faded(hue, 0.3f);
        for (int s = 0; s < CIRCLE_SEGMENTS; s++)
        {
            _lines.add(around(center, TWO_PI * s / CIRCLE_SEGMENTS, ORBIT_RADIUS), path);
            _lines.add(around(center, TWO_PI * (s + 1) / CIRCLE_SEGMENTS, ORBIT_RADIUS), path);
        }
        if (_config.snap > 0 && _config.snap <= 32)
        {
            for (int s = 0; s < _config.snap; s++)
            {
                const float angle = angleOfTurn(static_cast<double>(s) / _config.snap);
                _lines.add(around(center, angle, ORBIT_RADIUS - 2), path);
                _lines.add(around(center, angle, ORBIT_RADIUS + 2), path);
            }
        }
        _lines.add(around(center, TOP, ORBIT_RADIUS + 4), REFERENCE);
        _lines.add(around(center, TOP, ORBIT_RADIUS + 9), REFERENCE);

        // The marker: where the knob points, snapped.
        const float markerAngle = angleOfTurn(markerTurn(orbit));
        const osg::Vec4 markerColor = mix(orbit.muted ? MUTED : faded(hue, 0.85f), WHITE, orbit.flash);
        _markers.add(around(center, markerAngle, MARKER_INNER - 3 * orbit.flash), markerColor);
        _markers.add(around(center, markerAngle, MARKER_OUTER + 3 * orbit.flash), markerColor);

        // The planet, its trail behind it (anticlockwise) and a halo when it
        // fires.
        // Stopped, the planets still follow the clock, dimmed.
        const float presence = isRunning() ? 1.0f : 0.35f;
        const double turn = fractional(_beats / BEATS_PER_BAR * RATES[orbit.rate].perBar);
        const float planetAngle = angleOfTurn(turn);
        constexpr int TRAIL_SEGMENTS = 16;
        for (int s = 0; s < TRAIL_SEGMENTS; s++)
        {
            const float a0 = planetAngle + TWO_PI * TRAIL_TURN * s / TRAIL_SEGMENTS;
            const float a1 = planetAngle + TWO_PI * TRAIL_TURN * (s + 1) / TRAIL_SEGMENTS;
            const osg::Vec4 c0 = faded(hue, presence * 0.5f * (1.0f - float(s) / TRAIL_SEGMENTS));
            const osg::Vec4 c1 = faded(hue, presence * 0.5f * (1.0f - float(s + 1) / TRAIL_SEGMENTS));
            const osg::Vec3 in0 = around(center, a0, ORBIT_RADIUS - TRAIL_WIDTH);
            const osg::Vec3 out0 = around(center, a0, ORBIT_RADIUS + TRAIL_WIDTH);
            const osg::Vec3 in1 = around(center, a1, ORBIT_RADIUS - TRAIL_WIDTH);
            const osg::Vec3 out1 = around(center, a1, ORBIT_RADIUS + TRAIL_WIDTH);
            _bodies.add(in0, c0);
            _bodies.add(out0, c0);
            _bodies.add(out1, c1);
            _bodies.add(in0, c0);
            _bodies.add(out1, c1);
            _bodies.add(in1, c1);
        }
        const osg::Vec3 planet = around(center, planetAngle, ORBIT_RADIUS);
        if (orbit.flash > 0)
        {
            disc(planet, PLANET_RADIUS + HALO_RADIUS * orbit.flash, faded(hue, 0.35f * orbit.flash));
        }
        disc(planet, PLANET_RADIUS, faded(mix(hue, WHITE, orbit.flash * 0.7f), presence));
    }

    // Orbits that fired together, linked planet to planet. The lines cross
    // knobs on the way, which hide that part: it is the ends that count.
    for (const Link &link : _links)
    {
        const Orbit &a = _orbits[link.a];
        const Orbit &b = _orbits[link.b];
        const osg::Vec4 color = faded(WHITE, 0.6f * link.life);
        _lines.add(around(osg::Vec3(a.x, a.y, 0), angleOfTurn(markerTurn(a)), ORBIT_RADIUS), color);
        _lines.add(around(osg::Vec3(b.x, b.y, 0), angleOfTurn(markerTurn(b)), ORBIT_RADIUS), color);
    }

    _lines.commit();
    _markers.commit();
    _bodies.commit();
}

void Orbits::refreshTexts()
{
    for (Orbit &orbit : _orbits)
    {
        const std::string text = labelOf(orbit);
        if (text != orbit.shownLabel)
        {
            orbit.shownLabel = text;
            orbit.label->setText(text, osgText::String::ENCODING_UTF8);
        }
        orbit.label->setColor(orbit.muted ? MUTED : TEXT);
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

// The note and rate, or while a key is held, what it edits.
std::string Orbits::labelOf(const Orbit &orbit) const
{
    if (orbit.muted)
    {
        return "MUTED";
    }
    const int note = noteOf(orbit);
    const std::string name = std::string(NOTE_NAMES[note % 12]) + std::to_string(note / 12 - 1);
    switch (_editing)
    {
    case Param::VELOCITY:
        return "VEL " + std::to_string(orbit.velocity);
    case Param::LENGTH:
        return "LEN " + std::to_string(orbit.length) + "%";
    case Param::CHANNEL:
        return "CH " + std::to_string(orbit.channel);
    case Param::NOTE:
    case Param::OCTAVE:
        return name;
    default:
        return name + "  " + RATES[orbit.rate].label;
    }
}

void Orbits::refreshKeys()
{
    const bool waiting = _sync == Sync::MIDI && _enabled && !_clockRunning;
    std::string playLabel = isRunning() ? "STOP" : waiting ? "WAITING" : "PLAY";
    if (_sync == Sync::LIVE && !_liveConnected)
    {
        playLabel = "NO LIVE";
    }
    if (playLabel != _shownPlayLabel)
    {
        _shownPlayLabel = playLabel;
        _host->setLabel(_host, _playKey, playLabel.c_str());
    }
    const osg::Vec4 playColor = isRunning() ? mix(GREEN, WHITE, _beatFlash) : waiting ? AMBER : IDLE_KEY;
    setKeyColor(_playKey, rgb(playColor), _shownPlayColor);
    for (HoldKey &hold : _holdKeys)
    {
        const osg::Vec4 lit = hold.param == Param::MUTE ? AMBER : WHITE;
        setKeyColor(hold.key, rgb(_editing == hold.param ? lit : IDLE_KEY), hold.shownColor);
    }
}

// Only on a change: a key's color is also its LED.
void Orbits::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}
