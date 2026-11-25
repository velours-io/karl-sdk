#include "Scope.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>

using namespace scope;
using karl::sdk::Input;
using karl::sdk::KeyState;
using karl::sdk::MidiMessage;
using karl::sdk::MidiType;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;

    // Where the knobs stand on a real KARL, for a host that can't say.
    constexpr float NOMINAL_ROW_Y[4] = {687, 498, 309, 120};
    constexpr float NOMINAL_COLUMN_X[6] = {165, 353, 541, 729, 917, 1105};
    constexpr float KNOB_RADIUS = 48.0f;
    // KARL's key labels along the top and bottom edges.
    constexpr float EDGE_BAR = 26.0f;
    constexpr float SIDE = 8.0f;
    // The pitch names sit left of the roll, clear of the first knob column.
    constexpr float ROLL_LEFT = 60.0f;

    constexpr int MIN_WINDOW = 2;
    constexpr int MAX_WINDOW = 20;
    constexpr int MIN_SPAN = 12;
    constexpr size_t MAX_NOTES = 2048;
    constexpr int PITCH_LABELS = 11;

    constexpr int CC_SLOTS = 8;
    constexpr double CC_SECONDS = 5.0;
    // A flood of one CC is drawn at this resolution, about a pixel.
    constexpr double CC_MERGE = 0.015;
    constexpr size_t CC_POINTS = 400;
    constexpr uint32_t EMPTY = 0xffffffff;

    constexpr int LOG_LINES = 10;
    constexpr int LOG_ROWS = 5;
    // Enough that a filtered log still fills.
    constexpr size_t LOG_KEEP = 256;
    constexpr double LOG_FADE = 8.0;

    constexpr double TEMPO_WINDOW = 2.0;
    constexpr double NO_CLOCK = 1.0;
    constexpr double JITTER_SECONDS = 5.0;
    constexpr float JITTER_RANGE = 20.0f;
    constexpr size_t JITTER_KEEP = 600;

    constexpr double LED_SECONDS = 0.25;
    constexpr float SAVE_DELAY = 1.0f;
    constexpr int DISC_SEGMENTS = 12;

    const char *const NOTE_NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 MUTED(0.32f, 0.33f, 0.36f, 1.0f);
    const osg::Vec4 TITLE(0.55f, 0.56f, 0.6f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);
    const osg::Vec4 PANEL(0.03f, 0.032f, 0.045f, 1.0f);
    const osg::Vec4 PANEL_EDGE(0.16f, 0.17f, 0.2f, 1.0f);
    const osg::Vec4 GRID(0.11f, 0.12f, 0.15f, 1.0f);
    const osg::Vec4 OCTAVE_LINE(0.2f, 0.21f, 0.25f, 1.0f);
    const osg::Vec4 CLOCK(0.45f, 0.75f, 1.0f, 1.0f);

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

    osg::Vec4 dimmed(const osg::Vec4 &color, float brightness)
    {
        return {color.r() * brightness, color.g() * brightness, color.b() * brightness, color.a()};
    }

    // Golden-ratio steps round the hue circle, so neighbouring channels,
    // the ones most often confused, are far apart.
    osg::Vec4 channelColor(int channel)
    {
        const float hue = std::fmod((channel - 1) * 0.618034f + 0.05f, 1.0f);
        return hsv(hue, 0.55f, 1.0f);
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

    double seconds()
    {
        static const auto start = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    std::string fixed(double value)
    {
        char text[32];
        std::snprintf(text, sizeof(text), "%.1f", value);
        return text;
    }

    std::string noteName(int note)
    {
        return std::string(NOTE_NAMES[note % 12]) + std::to_string(note / 12 - 1);
    }

    uint32_t keyOf(const MidiMessage &message)
    {
        return (static_cast<uint32_t>(message.port) << 16) | (static_cast<uint32_t>(message.channel) << 8) |
               message.number;
    }

    int channelIndex(int channel)
    {
        return std::clamp(channel, 1, 16) - 1;
    }

    // "NOTE  ch1  C3  vel 100", "OFF  ch1  C3", "CC  ch2  #7  64", "PC  ch1  5",
    // with the port in front when it isn't the first.
    std::string describe(const MidiMessage &message)
    {
        const std::string port = message.port > 0 ? "P" + std::to_string(message.port) + "  " : "";
        const std::string channel = "ch" + std::to_string(message.channel);
        switch (message.type)
        {
        case MidiType::NOTE:
            if (message.value == 0)
            {
                return port + "OFF  " + channel + "  " + noteName(message.number);
            }
            return port + "NOTE  " + channel + "  " + noteName(message.number) + "  vel " + std::to_string(message.value);
        case MidiType::CC:
            return port + "CC  " + channel + "  #" + std::to_string(message.number) + "  " +
                   std::to_string(message.value);
        case MidiType::PROGRAM_CHANGE:
            return port + "PC  " + channel + "  " + std::to_string(message.number);
        }
        return port + channel;
    }

    int claimed(const karl::sdk::Host *host, const char *role, int fallbackSlot)
    {
        int key = karl::sdk::configKey(host, role);
        if (key < 0)
        {
            key = host->keyIndex(host, karl::sdk::Edge::TOP, fallbackSlot);
        }
        if (key < 0)
        {
            host->log(host, (std::string("MIDI Scope: no key for ") + role).c_str());
            return -1;
        }
        host->claimKey(host, key, 1);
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

// Two triangles, for a GL_TRIANGLES mesh.
void Mesh::quad(float x0, float y0, float x1, float y1, const osg::Vec4 &color)
{
    for (const auto &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0), osg::Vec3(x0, y0, 0),
                          osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0)})
    {
        add(v, color);
    }
}

void Mesh::commit()
{
    static_cast<osg::DrawArrays *>(geometry->getPrimitiveSet(0))->setCount(vertices->size());
    vertices->dirty();
    colors->dirty();
    geometry->dirtyBound();
}

void Label::set(const std::string &value, const osg::Vec4 &color)
{
    if (value != shown)
    {
        shown = value;
        text->setText(value, osgText::String::ENCODING_UTF8);
    }
    if (color != shownColor)
    {
        shownColor = color;
        text->setColor(color);
    }
}

Scope::Scope(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group)
{
    _slots.fill(EMPTY);
    _seenAny.fill(-1e9);
    for (auto &port : _seenPort)
    {
        port.fill(-1e9);
    }
    _now = _view = seconds();

    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    _layout = readLayout();
    load();

    // The three settings on the first knobs of the top row.
    _knobs = {
        {Setting::WINDOW, 0, 0.3f},
        {Setting::CHANNEL, 1, 0.3f},
        {Setting::PORT, 2, 0.6f},
    };
    for (Knob &knob : _knobs)
    {
        knob.encoder = host->encoderIndex(host, 0, knob.column);
        knob.x = _layout.columnX[knob.column];
        knob.y = _layout.rowY[0];
        if (knob.encoder >= 0)
        {
            host->claimEncoder(host, knob.encoder);
        }
    }

    _pause.key = claimed(host, _pause.role, _pause.fallbackSlot);
    _clear.key = claimed(host, _clear.role, _clear.fallbackSlot);
    if (_clear.key >= 0)
    {
        host->setLabel(host, _clear.key, "CLEAR");
    }

    host->showEncoderBackground(host, false);
    buildStatic();

    auto geode = new osg::Geode;
    _fills.create(GL_TRIANGLES);
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(1.5f));
    geode->addDrawable(_fills.geometry);
    geode->addDrawable(_lines.geometry);
    _scene->addChild(geode);

    buildTexts();
    draw(0);
    refreshHeader();
    refreshKeys();
}

Scope::~Scope()
{
    if (_dirty)
    {
        save();
    }
}

Layout Scope::readLayout() const
{
    Layout layout;
    for (int row = 0; row < 4; row++)
    {
        layout.rowY[row] = NOMINAL_ROW_Y[row];
        const int encoder = _host->encoderIndex(_host, row, 0);
        float x, y;
        if (encoder >= 0 && _host->encoderCenter(_host, encoder, &x, &y))
        {
            layout.rowY[row] = y;
        }
    }
    for (int column = 0; column < 6; column++)
    {
        layout.columnX[column] = NOMINAL_COLUMN_X[column];
        const int encoder = _host->encoderIndex(_host, 0, column);
        float x, y;
        if (encoder >= 0 && _host->encoderCenter(_host, encoder, &x, &y))
        {
            layout.columnX[column] = x;
        }
    }
    const auto &rowY = layout.rowY;
    layout.headerBottom = rowY[0] + KNOB_RADIUS + 2;
    layout.headerTop = _host->height - EDGE_BAR - 2;
    // The roll runs behind the two top rows of knobs: they hide part of it,
    // the band between them shows it whole.
    layout.rollLeft = ROLL_LEFT;
    layout.rollRight = _host->width - SIDE;
    layout.rollBottom = rowY[1] - KNOB_RADIUS + 4;
    layout.rollTop = rowY[0] + KNOB_RADIUS - 2;
    // The free bands below, kept off the copper that runs along their edges.
    layout.ccBottom = rowY[2] + KNOB_RADIUS + 5;
    layout.ccTop = rowY[1] - KNOB_RADIUS - 8;
    layout.lowBottom = rowY[3] + KNOB_RADIUS + 4;
    layout.lowTop = rowY[2] - KNOB_RADIUS - 8;
    layout.footBottom = EDGE_BAR + 2;
    layout.footTop = rowY[3] - KNOB_RADIUS - 6;
    return layout;
}

// The panels that never move: the roll, a box per CC graph and the jitter
// graph's box. The copper's vertical lines cross all of them; they are thin
// next to the boxes and the bars, and nothing small sits on one on purpose.
void Scope::buildStatic()
{
    const Layout &l = _layout;
    Mesh panels, edges;
    panels.create(GL_TRIANGLES);
    edges.create(GL_LINES);
    auto box = [&](float x0, float y0, float x1, float y1)
    {
        panels.quad(x0, y0, x1, y1, PANEL);
        for (const auto &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0),
                              osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0), osg::Vec3(x0, y1, 0), osg::Vec3(x0, y0, 0)})
        {
            edges.add(v, PANEL_EDGE);
        }
    };
    box(l.rollLeft, l.rollBottom, l.rollRight, l.rollTop);
    const float slot = (_host->width - 2 * SIDE) / CC_SLOTS;
    for (int i = 0; i < CC_SLOTS; i++)
    {
        const float x0 = SIDE + i * slot + 4;
        box(x0, l.ccBottom, x0 + slot - 8, l.ccTop - 14);
    }
    box(l.columnX[4] - 50, l.lowBottom + 4, _host->width - SIDE - 4, l.lowTop - 4);
    panels.commit();
    edges.commit();

    auto geode = new osg::Geode;
    geode->addDrawable(panels.geometry);
    geode->addDrawable(edges.geometry);
    _scene->addChild(geode);
}

osg::ref_ptr<osgText::Text> Scope::addText(float size, karl::sdk::Font font, osgText::Text::AlignmentType alignment,
                                           const osg::Vec3 &position)
{
    osg::ref_ptr<osgText::Text> text = _host->makeText(_host, "", size, font);
    text->setAlignment(alignment);
    text->setPosition(position);
    _scene->addChild(text);
    return text;
}

void Scope::buildTexts()
{
    const Layout &l = _layout;
    const float headerMiddle = (l.headerBottom + l.headerTop) / 2;
    for (Knob &knob : _knobs)
    {
        knob.label.text = addText(13, karl::sdk::Font::BOLD, osgText::Text::CENTER_CENTER, osg::Vec3(knob.x, headerMiddle, 0));
    }

    // Channel numbers under the lights, which double as the colour key.
    const float ledLeft = (l.columnX[2] + l.columnX[3]) / 2 + 24;
    const float ledSpacing = (_host->width - 24 - ledLeft) / 15;
    for (int i = 0; i < 16; i++)
    {
        _ledLabels[i].text = addText(10, karl::sdk::Font::BOLD, osgText::Text::CENTER_CENTER,
                                     osg::Vec3(ledLeft + i * ledSpacing, l.headerBottom + 7, 0));
        _ledLabels[i].set(std::to_string(i + 1), TITLE);
    }

    _pitchLabels.resize(PITCH_LABELS);
    for (Label &label : _pitchLabels)
    {
        label.text = addText(11, karl::sdk::Font::BOLD, osgText::Text::RIGHT_CENTER, osg::Vec3());
    }

    const float slot = (_host->width - 2 * SIDE) / CC_SLOTS;
    for (int i = 0; i < CC_SLOTS; i++)
    {
        _ccLabels[i].text = addText(11, karl::sdk::Font::BOLD, osgText::Text::LEFT_CENTER,
                                    osg::Vec3(SIDE + i * slot + 6, l.ccTop - 5, 0));
    }

    // Two columns of five, newest at the top of the first.
    for (int i = 0; i < LOG_LINES; i++)
    {
        const float x = SIDE + 6 + (i / LOG_ROWS) * 300.0f;
        const float y = l.lowTop - 7 - (i % LOG_ROWS) * 16.0f;
        _logLabels[i].text = addText(12, karl::sdk::Font::BOLD, osgText::Text::LEFT_CENTER, osg::Vec3(x, y, 0));
    }

    const float clockX = l.columnX[3] - 80;
    _bpmLabel.text = addText(22, karl::sdk::Font::BOLD, osgText::Text::LEFT_CENTER, osg::Vec3(clockX, l.lowTop - 22, 0));
    _clockInfo.text = addText(11, karl::sdk::Font::BOLD, osgText::Text::LEFT_CENTER, osg::Vec3(clockX, l.lowBottom + 12, 0));
    // The jitter graph's scale, in ms, left of its box.
    const float jitterX = l.columnX[4] - 54;
    Label top, bottom;
    top.text = addText(10, karl::sdk::Font::REGULAR, osgText::Text::RIGHT_CENTER, osg::Vec3(jitterX, l.lowTop - 10, 0));
    top.set("+" + std::to_string(static_cast<int>(JITTER_RANGE)), MUTED);
    bottom.text = addText(10, karl::sdk::Font::REGULAR, osgText::Text::RIGHT_CENTER, osg::Vec3(jitterX, l.lowBottom + 10, 0));
    bottom.set("-" + std::to_string(static_cast<int>(JITTER_RANGE)), MUTED);

    const float footMiddle = (l.footBottom + l.footTop) / 2;
    Label title;
    title.text = addText(13, karl::sdk::Font::BOLD, osgText::Text::LEFT_CENTER, osg::Vec3(SIDE + 6, footMiddle, 0));
    title.set("MIDI SCOPE", TITLE);
    // Between the copper lines either side of the last knob column.
    _status.text = addText(13, karl::sdk::Font::BOLD, osgText::Text::RIGHT_CENTER,
                           osg::Vec3(l.columnX[5] + 92, footMiddle, 0));
}

void Scope::frame(const Input &input, float dt)
{
    _now = seconds();
    if (!_paused)
    {
        _view = _now;
    }
    handleKeys(input);
    handleKnobs(input);
    for (Knob &knob : _knobs)
    {
        knob.flash = std::max(0.0f, knob.flash - dt * 2.0f);
    }
    _clearFlash = std::max(0.0f, _clearFlash - dt * 4.0f);
    draw(dt);
    refreshHeader();
    refreshKeys();
}

void Scope::handleKeys(const Input &input)
{
    if (keyState(input, _pause.key) == KeyState::PUSHED)
    {
        _paused = !_paused;
        _view = _now;
    }
    if (keyState(input, _clear.key) == KeyState::PUSHED)
    {
        clear();
        _clearFlash = 1.0f;
    }
}

void Scope::handleKnobs(const Input &input)
{
    for (Knob &knob : _knobs)
    {
        if (knob.encoder < 0)
        {
            continue;
        }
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
        const int steps = static_cast<int>(knob.gathered / knob.step);
        if (steps != 0)
        {
            knob.gathered -= steps * knob.step;
            edit(knob, steps);
        }
    }
}

void Scope::edit(Knob &knob, int steps)
{
    switch (knob.setting)
    {
    case Setting::WINDOW:
        _window = std::clamp(_window + steps, MIN_WINDOW, MAX_WINDOW);
        break;
    case Setting::CHANNEL:
        _channel = std::clamp(_channel + steps, 0, 16);
        _slots.fill(EMPTY);
        break;
    case Setting::PORT:
        _port = std::clamp(_port + steps, -1, 1);
        _slots.fill(EMPTY);
        break;
    }
    knob.flash = 1.0f;
    markDirty();
}

void Scope::clear()
{
    _notes.clear();
    _held.clear();
    _ccs.clear();
    _slots.fill(EMPTY);
    _log.clear();
    _jitter.clear();
    _seenAny.fill(-1e9);
    for (auto &port : _seenPort)
    {
        port.fill(-1e9);
    }
}

bool Scope::passes(int port, int channel) const
{
    return (_port < 0 || port == _port) && (_channel == 0 || channel == _channel);
}

// While paused, nothing new is kept, so what is on show can still be
// filtered and zoomed. Note-offs still close their notes, which would
// otherwise grow on forever after.
void Scope::midiIn(const MidiMessage &message)
{
    _now = seconds();
    if (_paused)
    {
        if (message.type == MidiType::NOTE && message.value == 0)
        {
            noteOff(message, _now);
        }
        return;
    }
    _counted++;
    const int channel = channelIndex(message.channel);
    _seenAny[channel] = _now;
    if (static_cast<size_t>(message.port) < _seenPort.size())
    {
        _seenPort[message.port][channel] = _now;
    }
    _log.push_front({_now, message});
    if (_log.size() > LOG_KEEP)
    {
        _log.pop_back();
    }
    switch (message.type)
    {
    case MidiType::NOTE:
        if (message.value > 0)
        {
            noteOn(message, _now);
        }
        else
        {
            noteOff(message, _now);
        }
        break;
    case MidiType::CC:
        addCc(message, _now);
        break;
    case MidiType::PROGRAM_CHANGE:
        break;
    }
}

void Scope::noteOn(const MidiMessage &message, double now)
{
    // A second on without an off ends the first.
    noteOff(message, now);
    _held[keyOf(message)] = _frontSerial + _notes.size();
    _notes.push_back({now, INFINITY, message.port, message.channel, message.number, message.value});
    while (_notes.size() > MAX_NOTES)
    {
        _notes.pop_front();
        _frontSerial++;
    }
}

void Scope::noteOff(const MidiMessage &message, double now)
{
    const auto held = _held.find(keyOf(message));
    if (held == _held.end())
    {
        return;
    }
    if (held->second >= _frontSerial)
    {
        _notes[held->second - _frontSerial].end = now;
    }
    _held.erase(held);
}

void Scope::addCc(const MidiMessage &message, double now)
{
    CcTrack &track = _ccs[keyOf(message)];
    track.port = message.port;
    track.channel = message.channel;
    track.number = message.number;
    track.last = now;
    if (!track.history.empty() && now - track.history.back().time < CC_MERGE)
    {
        track.history.back().value = message.value;
        return;
    }
    track.history.push_back({now, message.value});
    if (track.history.size() > CC_POINTS)
    {
        track.history.pop_front();
    }
}

void Scope::clock(int tick)
{
    _now = seconds();
    if (tick == 0)
    {
        _transport = Transport::RUNNING;
        _ticks.clear();
        return;
    }
    if (tick < 0)
    {
        _transport = Transport::STOPPED;
        return;
    }
    if (_transport == Transport::UNKNOWN)
    {
        _transport = Transport::RUNNING;
    }
    if (!_ticks.empty())
    {
        const TickSample last = _ticks.back();
        const double elapsed = _now - last.time;
        if (tick == last.tick)
        {
            return;
        }
        if (tick < last.tick || elapsed > NO_CLOCK)
        {
            // The count started over, or the clock is back from a silence.
            _ticks.clear();
        }
        else if (_bpm > 0)
        {
            // Ticks reach the plugin once a frame at most, so this is how
            // late each one was against the tempo, give or take a frame.
            const double interval = elapsed / (tick - last.tick);
            const double period = 60.0 / (_bpm * 24.0);
            _jitter.push_back({_now, static_cast<float>((interval - period) * 1000.0)});
            if (_jitter.size() > JITTER_KEEP)
            {
                _jitter.pop_front();
            }
        }
    }
    _ticks.push_back({_now, tick});
    while (_ticks.size() > 2 && _ticks.front().time < _now - TEMPO_WINDOW)
    {
        _ticks.pop_front();
    }
    // The tempo over the last two seconds of ticks: smooth, and it follows a
    // change within that.
    const TickSample &first = _ticks.front();
    const double span = _now - first.time;
    if (_ticks.size() >= 2 && span > 0.2)
    {
        _bpm = static_cast<float>(60.0 * (tick - first.tick) / (24.0 * span));
    }
}

void Scope::tick(float dt)
{
    _now = seconds();
    if (!_paused)
    {
        _view = _now;
        prune(_now);
    }
    // The clock stays live while paused.
    while (!_jitter.empty() && _jitter.front().time < _now - JITTER_SECONDS)
    {
        _jitter.pop_front();
    }
    _countSeconds += dt;
    if (_countSeconds >= 1.0f)
    {
        _rate = static_cast<int>(std::lround(_counted / _countSeconds));
        _counted = 0;
        _countSeconds = 0;
    }
    if (_dirty)
    {
        _saveIn -= dt;
        if (_saveIn <= 0)
        {
            save();
        }
    }
}

void Scope::prune(double now)
{
    const double oldest = now - MAX_WINDOW - 1;
    while (!_notes.empty() && _notes.front().end < oldest)
    {
        _notes.pop_front();
        _frontSerial++;
    }
    // One point older than the graph stays: its value runs into view.
    for (auto &entry : _ccs)
    {
        auto &history = entry.second.history;
        while (history.size() > 1 && history[1].time < now - CC_SECONDS)
        {
            history.pop_front();
        }
    }
}

void Scope::assignSlots()
{
    std::vector<const CcTrack *> recent;
    std::vector<uint32_t> keys;
    for (const auto &entry : _ccs)
    {
        if (passes(entry.second.port, entry.second.channel))
        {
            recent.push_back(&entry.second);
            keys.push_back(entry.first);
        }
    }
    std::vector<size_t> order(recent.size());
    for (size_t i = 0; i < order.size(); i++)
    {
        order[i] = i;
    }
    const size_t count = std::min<size_t>(CC_SLOTS, order.size());
    std::partial_sort(order.begin(), order.begin() + count, order.end(), [&](size_t a, size_t b)
                      { return recent[a]->last > recent[b]->last; });
    std::vector<uint32_t> wanted;
    for (size_t i = 0; i < count; i++)
    {
        wanted.push_back(keys[order[i]]);
    }

    for (uint32_t &slot : _slots)
    {
        if (std::find(wanted.begin(), wanted.end(), slot) == wanted.end())
        {
            slot = EMPTY;
        }
    }
    for (uint32_t key : wanted)
    {
        if (std::find(_slots.begin(), _slots.end(), key) != _slots.end())
        {
            continue;
        }
        *std::find(_slots.begin(), _slots.end(), EMPTY) = key;
    }
}

void Scope::draw(float dt)
{
    _fills.clear();
    _lines.clear();
    drawRoll(dt);
    drawCcs();
    drawClock();
    drawLog();
    drawLeds();
    _fills.commit();
    _lines.commit();
}

void Scope::drawRoll(float dt)
{
    const Layout &l = _layout;
    const float width = l.rollRight - l.rollLeft;
    const double from = _view - _window;
    auto xOf = [&](double time)
    { return l.rollRight - static_cast<float>((_view - time) / _window) * width; };

    // The range follows the notes in view, at least an octave, eased so it
    // doesn't jump with every note.
    int low = 128, high = -1;
    for (const Note &note : _notes)
    {
        if (note.end >= from && note.start <= _view && passes(note.port, note.channel))
        {
            low = std::min<int>(low, note.pitch);
            high = std::max<int>(high, note.pitch);
        }
    }
    if (high >= 0)
    {
        float targetLow = static_cast<float>(low), targetHigh = static_cast<float>(high);
        const float missing = MIN_SPAN - (targetHigh - targetLow);
        if (missing > 0)
        {
            targetLow -= missing / 2;
            targetHigh += missing / 2;
        }
        const float ease = std::min(1.0f, dt * 6.0f);
        _low += (targetLow - _low) * ease;
        _high += (targetHigh - _high) * ease;
    }
    const float rowHeight = (l.rollTop - l.rollBottom) / (_high - _low + 1);
    auto yOf = [&](float pitch)
    { return l.rollBottom + (pitch - _low + 0.5f) * rowHeight; };

    for (int second = 1; second < _window; second++)
    {
        const float x = l.rollRight - second * width / _window;
        _lines.add(osg::Vec3(x, l.rollBottom, 0), GRID);
        _lines.add(osg::Vec3(x, l.rollTop, 0), GRID);
    }
    size_t used = 0;
    for (int c = static_cast<int>(std::ceil(_low / 12.0f)) * 12; c <= _high && used < _pitchLabels.size(); c += 12)
    {
        const float y = yOf(static_cast<float>(c));
        if (c < 0 || y < l.rollBottom || y > l.rollTop)
        {
            continue;
        }
        _lines.add(osg::Vec3(l.rollLeft, y - rowHeight / 2, 0), OCTAVE_LINE);
        _lines.add(osg::Vec3(l.rollRight, y - rowHeight / 2, 0), OCTAVE_LINE);
        _pitchLabels[used].text->setPosition(osg::Vec3(l.rollLeft - 6, y, 0));
        _pitchLabels[used].set(noteName(c), TITLE);
        used++;
    }
    for (; used < _pitchLabels.size(); used++)
    {
        _pitchLabels[used].set("", TITLE);
    }

    const float half = std::clamp(rowHeight * 0.38f, 1.0f, 7.0f);
    for (const Note &note : _notes)
    {
        if (note.end < from || note.start > _view || !passes(note.port, note.channel))
        {
            continue;
        }
        const float y = yOf(note.pitch);
        if (y - half < l.rollBottom || y + half > l.rollTop)
        {
            continue;
        }
        const bool sounding = note.end > _view;
        const float x0 = std::max(l.rollLeft, xOf(note.start));
        const float x1 = std::max(x0 + 2, sounding ? l.rollRight : xOf(note.end));
        const float brightness = 0.25f + 0.75f * note.velocity / 127.0f;
        _fills.quad(x0, y - half, x1, y + half, dimmed(channelColor(note.channel), brightness));
        if (sounding)
        {
            _fills.quad(x1 - 3, y - half - 1, x1, y + half + 1, faded(WHITE, brightness));
        }
    }
}

void Scope::drawCcs()
{
    // Nothing new is kept while paused, so this only follows the filters then.
    assignSlots();
    const Layout &l = _layout;
    const float slot = (_host->width - 2 * SIDE) / CC_SLOTS;
    const float y0 = l.ccBottom + 2, y1 = l.ccTop - 16;
    for (int i = 0; i < CC_SLOTS; i++)
    {
        const auto found = _ccs.find(_slots[i]);
        if (found == _ccs.end() || !passes(found->second.port, found->second.channel))
        {
            _ccLabels[i].set("CC  --", MUTED);
            continue;
        }
        const CcTrack &track = found->second;
        const float x0 = SIDE + i * slot + 5, x1 = x0 + slot - 10;
        auto xOf = [&](double time)
        { return x1 - static_cast<float>((_view - time) / CC_SECONDS) * (x1 - x0); };
        auto yOf = [&](int value)
        { return y0 + value / 127.0f * (y1 - y0); };

        const osg::Vec4 color = channelColor(track.channel);
        int value = -1;
        float lastY = 0;
        for (size_t p = 0; p < track.history.size(); p++)
        {
            const CcPoint &point = track.history[p];
            if (point.time > _view)
            {
                break;
            }
            const double next = p + 1 < track.history.size() ? std::min(track.history[p + 1].time, _view) : _view;
            const float xa = std::max(x0, xOf(point.time));
            const float xb = xOf(next);
            value = point.value;
            if (xb < x0)
            {
                continue;
            }
            const float y = yOf(point.value);
            _fills.quad(xa, y0, xb, y, faded(color, 0.22f));
            if (p > 0 && xa > x0)
            {
                _lines.add(osg::Vec3(xa, lastY, 0), color);
                _lines.add(osg::Vec3(xa, y, 0), color);
            }
            _lines.add(osg::Vec3(xa, y, 0), color);
            _lines.add(osg::Vec3(xb, y, 0), color);
            lastY = y;
        }
        const std::string port = track.port > 0 ? "P" + std::to_string(track.port) + "  " : "";
        const std::string shown = value < 0 ? "--" : std::to_string(value);
        _ccLabels[i].set(port + "CH " + std::to_string(track.channel) + "  CC " + std::to_string(track.number) + "  = " + shown,
                         mix(color, WHITE, 0.5f));
    }
}

// The clock stays live while paused: it has no history to inspect.
void Scope::drawClock()
{
    const bool ticking = !_ticks.empty() && _now - _ticks.back().time < NO_CLOCK;
    _bpmLabel.set(ticking && _bpm > 0 ? fixed(_bpm) + " BPM" : "NO CLOCK", ticking ? TEXT : MUTED);

    std::string info = _transport == Transport::RUNNING   ? "RUNNING"
                       : _transport == Transport::STOPPED ? "STOPPED"
                                                          : "NO START YET";
    if (!_jitter.empty())
    {
        double squares = 0;
        for (const Jitter &jitter : _jitter)
        {
            squares += jitter.ms * jitter.ms;
        }
        info += "   JITTER " + fixed(std::sqrt(squares / _jitter.size())) + " MS";
    }
    _clockInfo.set(info, TITLE);

    const Layout &l = _layout;
    const float x0 = l.columnX[4] - 50 + 2, x1 = _host->width - SIDE - 6;
    const float y0 = l.lowBottom + 6, y1 = l.lowTop - 6;
    const float middle = (y0 + y1) / 2;
    _lines.add(osg::Vec3(x0, middle, 0), OCTAVE_LINE);
    _lines.add(osg::Vec3(x1, middle, 0), OCTAVE_LINE);
    for (const Jitter &jitter : _jitter)
    {
        const float x = x1 - static_cast<float>((_now - jitter.time) / JITTER_SECONDS) * (x1 - x0);
        if (x < x0)
        {
            continue;
        }
        const float y = middle + std::clamp(jitter.ms / JITTER_RANGE, -1.0f, 1.0f) * (y1 - middle);
        _lines.add(osg::Vec3(x, middle, 0), faded(CLOCK, 0.5f));
        _lines.add(osg::Vec3(x, y, 0), CLOCK);
    }
}

void Scope::drawLog()
{
    int line = 0;
    for (const Logged &logged : _log)
    {
        if (line == LOG_LINES)
        {
            break;
        }
        if (logged.time > _view || !passes(logged.message.port, logged.message.channel))
        {
            continue;
        }
        const float age = static_cast<float>((_view - logged.time) / LOG_FADE);
        const float alpha = std::clamp(1.0f - age, 0.3f, 1.0f) * (1.0f - line * 0.06f);
        _logLabels[line].set(describe(logged.message), faded(mix(channelColor(logged.message.channel), WHITE, 0.45f), alpha));
        line++;
    }
    for (; line < LOG_LINES; line++)
    {
        _logLabels[line].set("", TEXT);
    }
}

void Scope::drawLeds()
{
    const Layout &l = _layout;
    const float ledLeft = (l.columnX[2] + l.columnX[3]) / 2 + 24;
    const float ledSpacing = (_host->width - 24 - ledLeft) / 15;
    const float y = l.headerTop - 8;
    for (int i = 0; i < 16; i++)
    {
        const osg::Vec3 center(ledLeft + i * ledSpacing, y, 0);
        const bool shown = _channel == 0 || _channel == i + 1;
        const double seen = _port < 0 ? _seenAny[i] : _seenPort[_port][i];
        const float flash = shown ? std::clamp(static_cast<float>(1.0 - (_view - seen) / LED_SECONDS), 0.0f, 1.0f) : 0.0f;
        const osg::Vec4 color = shown ? mix(dimmed(channelColor(i + 1), 0.3f), mix(channelColor(i + 1), WHITE, 0.3f), flash)
                                      : faded(MUTED, 0.4f);
        const float radius = 5.0f + 1.5f * flash;
        for (int s = 0; s < DISC_SEGMENTS; s++)
        {
            const float a0 = TWO_PI * s / DISC_SEGMENTS, a1 = TWO_PI * (s + 1) / DISC_SEGMENTS;
            _fills.add(center, color);
            _fills.add(center + osg::Vec3(std::cos(a0), std::sin(a0), 0) * radius, color);
            _fills.add(center + osg::Vec3(std::cos(a1), std::sin(a1), 0) * radius, color);
        }
        _ledLabels[i].set(std::to_string(i + 1), shown ? TITLE : MUTED);
    }
}

void Scope::refreshHeader()
{
    for (Knob &knob : _knobs)
    {
        std::string text;
        switch (knob.setting)
        {
        case Setting::WINDOW:
            text = "TIME " + std::to_string(_window) + " S";
            break;
        case Setting::CHANNEL:
            text = _channel == 0 ? "CH ALL" : "CH " + std::to_string(_channel);
            break;
        case Setting::PORT:
            text = _port < 0 ? "PORT ALL" : "PORT " + std::to_string(_port);
            break;
        }
        knob.label.set(text, mix(TITLE, WHITE, knob.flash));
    }
    if (_paused)
    {
        _status.set("PAUSED", AMBER);
        return;
    }
    _status.set(std::to_string(_rate) + " MSG/S", TITLE);
}

void Scope::refreshKeys()
{
    const std::string pauseLabel = _paused ? "PAUSED" : "PAUSE";
    if (_pause.key >= 0 && pauseLabel != _pause.shownLabel)
    {
        _pause.shownLabel = pauseLabel;
        _host->setLabel(_host, _pause.key, pauseLabel.c_str());
    }
    setKeyColor(_pause.key, rgb(_paused ? AMBER : IDLE_KEY), _pause.shownColor);
    setKeyColor(_clear.key, rgb(mix(IDLE_KEY, WHITE, _clearFlash)), _clear.shownColor);
}

// Only on a change: a key's color is also its LED.
void Scope::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (key < 0 || packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}

void Scope::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Scope::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void Scope::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("MIDI Scope: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    _window = std::clamp(data.value("window", _window), MIN_WINDOW, MAX_WINDOW);
    _channel = std::clamp(data.value("channel", _channel), 0, 16);
    _port = std::clamp(data.value("port", _port), -1, 1);
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// settings rather than half of these.
void Scope::save()
{
    _dirty = false;
    const nlohmann::json data = {{"version", 1}, {"window", _window}, {"channel", _channel}, {"port", _port}};
    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("MIDI Scope: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("MIDI Scope: could not save " + path + ": " + error.message()).c_str());
    }
}
