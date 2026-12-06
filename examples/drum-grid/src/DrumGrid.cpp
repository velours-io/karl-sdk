#include "DrumGrid.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>

using namespace drumgrid;
using karl::sdk::Edge;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float TWO_PI = 2 * 3.14159265358979f;

    // Clear of the 75 px label strips of the side keys we claim. The track
    // names take the left end, the 32 steps the rest, in beats of four.
    constexpr float SIDE_MARGIN = 80.0f;
    constexpr float NAME_X = 88.0f;
    constexpr float NAME_BAR = 3.0f;
    constexpr float NAME_WIDTH = 66.0f;
    constexpr float BEAT_GAP = 4.0f;
    constexpr float CELL_INSET = 2.0f;
    constexpr float ROW_INSET = 4.0f;
    constexpr float NAME_SIZE = 12.0f;
    // Off the middle of the row, where the copper runs on every other row,
    // and away from the knob on the row's edge.
    constexpr float NAME_SHIFT = 18.0f;
    // The readouts sit on the line between two tracks, halfway between two
    // knob rows, where they hide only the cells' edges.
    constexpr float READOUT_SIZE = 11.0f;
    constexpr float PILL_WIDTH = 88.0f;
    constexpr float PILL_HEIGHT = 15.0f;
    constexpr float LIT_SECONDS = 1.5f;

    // Knob travel per step of an edit, in radians. STEP moves the cursor one
    // step per 20 degrees.
    float stepOf(Param param)
    {
        switch (param)
        {
        case Param::STEP:
            return 0.35f;
        case Param::TRACK:
            return 0.5f;
        case Param::VELOCITY:
            return 0.025f;
        case Param::PROBABILITY:
            return 0.12f;
        case Param::RATCHET:
            return 0.5f;
        case Param::NUDGE:
            return 0.2f;
        case Param::NOTE:
            return 0.25f;
        case Param::LENGTH:
            return 0.3f;
        case Param::SWING:
            return 0.05f;
        case Param::TEMPO:
            return 0.05f;
        case Param::VOLUME:
            return 0.03f;
        case Param::SHIFT:
            return 0.4f;
        }
        return 0.3f;
    }

    // The knobs' rows 0 and 1, left to right. Rows 2 and 3 stay KARL's.
    const Param PARAMS[2][6] = {
        {Param::STEP, Param::TRACK, Param::VELOCITY, Param::PROBABILITY, Param::RATCHET, Param::NUDGE},
        {Param::NOTE, Param::LENGTH, Param::SWING, Param::TEMPO, Param::VOLUME, Param::SHIFT},
    };

    constexpr int PROBABILITY_STEP = 5;
    constexpr int NUDGE_STEP = 5;
    constexpr int MAX_NUDGE = 50;
    constexpr int MAX_RATCHET = 4;
    constexpr int MAX_SWING = 75;
    constexpr int PREVIEW_VELOCITY = 100;

    constexpr float MAX_GATE = 0.08f;
    constexpr float PREVIEW_SECONDS = 0.1f;
    constexpr float CLOCK_TIMEOUT = 0.5f;
    constexpr float SAVE_DELAY = 1.0f;
    // A long stall plays the last 16th it missed, not a burst of them.
    constexpr double MAX_CATCH_UP = 1.0;
    constexpr double EPSILON = 1e-6;

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 DIM_TEXT(0.55f, 0.56f, 0.6f, 1.0f);
    const osg::Vec4 MUTED(0.32f, 0.33f, 0.36f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);
    const osg::Vec4 OUTSIDE(0.035f, 0.036f, 0.045f, 1.0f);
    const osg::Vec4 PILL(0.02f, 0.02f, 0.03f, 0.88f);

    constexpr float COUNTER_WIDTH = 110.0f;
    constexpr float COUNTER_HEIGHT = 115.0f;
    constexpr float COUNTER_SIZE = 75.0f;
    constexpr float DOT_SIZE = 9.0f;
    constexpr float DOT_GAP = 7.0f;

    // One hue per track, kick warm to percussion pink.
    const float HUES[TRACKS] = {0.0f, 0.08f, 0.15f, 0.3f, 0.45f, 0.58f, 0.7f, 0.85f};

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

    osg::Vec4 scaled(const osg::Vec4 &color, float k)
    {
        return {color.r() * k, color.g() * k, color.b() * k, 1};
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

    bool pushed(const Input &input, int key)
    {
        return keyState(input, key) == KeyState::PUSHED;
    }

    std::string syncName(Sync sync)
    {
        return sync == Sync::MIDI ? "midi" : sync == Sync::LIVE ? "live" : "internal";
    }

    std::string signedPercent(int value)
    {
        return (value > 0 ? "+" : "") + std::to_string(value) + "%";
    }

    // The key "keys" names for `role`, else the fallback slot.
    int claim(const karl::sdk::Host *host, const std::string &role, Edge edge, int slot, int span)
    {
        int key = karl::sdk::configKey(host, role.c_str());
        if (key < 0)
        {
            key = host->keyIndex(host, edge, slot);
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

// Two triangles: only for a GL_TRIANGLES mesh.
void Mesh::quad(float x0, float y0, float x1, float y1, const osg::Vec4 &color)
{
    for (const auto &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0),
                          osg::Vec3(x0, y0, 0), osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0)})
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

DrumGrid::DrumGrid(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _bpm(config.bpm), _sync(config.sync), _swing(config.swing)
{
    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    std::random_device device;
    _seed = (static_cast<uint64_t>(device()) << 32) | device();

    for (int t = 0; t < TRACKS; t++)
    {
        _tracks[t].name = config.names[t];
        _tracks[t].note = config.notes[t];
        _tracks[t].channel = config.channels[t] > 0 ? config.channels[t] : config.channel;
        _tracks[t].color = hsv(HUES[t], 0.7f, 1.0f);
    }
    if (!load() && !configGroove())
    {
        defaultGroove();
    }
    layout();

    for (int row = 0; row < 2; row++)
    {
        for (int col = 0; col < 6; col++)
        {
            Knob knob;
            knob.param = PARAMS[row][col];
            knob.encoder = host->encoderIndex(host, row, col);
            if (knob.encoder < 0 || !host->encoderCenter(host, knob.encoder, &knob.x, &knob.y))
            {
                continue;
            }
            host->claimEncoder(host, knob.encoder);
            _knobs.push_back(knob);
        }
    }

    // "keys" in the control, as the configurator places them; otherwise
    // PLAY, ON/OFF and CLEAR on the top row, a select key per track down the
    // left and a mute key per track down the right, each beside its row.
    _play.key = claim(host, _play.role, Edge::TOP, _play.fallbackSlot, _play.span);
    _toggle.key = claim(host, _toggle.role, Edge::TOP, _toggle.fallbackSlot, _toggle.span);
    _clear.key = claim(host, _clear.role, Edge::TOP, _clear.fallbackSlot, _clear.span);
    _metro.key = claim(host, _metro.role, Edge::TOP, _metro.fallbackSlot, _metro.span);
    for (int t = 0; t < TRACKS; t++)
    {
        Track &track = _tracks[t];
        track.selectKey = claim(host, "track" + std::to_string(t + 1), Edge::LEFT, t, 1);
        track.muteKey = claim(host, "mute" + std::to_string(t + 1), Edge::RIGHT, t, 1);
        if (track.selectKey >= 0)
        {
            host->setLabel(host, track.selectKey, track.name.c_str());
        }
    }

    host->subscribe(host, karl::sdk::LIVE_TRANSPORT);
    host->publish(host, karl::sdk::LIVE_TRANSPORT_GET, "{}");

    host->showEncoderBackground(host, false);
    buildScene();
    draw();
    refreshTexts();
}

DrumGrid::~DrumGrid()
{
    noteOffAll();
    if (_dirty)
    {
        save();
    }
}

// One row per side key: the knobs stand on every other line between rows,
// so each knob hides the edge of two cells rather than the middle of one.
void DrumGrid::layout()
{
    float top = 683.5f, bottom = 116.5f;
    const int first = _host->encoderIndex(_host, 0, 0);
    const int last = _host->encoderIndex(_host, 3, 0);
    float x = 0, y0 = 0, y3 = 0;
    if (first >= 0 && last >= 0 && _host->encoderCenter(_host, first, &x, &y0) &&
        _host->encoderCenter(_host, last, &x, &y3) && y0 > y3)
    {
        top = y0;
        bottom = y3;
    }
    _rowHeight = (top - bottom) / 6;
    _top = top + _rowHeight;
    _gridLeft = SIDE_MARGIN + NAME_WIDTH;
    const float right = _host->width - SIDE_MARGIN;
    _cellWidth = (right - _gridLeft - (STEPS / 4 - 1) * BEAT_GAP) / STEPS;
}

// Two bars that sound right on the first PLAY: four on the floor, backbeat,
// eighth hats with an open one at the end of each bar, a few chance ghosts,
// and a 12 step percussion line drifting against the rest.
void DrumGrid::defaultGroove()
{
    auto set = [&](int track, std::initializer_list<int> steps, int velocity, int probability = 100, int ratchet = 1)
    {
        for (int s : steps)
        {
            Step &step = _tracks[track].steps[s];
            step = {true, velocity, probability, ratchet, 0};
        }
    };
    set(0, {0, 8, 16, 24}, 120);
    set(0, {27}, 95);
    set(0, {14}, 80, 40);
    set(1, {4, 12, 20, 28}, 115);
    set(1, {15}, 45, 50);
    set(1, {31}, 60, 100, 2);
    set(2, {12, 28}, 95);
    set(3, {0, 4, 8, 12, 16, 20, 24, 28}, 105);
    set(3, {2, 6, 10, 18, 22, 26}, 70);
    set(3, {7, 23}, 45, 50);
    set(3, {30}, 65, 100, 3);
    set(4, {14}, 90);
    set(5, {29}, 95);
    set(5, {30}, 85, 70);
    set(6, {10, 26}, 75, 70);
    set(7, {2, 5, 9}, 75, 80);
    _tracks[7].length = 12;
}

bool DrumGrid::configGroove()
{
    bool any = false;
    for (int t = 0; t < TRACKS; t++)
    {
        int s = 0;
        for (char c : _config.patterns[t])
        {
            if (c == '|' || s >= STEPS)
            {
                continue;
            }
            if (c == 'x' || c == 'X')
            {
                _tracks[t].steps[s] = {true, c == 'X' ? 120 : 100, 100, 1, 0};
            }
            s++;
        }
        if (s > 0)
        {
            _tracks[t].length = s;
            any = true;
        }
    }
    return any;
}

void DrumGrid::buildScene()
{
    auto cells = new osg::Geode;
    cells->getOrCreateStateSet()->setRenderBinDetails(1, "RenderBin");
    _cells.create(GL_TRIANGLES);
    cells->addDrawable(_cells.geometry);
    _scene->addChild(cells);

    auto overlay = new osg::Geode;
    overlay->getOrCreateStateSet()->setRenderBinDetails(2, "RenderBin");
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(2.0f));
    overlay->addDrawable(_lines.geometry);
    Mesh pills;
    pills.create(GL_TRIANGLES);
    for (const Knob &knob : _knobs)
    {
        const float y = knob.y - _rowHeight;
        pills.quad(knob.x - PILL_WIDTH / 2, y - PILL_HEIGHT / 2, knob.x + PILL_WIDTH / 2, y + PILL_HEIGHT / 2, PILL);
    }
    pills.commit();
    overlay->addDrawable(pills.geometry);
    _scene->addChild(overlay);

    auto texts = new osg::Group;
    texts->getOrCreateStateSet()->setRenderBinDetails(3, "RenderBin");
    for (int t = 0; t < TRACKS; t++)
    {
        Track &track = _tracks[t];
        track.nameText = _host->makeText(_host, track.name.c_str(), NAME_SIZE, karl::sdk::Font::BOLD);
        track.nameText->setAlignment(osgText::Text::LEFT_CENTER);
        // Even tracks have a knob row on their bottom edge, odd ones on top.
        const float shift = t % 2 == 0 ? NAME_SHIFT : -NAME_SHIFT;
        track.nameText->setPosition(osg::Vec3(NAME_X, rowTop(t) - _rowHeight / 2 + shift, 0));
        texts->addChild(track.nameText);
    }
    for (Knob &knob : _knobs)
    {
        knob.readout = _host->makeText(_host, "", READOUT_SIZE, karl::sdk::Font::BOLD);
        knob.readout->setAlignment(osgText::Text::CENTER_CENTER);
        knob.readout->setPosition(osg::Vec3(knob.x, knob.y - _rowHeight, 0));
        texts->addChild(knob.readout);
    }
    _scene->addChild(texts);

    _counter = new osg::Group;
    auto box = new osg::Geode;
    box->getOrCreateStateSet()->setRenderBinDetails(4, "RenderBin");
    _counterMesh.create(GL_TRIANGLES);
    box->addDrawable(_counterMesh.geometry);
    _counter->addChild(box);
    _beatText = _host->makeText(_host, "1", COUNTER_SIZE, karl::sdk::Font::BOLD);
    _beatText->setAlignment(osgText::Text::CENTER_CENTER);
    _beatText->setPosition(osg::Vec3(_host->width / 2, _host->height / 2 + 10, 0));
    _beatText->getOrCreateStateSet()->setRenderBinDetails(5, "RenderBin");
    _counter->addChild(_beatText);
    _scene->addChild(_counter);
}

void DrumGrid::frame(const Input &input, float dt)
{
    handleKeys(input);
    handleKnobs(input, dt);
    draw();
    drawCounter();
    refreshTexts();
    refreshKeys(input);
}

void DrumGrid::handleKeys(const Input &input)
{
    if (pushed(input, _play.key))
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
    if (pushed(input, _toggle.key))
    {
        toggleStep();
    }
    if (pushed(input, _metro.key))
    {
        _metronome = !_metronome;
        markDirty();
    }
    if (pushed(input, _clear.key))
    {
        if (input.alt)
        {
            for (Track &track : _tracks)
            {
                clearTrack(track);
            }
        }
        else
        {
            clearTrack(_tracks[_cursorTrack]);
        }
    }
    for (int t = 0; t < TRACKS; t++)
    {
        Track &track = _tracks[t];
        if (pushed(input, track.selectKey))
        {
            selectTrack(t);
        }
        if (!pushed(input, track.muteKey))
        {
            continue;
        }
        if (input.alt)
        {
            track.soloed = !track.soloed;
        }
        else
        {
            track.muted = !track.muted;
        }
        for (Track &other : _tracks)
        {
            if (!audible(other))
            {
                noteOff(other);
            }
        }
        markDirty();
    }
}

void DrumGrid::handleKnobs(const Input &input, float dt)
{
    for (Knob &knob : _knobs)
    {
        knob.lit = std::max(0.0f, knob.lit - dt);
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
        const float step = stepOf(knob.param);
        const int steps = static_cast<int>(knob.gathered / step);
        if (steps == 0)
        {
            continue;
        }
        knob.gathered -= steps * step;
        knob.lit = LIT_SECONDS;
        edit(knob.param, steps);
    }
}

void DrumGrid::edit(Param param, int steps)
{
    Track &track = _tracks[_cursorTrack];
    switch (param)
    {
    case Param::STEP:
        _cursorStep = std::clamp(_cursorStep + steps, 0, track.length - 1);
        return;
    case Param::TRACK:
        selectTrack(std::clamp(_cursorTrack + steps, 0, TRACKS - 1));
        return;
    case Param::VELOCITY:
    case Param::PROBABILITY:
    case Param::RATCHET:
    case Param::NUDGE:
        editStep(param, steps);
        return;
    case Param::NOTE:
        track.note = std::clamp(track.note + steps, 0, 127);
        preview(track, PREVIEW_VELOCITY);
        break;
    case Param::LENGTH:
        track.length = std::clamp(track.length + steps, 1, STEPS);
        _cursorStep = std::min(_cursorStep, track.length - 1);
        break;
    case Param::SWING:
        _swing = std::clamp(_swing + steps, 0, MAX_SWING);
        break;
    case Param::TEMPO:
        // Only KARL's own: a MIDI clock or Live sets the others.
        if (_sync != Sync::INTERNAL)
        {
            return;
        }
        _bpm = std::clamp(_bpm + steps, 20.0f, 300.0f);
        break;
    case Param::VOLUME:
        track.volume = std::clamp(track.volume + steps, 0, 100);
        break;
    case Param::SHIFT:
    {
        // Clockwise moves the pattern later, wrapping within the track.
        const int shift = ((steps % track.length) + track.length) % track.length;
        std::rotate(track.steps.begin(), track.steps.begin() + (track.length - shift),
                    track.steps.begin() + track.length);
        break;
    }
    }
    markDirty();
}

// Turning any of them on a step that is off turns it on first.
void DrumGrid::editStep(Param param, int steps)
{
    Track &track = _tracks[_cursorTrack];
    Step &step = track.steps[_cursorStep];
    markDirty();
    if (!step.on)
    {
        step.on = true;
        preview(track, step.velocity);
        return;
    }
    switch (param)
    {
    case Param::VELOCITY:
        step.velocity = std::clamp(step.velocity + steps, 1, 127);
        break;
    case Param::PROBABILITY:
        step.probability = std::clamp(step.probability + steps * PROBABILITY_STEP, PROBABILITY_STEP, 100);
        break;
    case Param::RATCHET:
        step.ratchet = std::clamp(step.ratchet + steps, 1, MAX_RATCHET);
        break;
    case Param::NUDGE:
        step.nudge = std::clamp(step.nudge + steps * NUDGE_STEP, -MAX_NUDGE, MAX_NUDGE);
        break;
    default:
        break;
    }
}

void DrumGrid::toggleStep()
{
    Track &track = _tracks[_cursorTrack];
    Step &step = track.steps[_cursorStep];
    step.on = !step.on;
    if (step.on)
    {
        preview(track, step.velocity);
    }
    markDirty();
}

void DrumGrid::clearTrack(Track &track)
{
    track.steps.fill(Step{});
    markDirty();
}

void DrumGrid::selectTrack(int track)
{
    _cursorTrack = track;
    _cursorStep = std::min(_cursorStep, _tracks[track].length - 1);
}

bool DrumGrid::audible(const Track &track) const
{
    const bool anySolo = std::any_of(_tracks.begin(), _tracks.end(), [](const Track &t)
                                     { return t.soloed; });
    return anySolo ? track.soloed : !track.muted;
}

void DrumGrid::pressPlay()
{
    if (_sync == Sync::LIVE)
    {
        const std::string json = std::string("{\"playing\": ") + (_livePlaying ? "false" : "true") + "}";
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_SET, json.c_str());
        return;
    }
    _enabled = !_enabled;
    noteOffAll();
    if (!_enabled)
    {
        return;
    }
    // New rolls for the chance steps. KARL's own clock starts from step 1;
    // a MIDI clock keeps its own place.
    _seed = _seed * 6364136223846793005ULL + 1442695040888963407ULL;
    if (_sync == Sync::INTERNAL)
    {
        rewind(0);
    }
}

void DrumGrid::cycleSync()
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

bool DrumGrid::isRunning() const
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

float DrumGrid::tempo() const
{
    switch (_sync)
    {
    case Sync::INTERNAL:
        return _bpm;
    case Sync::MIDI:
        return 60.0f / (_clockTickSeconds * 24.0f);
    case Sync::LIVE:
        return _liveTempo;
    }
    return _bpm;
}

void DrumGrid::rewind(double beats)
{
    _beats = beats - EPSILON;
    _checked = _beats * 4;
}

void DrumGrid::tick(float dt)
{
    for (Track &track : _tracks)
    {
        track.flash = std::max(0.0f, track.flash - dt * 5.0f);
        if (track.sounding >= 0)
        {
            track.gateLeft -= dt;
            if (track.gateLeft <= 0)
            {
                noteOff(track);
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

void DrumGrid::advance(float dt)
{
    switch (_sync)
    {
    case Sync::INTERNAL:
        if (_enabled)
        {
            _beats += dt * _bpm / 60.0;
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
            noteOffAll();
            break;
        }
        // Up to, never onto, the next tick: that one fires when it comes.
        _beats = _tickBeats + std::min(_sinceClockTick / _clockTickSeconds, 0.999f) / 24.0;
        break;
    }
    const double now = _beats * 4;
    // Time that went by while stopped is not owed.
    if (!isRunning())
    {
        _checked = now;
        return;
    }
    if (now <= _checked)
    {
        return;
    }
    if (std::floor(now / 4) > std::floor(_checked / 4))
    {
        _beatFlash = 1.0f;
    }
    fire(std::max(_checked, now - MAX_CATCH_UP), now);
    _checked = now;
}

// Every hit whose time falls in (from, to], in 16ths since the start. A hit
// sits at its 16th, odd 16ths late by the swing, moved by its nudge; its
// ratchets split what is left of the 16th into equal parts.
void DrumGrid::fire(double from, double to)
{
    const double delay = _swing / 100.0 * 0.5;
    const float sixteenth = 60.0f / std::max(20.0f, tempo()) / 4.0f;
    // A hit can land up to half a 16th early and about one and a half late.
    const long long first = std::max(0LL, static_cast<long long>(std::floor(from)) - 2);
    const long long last = static_cast<long long>(std::floor(to)) + 1;
    for (long long n = first; n <= last; n++)
    {
        const bool odd = n % 2 == 1;
        const double start = n + (odd ? delay : 0.0);
        const double span = odd ? 1.0 - delay : 1.0 + delay;
        for (int t = 0; t < TRACKS; t++)
        {
            Track &track = _tracks[t];
            const int index = static_cast<int>(n % track.length);
            const Step &step = track.steps[index];
            if (!step.on || !audible(track) || track.volume == 0)
            {
                continue;
            }
            const double spacing = span / step.ratchet;
            for (int k = 0; k < step.ratchet; k++)
            {
                const double time = start + step.nudge / 100.0 + k * spacing;
                if (time <= from || time > to)
                {
                    continue;
                }
                // One roll for the whole step, so its ratchets go together.
                if (!rolled(t, n, step.probability))
                {
                    break;
                }
                const int velocity = std::clamp(static_cast<int>(std::lround(step.velocity * track.volume / 100.0)), 1, 127);
                play(track, velocity, std::min(MAX_GATE, 0.8f * static_cast<float>(spacing) * sixteenth));
                track.flash = 1.0f;
                track.flashStep = index;
            }
        }
    }
}

// The same answer for a track's step on one pass, a new one on the next.
bool DrumGrid::rolled(int track, long long n, int probability) const
{
    if (probability >= 100)
    {
        return true;
    }
    uint64_t h = _seed ^ (static_cast<uint64_t>(n) * 0x9E3779B97F4A7C15ULL) ^
                 (static_cast<uint64_t>(track + 1) * 0xBF58476D1CE4E5B9ULL);
    h ^= h >> 31;
    h *= 0x94D049BB133111EBULL;
    h ^= h >> 29;
    return static_cast<int>(h % 100) < probability;
}

void DrumGrid::play(Track &track, int velocity, float seconds)
{
    noteOff(track);
    track.sounding = track.note;
    track.gateLeft = seconds;
    _host->sendNote(_host, _config.port, track.channel, track.sounding, velocity);
}

// Heard while editing, when nothing runs.
void DrumGrid::preview(Track &track, int velocity)
{
    if (isRunning() || !audible(track) || track.volume == 0)
    {
        return;
    }
    play(track, std::clamp(velocity * track.volume / 100, 1, 127), PREVIEW_SECONDS);
}

void DrumGrid::noteOff(Track &track)
{
    if (track.sounding < 0)
    {
        return;
    }
    _host->sendNote(_host, _config.port, track.channel, track.sounding, 0);
    track.sounding = -1;
}

void DrumGrid::noteOffAll()
{
    for (Track &track : _tracks)
    {
        noteOff(track);
    }
}

void DrumGrid::clock(int tick)
{
    if (_sync != Sync::MIDI)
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
        _checked = _beats * 4;
    }
    _lastClockTick = tick;
    _sinceClockTick = 0;
}

void DrumGrid::event(const std::string &name, const std::string &json)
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
        // In step with Live's bars, from its song position.
        _seed = _seed * 6364136223846793005ULL + 1442695040888963407ULL;
        rewind(data.value("beats", 0.0));
    }
}

void DrumGrid::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string DrumGrid::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

// What was edited on KARL wins over the control's options: the pattern, the
// notes, the tempo and the sync.
bool DrumGrid::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return false;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object() || !data.contains("tracks") || !data["tracks"].is_array())
    {
        _host->log(_host, ("Drum Grid: unreadable " + storagePath() + ", starting fresh").c_str());
        return false;
    }
    const std::string sync = data.value("sync", std::string());
    if (sync == "internal" || sync == "midi" || sync == "live")
    {
        _sync = sync == "midi" ? Sync::MIDI : sync == "live" ? Sync::LIVE : Sync::INTERNAL;
    }
    _bpm = std::clamp(data.value("bpm", _bpm), 20.0f, 300.0f);
    _swing = std::clamp(data.value("swing", _swing), 0, MAX_SWING);
    _metronome = data.value("metronome", _metronome);

    const auto &tracks = data["tracks"];
    for (size_t t = 0; t < tracks.size() && t < TRACKS; t++)
    {
        const auto &saved = tracks[t];
        if (!saved.is_object())
        {
            continue;
        }
        Track &track = _tracks[t];
        track.note = std::clamp(saved.value("note", track.note), 0, 127);
        track.length = std::clamp(saved.value("length", track.length), 1, STEPS);
        track.volume = std::clamp(saved.value("volume", track.volume), 0, 100);
        track.muted = saved.value("muted", track.muted);
        track.soloed = saved.value("soloed", track.soloed);
        if (!saved.contains("steps") || !saved["steps"].is_array())
        {
            continue;
        }
        // Each step as [on, velocity, probability, ratchet, nudge].
        const auto &steps = saved["steps"];
        for (size_t s = 0; s < steps.size() && s < STEPS; s++)
        {
            const auto &v = steps[s];
            if (!v.is_array() || v.size() < 5 || !v[0].is_number() || !v[1].is_number() || !v[2].is_number() ||
                !v[3].is_number() || !v[4].is_number())
            {
                continue;
            }
            Step &step = track.steps[s];
            step.on = v[0].get<int>() != 0;
            step.velocity = std::clamp(v[1].get<int>(), 1, 127);
            step.probability = std::clamp(v[2].get<int>(), PROBABILITY_STEP, 100);
            step.ratchet = std::clamp(v[3].get<int>(), 1, MAX_RATCHET);
            step.nudge = std::clamp(v[4].get<int>(), -MAX_NUDGE, MAX_NUDGE);
        }
    }
    return true;
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void DrumGrid::save()
{
    _dirty = false;
    nlohmann::json tracks = nlohmann::json::array();
    for (const Track &track : _tracks)
    {
        nlohmann::json steps = nlohmann::json::array();
        for (const Step &step : track.steps)
        {
            steps.push_back({step.on ? 1 : 0, step.velocity, step.probability, step.ratchet, step.nudge});
        }
        tracks.push_back({{"note", track.note},
                          {"length", track.length},
                          {"volume", track.volume},
                          {"muted", track.muted},
                          {"soloed", track.soloed},
                          {"steps", steps}});
    }
    const nlohmann::json data = {
        {"version", 1}, {"sync", syncName(_sync)}, {"bpm", _bpm}, {"swing", _swing}, {"metronome", _metronome}, {"tracks", tracks}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(1)))
        {
            _host->log(_host, ("Drum Grid: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Drum Grid: could not save " + path + ": " + error.message()).c_str());
    }
}

float DrumGrid::columnLeft(int step) const
{
    return _gridLeft + step * _cellWidth + (step / 4) * BEAT_GAP;
}

float DrumGrid::rowTop(int track) const
{
    return _top - track * _rowHeight;
}

// The grid crosses the copper lines of the flex everywhere: it fills the
// page, and the cells are big enough that a thin dark line through one does
// not hide what it shows.
void DrumGrid::draw()
{
    _cells.clear();
    _lines.clear();
    const long long now = isRunning() && _beats >= 0 ? static_cast<long long>(std::floor(_beats * 4)) : -1;

    for (int t = 0; t < TRACKS; t++)
    {
        const Track &track = _tracks[t];
        const osg::Vec4 hue = audible(track) ? track.color : MUTED;
        const float top = rowTop(t) - ROW_INSET;
        const float bottom = rowTop(t) - _rowHeight + ROW_INSET;
        const int playing = now >= 0 ? static_cast<int>(now % track.length) : -1;

        if (t == _cursorTrack)
        {
            _cells.quad(SIDE_MARGIN, bottom, SIDE_MARGIN + NAME_BAR, top, track.color);
        }

        for (int s = 0; s < STEPS; s++)
        {
            const float x0 = columnLeft(s) + CELL_INSET;
            const float x1 = columnLeft(s) + _cellWidth - CELL_INSET;
            if (s >= track.length)
            {
                _cells.quad(x0, bottom, x1, top, OUTSIDE);
                continue;
            }
            const Step &step = track.steps[s];
            if (!step.on)
            {
                // Bars and beats a shade lighter, to count by.
                const float shade = s % 16 == 0 ? 0.17f : s % 4 == 0 ? 0.12f : 0.08f;
                _cells.quad(x0, bottom, x1, top, scaled(hue, shade));
            }
            else
            {
                // Lit up to its probability, as bright as its velocity.
                const float level = bottom + (top - bottom) * step.probability / 100.0f;
                _cells.quad(x0, bottom, x1, top, scaled(hue, 0.2f));
                _cells.quad(x0, bottom, x1, level, scaled(hue, 0.35f + 0.65f * step.velocity / 127.0f));
                if (step.ratchet > 1)
                {
                    for (int k = 0; k < step.ratchet; k++)
                    {
                        const float cx = x0 + (x1 - x0) * (k + 0.5f) / step.ratchet;
                        _cells.quad(cx - 2, top - 9, cx + 2, top - 5, WHITE);
                    }
                }
                if (step.nudge != 0)
                {
                    const float cx = (x0 + x1) / 2;
                    const float to = cx + (x1 - x0) * step.nudge / 100.0f;
                    _cells.quad(std::min(cx, to), bottom + 3, std::max(cx, to), bottom + 6, WHITE);
                }
            }
            if (s == playing)
            {
                _cells.quad(x0, bottom, x1, top, faded(WHITE, 0.18f));
            }
            if (s == track.flashStep && track.flash > 0)
            {
                _cells.quad(x0, bottom, x1, top, faded(WHITE, 0.55f * track.flash));
            }
        }
    }

    // The cursor, outlined just outside its cell.
    const float x0 = columnLeft(_cursorStep) + CELL_INSET - 1;
    const float x1 = columnLeft(_cursorStep) + _cellWidth - CELL_INSET + 1;
    const float y1 = rowTop(_cursorTrack) - ROW_INSET + 1;
    const float y0 = rowTop(_cursorTrack) - _rowHeight + ROW_INSET - 1;
    const osg::Vec3 corners[] = {{x0, y0, 0}, {x1, y0, 0}, {x1, y1, 0}, {x0, y1, 0}};
    for (int i = 0; i < 4; i++)
    {
        _lines.add(corners[i], WHITE);
        _lines.add(corners[(i + 1) % 4], WHITE);
    }

    _cells.commit();
    _lines.commit();
}

void DrumGrid::drawCounter()
{
    _counter->setNodeMask(_metronome ? ~0u : 0u);
    if (!_metronome)
    {
        return;
    }
    const bool running = isRunning() && _beats >= 0;
    const int beat = running ? static_cast<int>(static_cast<long long>(std::floor(_beats)) % 4) : 0;
    const osg::Vec4 hue = beat == 0 ? AMBER : TEXT;
    const osg::Vec4 lit = running ? mix(hue, WHITE, _beatFlash) : DIM_TEXT;

    const float cx = _host->width / 2, cy = _host->height / 2;
    _counterMesh.clear();
    _counterMesh.quad(cx - COUNTER_WIDTH / 2, cy - COUNTER_HEIGHT / 2, cx + COUNTER_WIDTH / 2, cy + COUNTER_HEIGHT / 2, PILL);
    const float dotsWidth = 4 * DOT_SIZE + 3 * DOT_GAP;
    const float dotY = cy - COUNTER_HEIGHT / 2 + 14;
    for (int b = 0; b < 4; b++)
    {
        const float x = cx - dotsWidth / 2 + b * (DOT_SIZE + DOT_GAP);
        const osg::Vec4 color = running && b == beat ? lit : scaled(b == 0 ? AMBER : TEXT, 0.22f);
        _counterMesh.quad(x, dotY, x + DOT_SIZE, dotY + DOT_SIZE, color);
    }
    _counterMesh.commit();

    if (beat != _shownBeat)
    {
        _shownBeat = beat;
        _beatText->setText(std::to_string(beat + 1));
    }
    _beatText->setColor(lit);
}

std::string DrumGrid::readoutOf(Param param) const
{
    const Track &track = _tracks[_cursorTrack];
    const Step &step = track.steps[_cursorStep];
    switch (param)
    {
    case Param::STEP:
        return "STEP " + std::to_string(_cursorStep + 1) + "/" + std::to_string(track.length);
    case Param::TRACK:
        return track.name;
    case Param::VELOCITY:
        return step.on ? "VEL " + std::to_string(step.velocity) : "VEL --";
    case Param::PROBABILITY:
        return step.on ? "PROB " + std::to_string(step.probability) + "%" : "PROB --";
    case Param::RATCHET:
        return step.on ? "RATCHET " + std::to_string(step.ratchet) : "RATCHET --";
    case Param::NUDGE:
        return step.on ? "NUDGE " + signedPercent(step.nudge) : "NUDGE --";
    case Param::NOTE:
        return "NOTE " + std::to_string(track.note);
    case Param::LENGTH:
        return "LENGTH " + std::to_string(track.length);
    case Param::SWING:
        return "SWING " + std::to_string(_swing) + "%";
    case Param::TEMPO:
    {
        const std::string bpm = std::to_string(static_cast<int>(std::lround(tempo())));
        switch (_sync)
        {
        case Sync::INTERNAL:
            return bpm + " BPM";
        case Sync::MIDI:
            return _clockRunning ? "MIDI " + bpm : "MIDI --";
        case Sync::LIVE:
            return _liveConnected ? "LIVE " + bpm : "LIVE --";
        }
        return bpm;
    }
    case Param::VOLUME:
        return "VOL " + std::to_string(track.volume) + "%";
    case Param::SHIFT:
        return "SHIFT";
    }
    return "";
}

void DrumGrid::refreshTexts()
{
    for (int t = 0; t < TRACKS; t++)
    {
        Track &track = _tracks[t];
        const osg::Vec4 hue = audible(track) ? track.color : MUTED;
        track.nameText->setColor(t == _cursorTrack ? mix(hue, WHITE, 0.6f) : hue);
    }
    for (Knob &knob : _knobs)
    {
        const std::string text = readoutOf(knob.param);
        if (text != knob.shown)
        {
            knob.shown = text;
            knob.readout->setText(text, osgText::String::ENCODING_UTF8);
        }
        knob.readout->setColor(knob.lit > 0 ? TEXT : DIM_TEXT);
    }
}

void DrumGrid::refreshKeys(const Input &input)
{
    const bool waiting = _sync == Sync::MIDI && _enabled && !_clockRunning;
    std::string playLabel = isRunning() ? "STOP" : waiting ? "WAITING" : "PLAY";
    if (_sync == Sync::LIVE && !_liveConnected)
    {
        playLabel = "NO LIVE";
    }
    if (input.alt)
    {
        playLabel = _sync == Sync::MIDI ? "SYNC MIDI" : _sync == Sync::LIVE ? "SYNC LIVE" : "SYNC INT";
    }
    setKeyLabel(_play.key, playLabel, _play.shownLabel);
    const osg::Vec4 playColor = isRunning() ? mix(GREEN, WHITE, _beatFlash) : waiting ? AMBER : IDLE_KEY;
    setKeyColor(_play.key, rgb(playColor), _play.shownColor);

    const Track &cursor = _tracks[_cursorTrack];
    setKeyLabel(_toggle.key, "ON / OFF", _toggle.shownLabel);
    setKeyColor(_toggle.key, rgb(cursor.steps[_cursorStep].on ? cursor.color : IDLE_KEY), _toggle.shownColor);
    setKeyLabel(_clear.key, input.alt ? "CLEAR ALL" : "CLEAR", _clear.shownLabel);
    setKeyColor(_clear.key, rgb(IDLE_KEY), _clear.shownColor);
    setKeyLabel(_metro.key, "METRO", _metro.shownLabel);
    setKeyColor(_metro.key, rgb(_metronome ? AMBER : IDLE_KEY), _metro.shownColor);

    for (int t = 0; t < TRACKS; t++)
    {
        Track &track = _tracks[t];
        setKeyColor(track.selectKey, rgb(t == _cursorTrack ? track.color : scaled(track.color, 0.25f)),
                    track.shownSelectColor);
        const std::string muteLabel = input.alt || track.soloed ? "SOLO" : track.muted ? "MUTED" : "MUTE";
        setKeyLabel(track.muteKey, muteLabel, track.shownMuteLabel);
        const osg::Vec4 lit = track.soloed ? mix(track.color, WHITE, 0.4f) : track.color;
        const osg::Vec4 muteColor = audible(track) ? mix(lit, WHITE, 0.6f * track.flash) : scaled(track.color, 0.08f);
        setKeyColor(track.muteKey, rgb(muteColor), track.shownMuteColor);
    }
}

void DrumGrid::setKeyLabel(int key, const std::string &label, std::string &shown)
{
    if (key < 0 || label == shown)
    {
        return;
    }
    shown = label;
    _host->setLabel(_host, key, label.c_str());
}

// Only on a change: a key's color is also its LED.
void DrumGrid::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (key < 0 || packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}
