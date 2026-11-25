#include "EarTrainer.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

using namespace eartrainer;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;

    // The settings arcs and the dial share one gauge: from 8 o'clock round
    // to 4 o'clock, clockwise. The gap at the bottom keeps the dial's lowest
    // answers above the copper line that runs under row 1's knobs.
    constexpr float GAUGE_START = 210.0f * PI / 180.0f;
    constexpr float GAUGE_SWEEP = 240.0f * PI / 180.0f;

    constexpr float ARC_RADIUS = 58.0f;
    constexpr float DIAL_DOT_RADIUS = 58.0f;
    constexpr float DIAL_LABEL_RADIUS = 74.0f;
    constexpr float DIAL_LABEL_SIZE = 13.0f;
    // Below each top-row knob, clear of it (48 px) and of the copper line
    // just under it.
    constexpr float READOUT_NAME_DROP = 69.0f;
    constexpr float READOUT_VALUE_DROP = 89.0f;
    constexpr float READOUT_NAME_SIZE = 11.0f;
    constexpr float READOUT_VALUE_SIZE = 16.0f;
    // Above the top row of knobs, under the answer keys' labels.
    constexpr float BAR_RISE = 56.0f;
    constexpr float BAR_LABEL_RISE = 71.0f;
    constexpr float BAR_WIDTH = 60.0f;
    constexpr float BAR_HEIGHT = 5.0f;
    constexpr float BAR_LABEL_SIZE = 11.0f;
    // In the band between rows 1 and 2, the one band no copper crosses.
    constexpr float PROMPT_RISE = 9.0f;
    constexpr float PROMPT_SIZE = 28.0f;
    constexpr float HINT_DROP = 26.0f;
    constexpr float HINT_SIZE = 13.0f;
    // In the band between rows 2 and 3.
    constexpr float KEYBOARD_RISE = 52.0f;
    constexpr float KEYBOARD_HEIGHT = 56.0f;
    constexpr float BLACK_HEIGHT = 34.0f;
    constexpr int WHITE_KEYS = 18;
    constexpr float ARC_LIFT = 15.0f;
    constexpr float NOTE_NAME_SIZE = 10.0f;
    constexpr float ARC_LABEL_SIZE = 14.0f;

    constexpr float DIFFICULTY_STEP = 0.5f;
    constexpr float SPEED_STEP = 0.4f;
    constexpr float RANGE_STEP = 0.6f;
    // How much nearer another answer must be before the dial leaves the one
    // it points at, so a knob resting on a border does not flicker.
    constexpr float DIAL_HYSTERESIS = 0.04f;
    constexpr float FLASH_SECONDS = 1.2f;
    constexpr float SAVE_DELAY = 1.0f;

    // One note's length, by SPEED; the gaps follow it.
    const float NOTE_SECONDS[] = {1.2f, 0.9f, 0.7f, 0.5f, 0.35f};
    const char *const SPEED_LABELS[] = {"1.2 s", "0.9 s", "0.7 s", "0.5 s", "0.35 s"};
    constexpr int SPEED_COUNT = sizeof(NOTE_SECONDS) / sizeof(NOTE_SECONDS[0]);
    // ROOT: the lowest root of each register; roots are this to an octave up.
    const int RANGE_LOWS[] = {36, 48, 60};
    const char *const RANGE_LABELS[] = {"LOW", "MID", "HIGH"};
    constexpr int RANGE_COUNT = 3;
    constexpr int LEVEL_COUNT = 4;

    struct Answer
    {
        const char *label;
        const char *name;
        // Semitones above the root, lowest first.
        std::vector<int> notes;
    };

    const std::vector<Answer> INTERVALS = {
        {"m2", "MINOR SECOND", {0, 1}},
        {"M2", "MAJOR SECOND", {0, 2}},
        {"m3", "MINOR THIRD", {0, 3}},
        {"M3", "MAJOR THIRD", {0, 4}},
        {"P4", "PERFECT FOURTH", {0, 5}},
        {"TT", "TRITONE", {0, 6}},
        {"P5", "PERFECT FIFTH", {0, 7}},
        {"m6", "MINOR SIXTH", {0, 8}},
        {"M6", "MAJOR SIXTH", {0, 9}},
        {"m7", "MINOR SEVENTH", {0, 10}},
        {"M7", "MAJOR SEVENTH", {0, 11}},
        {"P8", "OCTAVE", {0, 12}},
    };

    const std::vector<Answer> CHORDS = {
        {"maj", "MAJOR", {0, 4, 7}},
        {"min", "MINOR", {0, 3, 7}},
        {"dim", "DIMINISHED", {0, 3, 6}},
        {"aug", "AUGMENTED", {0, 4, 8}},
        {"maj7", "MAJOR SEVENTH", {0, 4, 7, 11}},
        {"m7", "MINOR SEVENTH", {0, 3, 7, 10}},
        {"7", "DOMINANT SEVENTH", {0, 4, 7, 10}},
        {"sus4", "SUSPENDED FOURTH", {0, 5, 7}},
    };

    // The tonic and the degree's note in a major key.
    const std::vector<Answer> DEGREES = {
        {"1", "DEGREE 1 (DO)", {0}},
        {"2", "DEGREE 2 (RE)", {0, 2}},
        {"3", "DEGREE 3 (MI)", {0, 4}},
        {"4", "DEGREE 4 (FA)", {0, 5}},
        {"5", "DEGREE 5 (SOL)", {0, 7}},
        {"6", "DEGREE 6 (LA)", {0, 9}},
        {"7", "DEGREE 7 (TI)", {0, 11}},
    };

    // The answers asked at each DIFFICULTY, by index into the tables above:
    // the most distinct ones first.
    const std::vector<std::vector<int>> INTERVAL_LEVELS = {
        {4, 6, 11},
        {2, 3, 4, 6, 11},
        {1, 2, 3, 4, 6, 8, 9, 11},
        {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11},
    };
    const std::vector<std::vector<int>> CHORD_LEVELS = {
        {0, 1},
        {0, 1, 2, 3},
        {0, 1, 2, 3, 6, 7},
        {0, 1, 2, 3, 4, 5, 6, 7},
    };
    const std::vector<std::vector<int>> DEGREE_LEVELS = {
        {0, 2, 4},
        {0, 1, 2, 3, 4},
        {0, 1, 2, 3, 4, 5},
        {0, 1, 2, 3, 4, 5, 6},
    };

    // I IV V I, voiced close around the tonic over a bass an octave down.
    const std::vector<std::vector<int>> CADENCE = {
        {-12, 0, 4, 7},
        {-7, 0, 5, 9},
        {-5, -1, 2, 7},
        {-12, 0, 4, 7},
    };

    const char *const NOTE_NAMES[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 DIM(0.55f, 0.56f, 0.6f, 1.0f);
    const osg::Vec4 FAINT(0.26f, 0.27f, 0.3f, 1.0f);
    const osg::Vec4 TRACK(0.14f, 0.145f, 0.17f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 RED(0.95f, 0.30f, 0.28f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 BLUE(0.35f, 0.65f, 1.0f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);
    const osg::Vec4 DARK_KEY(0.10f, 0.10f, 0.11f, 1.0f);
    const osg::Vec4 OFF_KEY(0, 0, 0, 1);
    const osg::Vec4 PANEL(0.03f, 0.032f, 0.045f, 1.0f);
    const osg::Vec4 IVORY(0.84f, 0.84f, 0.86f, 1.0f);
    const osg::Vec4 EBONY(0.07f, 0.07f, 0.08f, 1.0f);
    const osg::Vec4 KEY_TEXT(0.08f, 0.08f, 0.1f, 1.0f);

    osg::Vec4 mix(const osg::Vec4 &a, const osg::Vec4 &b, float t)
    {
        return a + (b - a) * std::clamp(t, 0.0f, 1.0f);
    }

    // Red to amber to green as an answer goes from never right to always.
    osg::Vec4 scoreColor(float share)
    {
        return share < 0.5f ? mix(RED, AMBER, share * 2) : mix(AMBER, GREEN, (share - 0.5f) * 2);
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

    // The point at `angle` (radians, anticlockwise from 3 o'clock) on a
    // circle of `radius` around `center`.
    osg::Vec3 around(const osg::Vec3 &center, float angle, float radius)
    {
        return center + osg::Vec3(std::cos(angle), std::sin(angle), 0) * radius;
    }

    void rectangle(Mesh &mesh, float x0, float y0, float x1, float y1, const osg::Vec4 &color)
    {
        for (const auto &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0),
                              osg::Vec3(x0, y0, 0), osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0)})
        {
            mesh.add(v, color);
        }
    }

    void disc(Mesh &mesh, const osg::Vec3 &center, float radius, const osg::Vec4 &color)
    {
        constexpr int SEGMENTS = 16;
        for (int s = 0; s < SEGMENTS; s++)
        {
            mesh.add(center, color);
            mesh.add(around(center, TWO_PI * s / SEGMENTS, radius), color);
            mesh.add(around(center, TWO_PI * (s + 1) / SEGMENTS, radius), color);
        }
    }

    // A ring's slice between two angles, as triangles.
    void band(Mesh &mesh, const osg::Vec3 &center, float inner, float outer, float from, float to,
              const osg::Vec4 &color)
    {
        const int segments = std::max(2, static_cast<int>(std::abs(to - from) / 0.06f));
        for (int s = 0; s < segments; s++)
        {
            const float a0 = from + (to - from) * s / segments;
            const float a1 = from + (to - from) * (s + 1) / segments;
            mesh.add(around(center, a0, inner), color);
            mesh.add(around(center, a0, outer), color);
            mesh.add(around(center, a1, outer), color);
            mesh.add(around(center, a0, inner), color);
            mesh.add(around(center, a1, outer), color);
            mesh.add(around(center, a1, inner), color);
        }
    }

    // Where answer `index` of `count` sits on the dial.
    float gaugeAngle(int index, int count)
    {
        return count > 1 ? GAUGE_START - GAUGE_SWEEP * index / (count - 1) : PI / 2;
    }

    bool isBlack(int note)
    {
        const int pitch = note % 12;
        return pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
    }

    std::string noteName(int note)
    {
        return std::string(NOTE_NAMES[note % 12]) + std::to_string(note / 12 - 1);
    }

    const std::vector<Answer> &answersOf(Mode mode)
    {
        return mode == Mode::CHORDS ? CHORDS : mode == Mode::DEGREES ? DEGREES : INTERVALS;
    }

    const std::vector<std::vector<int>> &levelsOf(Mode mode)
    {
        return mode == Mode::CHORDS ? CHORD_LEVELS : mode == Mode::DEGREES ? DEGREE_LEVELS : INTERVAL_LEVELS;
    }

    std::string modeName(Mode mode)
    {
        return mode == Mode::CHORDS ? "chords" : mode == Mode::DEGREES ? "degrees" : "intervals";
    }

    std::string directionName(Direction direction)
    {
        return direction == Direction::DOWN ? "down" : direction == Direction::HARMONIC ? "harmonic" : "up";
    }

    std::string upper(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c)
                       { return static_cast<char>(std::toupper(c)); });
        return text;
    }
}

void Label::set(const std::string &value)
{
    if (value == shown)
    {
        return;
    }
    shown = value;
    text->setText(value, osgText::String::ENCODING_UTF8);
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

EarTrainer::EarTrainer(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _random(std::random_device{}()),
      _mode(config.mode), _direction(config.direction)
{
    std::fill(std::begin(_answerKeys), std::end(_answerKeys), -1);
    std::fill(std::begin(_answerColors), std::end(_answerColors), 0xffffffff);
    std::fill(std::begin(_barX), std::end(_barX), 0.0f);
    _stats[0].resize(INTERVALS.size());
    _stats[1].resize(CHORDS.size());
    _stats[2].resize(DEGREES.size());

    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    if (!findGrid())
    {
        host->log(host, "Ear Trainer needs the whole page: give it {\"page\": true} or no link, span or size.");
        return;
    }
    _ready = true;
    load();

    auto knobAt = [&](int row, int col)
    {
        Knob knob;
        knob.encoder = host->encoderIndex(host, row, col);
        knob.x = _columnX[col];
        knob.y = _rowY[row];
        host->claimEncoder(host, knob.encoder);
        return knob;
    };
    _difficultyKnob = knobAt(0, 0);
    _speedKnob = knobAt(0, 1);
    _rangeKnob = knobAt(0, 2);
    _dialKnob = knobAt(1, 2);

    claimKeys();
    host->showEncoderBackground(host, false);
    build();
    draw();
    refreshTexts();
    refreshKeys();
}

EarTrainer::~EarTrainer()
{
    stopNotes();
    if (_dirty)
    {
        save();
    }
}

// Every knob's centre, by column and row. The layout hangs off them, so the
// surface must cover the whole grid.
bool EarTrainer::findGrid()
{
    for (int row = 0; row < 4; row++)
    {
        for (int col = 0; col < 6; col++)
        {
            float x = 0, y = 0;
            const int encoder = _host->encoderIndex(_host, row, col);
            if (encoder < 0 || !_host->encoderCenter(_host, encoder, &x, &y))
            {
                return false;
            }
            if (x < 0 || y < 0 || x > _host->width || y > _host->height)
            {
                return false;
            }
            _columnX[col] = x;
            _rowY[row] = y;
        }
    }
    _pitch = (_columnX[5] - _columnX[0]) / 5;
    return true;
}

// "keys": {"answer1": [...], ..., "again", "next", "mode", "direction",
// "check"}, as the configurator places them; the top row and the right edge
// from the top otherwise. Never the bottom row: the page links live there.
void EarTrainer::claimKeys()
{
    auto claim = [&](const std::string &role, karl::sdk::Edge edge, int fallbackSlot)
    {
        int key = karl::sdk::configKey(_host, role.c_str());
        if (key < 0)
        {
            key = _host->keyIndex(_host, edge, fallbackSlot);
        }
        _host->claimKey(_host, key, 1);
        return key;
    };
    for (int i = 0; i < 12; i++)
    {
        _answerKeys[i] = claim("answer" + std::to_string(i + 1), karl::sdk::Edge::TOP, i);
    }
    _againKey = claim("again", karl::sdk::Edge::RIGHT, 0);
    _nextKey = claim("next", karl::sdk::Edge::RIGHT, 1);
    _modeKey = claim("mode", karl::sdk::Edge::RIGHT, 2);
    _directionKey = claim("direction", karl::sdk::Edge::RIGHT, 3);
    _checkKey = claim("check", karl::sdk::Edge::RIGHT, 4);
    _host->setLabel(_host, _againKey, "AGAIN");
    _host->setLabel(_host, _nextKey, "NEXT");
    _host->setLabel(_host, _checkKey, "CHECK");

    // Two top slots over each knob column.
    for (int i = 0; i < 12; i++)
    {
        int slot = i;
        for (int s = 0; s < 12; s++)
        {
            if (_answerKeys[i] >= 0 && _host->keyIndex(_host, karl::sdk::Edge::TOP, s) == _answerKeys[i])
            {
                slot = s;
            }
        }
        _barX[i] = _columnX[slot / 2] + (slot % 2 ? 1.0f : -1.0f) * _pitch / 4;
    }
}

osgText::Text *EarTrainer::addText(float size, karl::sdk::Font font, const osg::Vec3 &at,
                                   osgText::Text::AlignmentType alignment)
{
    osgText::Text *text = _host->makeText(_host, "", size, font);
    text->setAlignment(alignment);
    text->setPosition(at);
    _scene->addChild(text);
    return text;
}

void EarTrainer::build()
{
    Mesh background;
    background.create(GL_TRIANGLES);
    rectangle(background, 0, 0, _host->width, _host->height, PANEL);
    background.commit();
    auto still = new osg::Geode;
    still->addDrawable(background.geometry);
    _scene->addChild(still);

    auto geode = new osg::Geode;
    _shapes.create(GL_TRIANGLES);
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(2.0f));
    geode->addDrawable(_shapes.geometry);
    geode->addDrawable(_lines.geometry);
    _scene->addChild(geode);

    const auto CENTER = osgText::Text::CENTER_CENTER;
    const char *const names[] = {"DIFFICULTY", "SPEED", "ROOT", "SCORE", "STREAK", "BEST"};
    for (int col = 0; col < 6; col++)
    {
        _readoutNames[col].text = addText(READOUT_NAME_SIZE, karl::sdk::Font::BOLD,
                                          osg::Vec3(_columnX[col], _rowY[0] - READOUT_NAME_DROP, 0), CENTER);
        _readoutNames[col].text->setColor(DIM);
        _readoutNames[col].set(names[col]);
        _readoutValues[col].text = addText(READOUT_VALUE_SIZE, karl::sdk::Font::BOLD,
                                           osg::Vec3(_columnX[col], _rowY[0] - READOUT_VALUE_DROP, 0), CENTER);
        _readoutValues[col].text->setColor(TEXT);
    }

    const float centerX = (_columnX[2] + _columnX[3]) / 2;
    const float bandY = (_rowY[1] + _rowY[2]) / 2;
    _prompt.text = addText(PROMPT_SIZE, karl::sdk::Font::BOLD, osg::Vec3(centerX, bandY + PROMPT_RISE, 0), CENTER);
    _hint.text = addText(HINT_SIZE, karl::sdk::Font::REGULAR, osg::Vec3(centerX, bandY - HINT_DROP, 0), CENTER);
    _hint.text->setColor(DIM);

    for (int i = 0; i < 12; i++)
    {
        _dialLabels[i].text = addText(DIAL_LABEL_SIZE, karl::sdk::Font::BOLD, osg::Vec3(), CENTER);
        _barLabels[i].text = addText(BAR_LABEL_SIZE, karl::sdk::Font::BOLD,
                                     osg::Vec3(_barX[i], _rowY[0] + BAR_LABEL_RISE, 0), CENTER);
    }
    for (Label &name : _noteNames)
    {
        name.text = addText(NOTE_NAME_SIZE, karl::sdk::Font::BOLD, osg::Vec3(), CENTER);
    }
    _arcLabel.text = addText(ARC_LABEL_SIZE, karl::sdk::Font::BOLD, osg::Vec3(), CENTER);
    _arcLabel.text->setBackdropType(osgText::Text::OUTLINE);
    _arcLabel.text->setBackdropColor(PANEL);
}

void EarTrainer::frame(const Input &input, float)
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

void EarTrainer::handleKeys(const Input &input)
{
    auto pushed = [&](int key)
    { return keyState(input, key) == KeyState::PUSHED; };

    for (int i = 0; i < 12; i++)
    {
        if (pushed(_answerKeys[i]))
        {
            answer(i);
        }
    }
    if (pushed(_nextKey))
    {
        next();
    }
    if (pushed(_againKey))
    {
        again();
    }
    if (pushed(_checkKey))
    {
        answer(_dialSelected);
    }
    if (pushed(_modeKey))
    {
        if (input.alt)
        {
            for (Stat &stat : _stats[static_cast<int>(_mode)])
            {
                stat = Stat();
            }
            markDirty();
        }
        else
        {
            setMode(_mode == Mode::INTERVALS ? Mode::CHORDS : _mode == Mode::CHORDS ? Mode::DEGREES : Mode::INTERVALS);
        }
    }
    if (pushed(_directionKey) && _mode != Mode::DEGREES)
    {
        _direction = _direction == Direction::UP     ? Direction::DOWN
                     : _direction == Direction::DOWN ? Direction::HARMONIC
                                                     : Direction::UP;
        markDirty();
    }
}

void EarTrainer::handleKnobs(const Input &input)
{
    if (const int steps = turnSteps(_difficultyKnob, input, DIFFICULTY_STEP))
    {
        _difficulty = std::clamp(_difficulty + steps, 0, LEVEL_COUNT - 1);
        markDirty();
    }
    if (const int steps = turnSteps(_speedKnob, input, SPEED_STEP))
    {
        _speed = std::clamp(_speed + steps, 0, SPEED_COUNT - 1);
        markDirty();
    }
    if (const int steps = turnSteps(_rangeKnob, input, RANGE_STEP))
    {
        _range = std::clamp(_range + steps, 0, RANGE_COUNT - 1);
        markDirty();
    }
    // The dial is absolute: where it points is the answer.
    const int angle = input.angle[_dialKnob.encoder];
    if (angle >= 0)
    {
        _dialKnob.knob = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
    }
    updateDial();
}

// Whole steps turned since the last one. Clockwise is a falling angle and
// counts up; gathered, so jitter cancels out.
int EarTrainer::turnSteps(Knob &knob, const Input &input, float step)
{
    const int angle = input.angle[knob.encoder];
    if (angle < 0)
    {
        return 0;
    }
    const float reading = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
    if (std::isnan(knob.knob))
    {
        knob.knob = reading;
        return 0;
    }
    knob.gathered -= std::remainder(reading - knob.knob, TWO_PI);
    knob.knob = reading;
    const int steps = static_cast<int>(knob.gathered / step);
    knob.gathered -= steps * step;
    return steps;
}

// The answer nearest the dial's pointer, among those DIFFICULTY asks.
void EarTrainer::updateDial()
{
    if (std::isnan(_dialKnob.knob))
    {
        return;
    }
    const int count = answerCount();
    auto distance = [&](int index)
    { return std::abs(std::remainder(_dialKnob.knob - gaugeAngle(index, count), TWO_PI)); };
    int nearest = -1;
    for (int i = 0; i < count; i++)
    {
        if (isEnabled(i) && (nearest < 0 || distance(i) < distance(nearest)))
        {
            nearest = i;
        }
    }
    const bool keep = _dialSelected >= 0 && _dialSelected < count && isEnabled(_dialSelected) && nearest >= 0 &&
                      distance(_dialSelected) < distance(nearest) + DIAL_HYSTERESIS;
    if (!keep)
    {
        _dialSelected = nearest;
    }
}

int EarTrainer::answerCount() const
{
    return static_cast<int>(answersOf(_mode).size());
}

bool EarTrainer::isEnabled(int index) const
{
    const std::vector<int> &level = levelsOf(_mode)[_difficulty];
    return std::find(level.begin(), level.end(), index) != level.end();
}

std::vector<int> EarTrainer::notesOf(int index, int root) const
{
    std::vector<int> notes;
    for (int offset : answersOf(_mode)[index].notes)
    {
        notes.push_back(std::clamp(root + offset, 0, 127));
    }
    return notes;
}

// A new question among the answers DIFFICULTY asks, from a random root in
// the ROOT register. The same answer twice in a row is made rarer.
void EarTrainer::next()
{
    std::vector<int> pool;
    for (int i = 0; i < answerCount(); i++)
    {
        if (isEnabled(i))
        {
            pool.push_back(i);
        }
    }
    if (pool.empty())
    {
        return;
    }
    std::uniform_int_distribution<size_t> pick(0, pool.size() - 1);
    int chosen = pool[pick(_random)];
    if (pool.size() > 1 && chosen == _question.answer)
    {
        chosen = pool[pick(_random)];
    }
    std::uniform_int_distribution<int> offset(0, 11);
    _question.answer = chosen;
    _question.root = RANGE_LOWS[_range] + offset(_random);
    _phase = Phase::ASKED;
    _picked = -1;
    _shownAnswer = -1;
    play(_question.answer, _question.root, true);
}

void EarTrainer::again()
{
    if (_question.answer < 0)
    {
        next();
        return;
    }
    play(_question.answer, _question.root, true);
}

void EarTrainer::answer(int index)
{
    if (index < 0 || index >= answerCount())
    {
        return;
    }
    if (_phase != Phase::ASKED)
    {
        preview(index);
        return;
    }
    if (!isEnabled(index))
    {
        return;
    }
    const bool correct = index == _question.answer;
    Stat &stat = _stats[static_cast<int>(_mode)][_question.answer];
    stat.asked++;
    _total++;
    if (correct)
    {
        stat.right++;
        _right++;
        _streak++;
        _best = std::max(_best, _streak);
    }
    else
    {
        _streak = 0;
    }
    _picked = index;
    _phase = Phase::ANSWERED;
    _sinceAnswer = 0;
    _shownAnswer = _question.answer;
    _shownRoot = _question.root;
    markDirty();
}

// Any answer, from the question's root, to hear how it differs. Before the
// first question, from the bottom of the ROOT register.
void EarTrainer::preview(int index)
{
    const bool asked = _question.answer >= 0;
    const int root = asked ? _question.root : RANGE_LOWS[_range];
    // The cadence was just heard after a question: the note alone compares.
    play(index, root, !asked);
    _shownAnswer = index;
    _shownRoot = root;
}

void EarTrainer::setMode(Mode mode)
{
    stopNotes();
    _mode = mode;
    _phase = Phase::IDLE;
    _question = Question();
    _picked = -1;
    _shownAnswer = -1;
    _dialSelected = -1;
    markDirty();
}

void EarTrainer::play(int index, int root, bool withCadence)
{
    stopNotes();
    const float note = NOTE_SECONDS[_speed];
    const int velocity = _config.velocity;
    auto hold = [&](int pitch, float at, float length, int level)
    {
        const int clamped = std::clamp(pitch, 0, 127);
        _sequence.push_back({at, clamped, std::max(1, level)});
        _sequence.push_back({at + length, clamped, 0});
    };

    const std::vector<int> notes = notesOf(index, root);
    if (_mode == Mode::DEGREES)
    {
        float at = 0;
        if (withCadence)
        {
            const float chord = note * 0.8f;
            for (const std::vector<int> &voicing : CADENCE)
            {
                for (int offset : voicing)
                {
                    hold(root + offset, at, chord * 0.9f, velocity * 3 / 4);
                }
                at += chord;
            }
            at += note * 0.6f;
        }
        hold(notes.back(), at, note * 1.5f, velocity);
    }
    else if (_direction == Direction::HARMONIC)
    {
        for (int pitch : notes)
        {
            hold(pitch, 0, note * 1.6f, velocity);
        }
    }
    else
    {
        std::vector<int> order = notes;
        if (_direction == Direction::DOWN)
        {
            std::reverse(order.begin(), order.end());
        }
        const int count = static_cast<int>(order.size());
        for (int k = 0; k < count; k++)
        {
            if (_mode == Mode::INTERVALS)
            {
                hold(order[k], k * note * 1.25f, note, velocity);
            }
            else
            {
                // An arpeggio whose notes ring on and stop together.
                const float step = note * 0.45f;
                hold(order[k], k * step, (count - 1 - k) * step + note * 1.6f, velocity);
            }
        }
    }
    // An off before an on at the same moment, so a repeated note sounds.
    std::stable_sort(_sequence.begin(), _sequence.end(), [](const NoteEvent &a, const NoteEvent &b)
                     { return a.at < b.at || (a.at == b.at && a.velocity == 0 && b.velocity > 0); });
    _nextEvent = 0;
    _sequenceTime = 0;
}

void EarTrainer::stopNotes()
{
    for (int note : _sounding)
    {
        _host->sendNote(_host, _config.port, _config.channel, note, 0);
    }
    _sounding.clear();
    _sequence.clear();
    _nextEvent = 0;
}

void EarTrainer::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    _sinceAnswer += dt;
    if (_nextEvent < _sequence.size())
    {
        _sequenceTime += dt;
        while (_nextEvent < _sequence.size() && _sequence[_nextEvent].at <= _sequenceTime)
        {
            const NoteEvent &event = _sequence[_nextEvent++];
            _host->sendNote(_host, _config.port, _config.channel, event.note, event.velocity);
            if (event.velocity > 0)
            {
                _sounding.push_back(event.note);
                continue;
            }
            auto it = std::find(_sounding.begin(), _sounding.end(), event.note);
            if (it != _sounding.end())
            {
                _sounding.erase(it);
            }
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
}

void EarTrainer::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string EarTrainer::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

// The session's score and streak start fresh; the best streak, the stats per
// answer and the settings carry over.
void EarTrainer::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Ear Trainer: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    const std::string mode = data.value("mode", std::string());
    if (mode == "intervals" || mode == "chords" || mode == "degrees")
    {
        _mode = mode == "chords" ? Mode::CHORDS : mode == "degrees" ? Mode::DEGREES : Mode::INTERVALS;
    }
    const std::string direction = data.value("direction", std::string());
    if (direction == "up" || direction == "down" || direction == "harmonic")
    {
        _direction = direction == "down" ? Direction::DOWN : direction == "harmonic" ? Direction::HARMONIC : Direction::UP;
    }
    _difficulty = std::clamp(data.value("difficulty", _difficulty), 0, LEVEL_COUNT - 1);
    _speed = std::clamp(data.value("speed", _speed), 0, SPEED_COUNT - 1);
    _range = std::clamp(data.value("range", _range), 0, RANGE_COUNT - 1);
    _best = std::max(0, data.value("best", 0));

    if (!data.contains("stats") || !data["stats"].is_object())
    {
        return;
    }
    for (Mode each : {Mode::INTERVALS, Mode::CHORDS, Mode::DEGREES})
    {
        const auto &saved = data["stats"].value(modeName(each), nlohmann::json::array());
        std::vector<Stat> &stats = _stats[static_cast<int>(each)];
        for (size_t i = 0; i < saved.size() && i < stats.size(); i++)
        {
            if (!saved[i].is_array() || saved[i].size() != 2 || !saved[i][0].is_number() || !saved[i][1].is_number())
            {
                continue;
            }
            stats[i].asked = std::max(0, saved[i][1].get<int>());
            stats[i].right = std::clamp(saved[i][0].get<int>(), 0, stats[i].asked);
        }
    }
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void EarTrainer::save()
{
    _dirty = false;
    nlohmann::json stats = nlohmann::json::object();
    for (Mode each : {Mode::INTERVALS, Mode::CHORDS, Mode::DEGREES})
    {
        nlohmann::json counts = nlohmann::json::array();
        for (const Stat &stat : _stats[static_cast<int>(each)])
        {
            counts.push_back({stat.right, stat.asked});
        }
        stats[modeName(each)] = counts;
    }
    const nlohmann::json data = {{"version", 1},
                                 {"mode", modeName(_mode)},
                                 {"direction", directionName(_direction)},
                                 {"difficulty", _difficulty},
                                 {"speed", _speed},
                                 {"range", _range},
                                 {"best", _best},
                                 {"stats", stats}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Ear Trainer: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Ear Trainer: could not save " + path + ": " + error.message()).c_str());
    }
}

void EarTrainer::draw()
{
    _shapes.clear();
    _lines.clear();
    drawKnobArc(_difficultyKnob, (_difficulty + 1.0f) / LEVEL_COUNT);
    drawKnobArc(_speedKnob, (_speed + 1.0f) / SPEED_COUNT);
    drawKnobArc(_rangeKnob, (_range + 1.0f) / RANGE_COUNT);
    drawDial();
    drawKeyboard();
    drawBars();
    _shapes.commit();
    _lines.commit();
}

// How far along its range a settings knob is, on the gauge around it.
void EarTrainer::drawKnobArc(const Knob &knob, float fraction)
{
    const osg::Vec3 center(knob.x, knob.y, 0);
    band(_shapes, center, ARC_RADIUS - 1, ARC_RADIUS + 1, GAUGE_START, GAUGE_START - GAUGE_SWEEP, TRACK);
    band(_shapes, center, ARC_RADIUS - 2.5f, ARC_RADIUS + 2.5f, GAUGE_START, GAUGE_START - GAUGE_SWEEP * fraction, TEXT);
}

// A dot per answer on the gauge, its label outside, and the pointer where
// the knob points. The labels are texts, placed in refreshTexts.
void EarTrainer::drawDial()
{
    const osg::Vec3 center(_dialKnob.x, _dialKnob.y, 0);
    const int count = answerCount();
    for (int i = 0; i < count; i++)
    {
        const bool selected = i == _dialSelected;
        const osg::Vec4 color = selected ? WHITE : isEnabled(i) ? DIM : FAINT;
        disc(_shapes, around(center, gaugeAngle(i, count), DIAL_DOT_RADIUS), selected ? 4.0f : 2.5f, color);
    }
    if (std::isnan(_dialKnob.knob))
    {
        return;
    }
    const float width = 0.035f;
    band(_shapes, center, 50, 66, _dialKnob.knob - width, _dialKnob.knob + width, WHITE);
}

// Two and a half octaves, from the F below the root's octave, so any
// question (at most an octave over a root anywhere in that octave) fits.
// White keys are a third of the knob pitch wide: the copper lines between
// knob columns cross the keyboard there, and fall on key borders.
void EarTrainer::drawKeyboard()
{
    const int base = _shownAnswer >= 0 ? _shownRoot : _question.answer >= 0 ? _question.root : RANGE_LOWS[_range];
    const int start = base - base % 12 - 7;
    const float x0 = _columnX[0] - _pitch / 2;
    const float whiteWidth = _pitch / 3;
    const float y0 = _rowY[3] + KEYBOARD_RISE;
    const float y1 = y0 + KEYBOARD_HEIGHT;

    const std::vector<int> notes = _shownAnswer >= 0 ? notesOf(_shownAnswer, _shownRoot) : std::vector<int>();
    auto colorOf = [&](int note, const osg::Vec4 &plain)
    {
        if (notes.empty() || std::find(notes.begin(), notes.end(), note) == notes.end())
        {
            return plain;
        }
        return note == notes.front() ? AMBER : BLUE;
    };
    // The middle of a white key, or the border a black key sits on.
    auto centerOf = [&](int note)
    {
        int whites = 0;
        for (int n = start; n < note; n++)
        {
            whites += isBlack(n) ? 0 : 1;
        }
        return x0 + whiteWidth * (isBlack(note) ? whites : whites + 0.5f);
    };

    int last = start;
    for (int note = start, white = 0; white < WHITE_KEYS; note++)
    {
        if (isBlack(note))
        {
            continue;
        }
        const float left = x0 + white * whiteWidth;
        rectangle(_shapes, left + 1, y0, left + whiteWidth - 1, y1, colorOf(note, IVORY));
        last = note;
        white++;
    }
    for (int note = start; note < last; note++)
    {
        if (!isBlack(note))
        {
            continue;
        }
        const float x = centerOf(note);
        rectangle(_shapes, x - whiteWidth * 0.3f, y1 - BLACK_HEIGHT, x + whiteWidth * 0.3f, y1, colorOf(note, EBONY));
    }

    for (size_t i = 0; i < 4; i++)
    {
        if (i >= notes.size())
        {
            _noteNames[i].set("");
            continue;
        }
        const bool black = isBlack(notes[i]);
        _noteNames[i].text->setPosition(osg::Vec3(centerOf(notes[i]), black ? y1 - BLACK_HEIGHT + 9 : y0 + 10, 0));
        _noteNames[i].text->setColor(black ? WHITE : KEY_TEXT);
        _noteNames[i].set(noteName(notes[i]));
    }

    if (notes.empty())
    {
        _arcLabel.set("");
        return;
    }
    // The interval, lowest note to highest, arched over the keys.
    const float from = centerOf(notes.front());
    const float to = centerOf(notes.back());
    const osg::Vec4 arcColor = notes.size() > 1 ? TEXT : AMBER;
    constexpr int SEGMENTS = 24;
    for (int s = 0; notes.size() > 1 && s < SEGMENTS; s++)
    {
        const float t0 = static_cast<float>(s) / SEGMENTS, t1 = static_cast<float>(s + 1) / SEGMENTS;
        _lines.add(osg::Vec3(from + (to - from) * t0, y1 + 3 + ARC_LIFT * std::sin(PI * t0), 0), arcColor);
        _lines.add(osg::Vec3(from + (to - from) * t1, y1 + 3 + ARC_LIFT * std::sin(PI * t1), 0), arcColor);
    }
    const bool question = _phase == Phase::ANSWERED && _shownAnswer == _question.answer && _shownRoot == _question.root;
    _arcLabel.text->setColor(!question ? WHITE : _picked == _question.answer ? GREEN : RED);
    _arcLabel.text->setPosition(osg::Vec3((from + to) / 2, y1 + 3 + ARC_LIFT, 0));
    _arcLabel.set(answersOf(_mode)[_shownAnswer].label);
}

// Per answer, how often it was named when it was the one: under its key.
void EarTrainer::drawBars()
{
    const int count = answerCount();
    const std::vector<Stat> &stats = _stats[static_cast<int>(_mode)];
    const float y = _rowY[0] + BAR_RISE;
    for (int i = 0; i < count; i++)
    {
        const float x = _barX[i] - BAR_WIDTH / 2;
        rectangle(_shapes, x, y - BAR_HEIGHT / 2, x + BAR_WIDTH, y + BAR_HEIGHT / 2, TRACK);
        if (stats[i].asked == 0)
        {
            continue;
        }
        const float share = static_cast<float>(stats[i].right) / stats[i].asked;
        osg::Vec4 color = scoreColor(share);
        if (!isEnabled(i))
        {
            color = mix(color, PANEL, 0.6f);
        }
        rectangle(_shapes, x, y - BAR_HEIGHT / 2, x + BAR_WIDTH * share, y + BAR_HEIGHT / 2, color);
    }
}

void EarTrainer::refreshTexts()
{
    const int count = answerCount();
    const std::vector<Answer> &answers = answersOf(_mode);
    const std::vector<Stat> &stats = _stats[static_cast<int>(_mode)];

    _readoutValues[0].set("LEVEL " + std::to_string(_difficulty + 1));
    _readoutValues[1].set(SPEED_LABELS[_speed]);
    _readoutValues[2].set(RANGE_LABELS[_range]);
    _readoutValues[3].set(_total > 0 ? std::to_string(_right) + " / " + std::to_string(_total) : "--");
    _readoutValues[4].set(std::to_string(_streak));
    _readoutValues[4].text->setColor(_streak > 0 ? GREEN : TEXT);
    _readoutValues[5].set(std::to_string(_best));

    const osg::Vec3 dialCenter(_dialKnob.x, _dialKnob.y, 0);
    for (int i = 0; i < 12; i++)
    {
        if (i >= count)
        {
            _dialLabels[i].set("");
            _barLabels[i].set("");
            continue;
        }
        osg::Vec4 color = isEnabled(i) ? DIM : FAINT;
        if (i == _dialSelected)
        {
            color = WHITE;
        }
        if (_phase == Phase::ANSWERED && i == _question.answer)
        {
            color = GREEN;
        }
        else if (_phase == Phase::ANSWERED && i == _picked)
        {
            color = RED;
        }
        _dialLabels[i].text->setPosition(around(dialCenter, gaugeAngle(i, count), DIAL_LABEL_RADIUS));
        _dialLabels[i].text->setColor(color);
        _dialLabels[i].set(answers[i].label);

        const Stat &stat = stats[i];
        _barLabels[i].set(stat.asked > 0 ? std::to_string(stat.right * 100 / stat.asked) + "%" : "--");
        _barLabels[i].text->setColor(isEnabled(i) ? DIM : FAINT);
    }

    const char *const question = _mode == Mode::CHORDS    ? "WHICH CHORD?"
                                 : _mode == Mode::DEGREES ? "WHICH DEGREE OF THE KEY?"
                                                          : "WHICH INTERVAL?";
    const std::string compare = "PRESS ANY ANSWER TO HEAR IT FROM THE SAME ROOT, OR NEXT FOR A NEW ONE.";
    switch (_phase)
    {
    case Phase::IDLE:
        _prompt.text->setColor(TEXT);
        _prompt.set("PRESS NEXT TO START");
        _hint.set("PLAYS ON MIDI PORT " + std::to_string(_config.port) + ", CH " + std::to_string(_config.channel) +
                  ". A SYNTH MUST LISTEN THERE.");
        break;
    case Phase::ASKED:
    {
        _prompt.text->setColor(WHITE);
        _prompt.set(question);
        const std::string played = _mode == Mode::DEGREES ? "AFTER A CADENCE IN ITS KEY. "
                                                          : "PLAYED " + upper(directionName(_direction)) + ". ";
        _hint.set(played + "ANSWER WITH A KEY, OR TURN THE DIAL AND PRESS CHECK. AGAIN PLAYS IT AGAIN.");
        break;
    }
    case Phase::ANSWERED:
    {
        const bool correct = _picked == _question.answer;
        _prompt.text->setColor(correct ? GREEN : RED);
        _prompt.set(std::string(correct ? "CORRECT: " : "IT WAS: ") + answers[_question.answer].name);
        _hint.set(correct ? compare : "YOU ANSWERED " + std::string(answers[_picked].label) + ". " + compare);
        break;
    }
    }
}

void EarTrainer::refreshKeys()
{
    const int count = answerCount();
    const std::vector<Answer> &answers = answersOf(_mode);
    // Right after an answer, the keys that matter blink a moment.
    const bool flashing = _phase == Phase::ANSWERED && _sinceAnswer < FLASH_SECONDS;
    const bool lit = !flashing || std::fmod(_sinceAnswer, 0.3f) < 0.18f;
    for (int i = 0; i < 12; i++)
    {
        const int key = _answerKeys[i];
        if (i >= count)
        {
            setKeyLabel(key, "", _answerLabels[i]);
            setKeyColor(key, rgb(OFF_KEY), _answerColors[i]);
            continue;
        }
        setKeyLabel(key, answers[i].label, _answerLabels[i]);
        osg::Vec4 color = isEnabled(i) ? IDLE_KEY : DARK_KEY;
        if (_phase != Phase::ANSWERED && i == _dialSelected)
        {
            color = WHITE;
        }
        if (_phase == Phase::ANSWERED && i == _question.answer)
        {
            color = lit ? GREEN : DARK_KEY;
        }
        else if (_phase == Phase::ANSWERED && i == _picked)
        {
            color = lit ? RED : DARK_KEY;
        }
        setKeyColor(key, rgb(color), _answerColors[i]);
    }

    const bool playing = _nextEvent < _sequence.size();
    setKeyColor(_againKey, rgb(playing ? WHITE : _question.answer >= 0 ? IDLE_KEY : DARK_KEY), _againColor);
    setKeyColor(_nextKey, rgb(_phase == Phase::ASKED ? IDLE_KEY : GREEN), _nextColor);
    setKeyLabel(_modeKey, upper(modeName(_mode)), _modeLabel);
    setKeyColor(_modeKey, rgb(IDLE_KEY), _modeColor);
    const bool directed = _mode != Mode::DEGREES;
    setKeyLabel(_directionKey, directed ? upper(directionName(_direction)) : "DIRECTION", _directionLabel);
    setKeyColor(_directionKey, rgb(directed ? IDLE_KEY : DARK_KEY), _directionColor);
    setKeyColor(_checkKey, rgb(_phase == Phase::ASKED && _dialSelected >= 0 ? WHITE : IDLE_KEY), _checkColor);
}

// Only on a change: a key's color is also its LED.
void EarTrainer::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (key < 0 || packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}

void EarTrainer::setKeyLabel(int key, const std::string &label, std::string &shown)
{
    if (key < 0 || label == shown)
    {
        return;
    }
    shown = label;
    _host->setLabel(_host, key, label.c_str());
}
