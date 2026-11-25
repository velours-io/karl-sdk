#include "ChordPads.h"

#include <osg/BlendFunc>
#include <osg/Geode>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

using namespace chordpads;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;
    constexpr float TOP = PI / 2;
    constexpr float SECTOR = TWO_PI / 12;

    // Around the top knobs: the knob covers 48 px. The KEY dial's notes and
    // the other knobs' gauges sit in the ring outside it, the readouts in
    // the gap above the second row.
    constexpr float DIAL_RADIUS = 68.0f;
    constexpr float DIAL_SIZE = 13.0f;
    constexpr float DIAL_DOT = 11.0f;
    constexpr float POINTER_INNER = 50.0f;
    constexpr float POINTER_OUTER = 57.0f;
    constexpr float GAUGE_INNER = 57.0f;
    constexpr float GAUGE_OUTER = 61.0f;
    // The gauges run clockwise from 7:30 to 4:30, open at the bottom.
    constexpr float GAUGE_FROM = 1.25f * PI;
    constexpr float GAUGE_SWEEP = 1.5f * PI;
    constexpr float CAPTION_DROP = 86.0f;
    constexpr float VALUE_DROP = 107.0f;
    constexpr float CAPTION_SIZE = 11.0f;
    constexpr float VALUE_SIZE = 17.0f;

    constexpr float NAME_SIZE = 92.0f;
    constexpr float NAME_MAX_WIDTH = 520.0f;
    constexpr float SIDE_OFFSET = 400.0f;
    constexpr float NUMERAL_SIZE = 34.0f;
    constexpr float NOTES_SIZE = 17.0f;
    constexpr float SMALL_SIZE = 11.0f;

    constexpr int PIANO_WHITES = 14;
    constexpr float WHITE_WIDTH = 56.0f;
    constexpr float PIANO_HEIGHT = 84.0f;
    constexpr float BLACK_WIDTH = 0.62f * WHITE_WIDTH;
    constexpr float BLACK_HEIGHT = 0.6f * PIANO_HEIGHT;

    constexpr int RIBBON_SLOTS = 8;
    constexpr int MOST_TILES = RIBBON_SLOTS + 2;
    constexpr float TILE_WIDTH = 118.0f;
    constexpr float TILE_HEIGHT = 34.0f;
    constexpr float TILE_GAP = 10.0f;
    constexpr float TILE_TEXT = 15.0f;
    // KARL's labels for the bottom row take this much of the display's
    // bottom edge.
    constexpr float BOTTOM_BAR = 26.0f;

    constexpr int MIN_OCTAVE = 1;
    constexpr int MAX_OCTAVE = 6;
    constexpr int MAX_STRUM = 200;
    constexpr int STRUM_STEP = 5;
    constexpr float SAVE_DELAY = 1.0f;
    // The KEY knob moves on to the next note only past this much of a
    // sector, so it never flickers between two.
    constexpr float KEY_HYSTERESIS = 0.62f;

    // Knob travel per step, in radians. STRUM and VELOCITY cover their range
    // in about half a turn.
    float stepOf(Param param)
    {
        switch (param)
        {
        case Param::SCALE:
        case Param::VOICING:
            return 0.45f;
        case Param::OCTAVE:
            return 0.5f;
        case Param::STRUM:
            return 0.07f;
        case Param::VELOCITY:
            return 0.025f;
        default:
            return 0.5f;
        }
    }

    struct Scale
    {
        const char *name;
        const char *label;
        int steps[7];
        // The hue of its pads, and how far its root sits above the root of
        // the major key with the same notes (which sets sharps or flats).
        float hue;
        int fromMajor;
    };

    const Scale SCALES[] = {
        {"major", "MAJOR", {0, 2, 4, 5, 7, 9, 11}, 0.10f, 0},
        {"minor", "MINOR", {0, 2, 3, 5, 7, 8, 10}, 0.62f, 9},
        {"dorian", "DORIAN", {0, 2, 3, 5, 7, 9, 10}, 0.50f, 2},
        {"mixolydian", "MIXOLYDIAN", {0, 2, 4, 5, 7, 9, 10}, 0.33f, 7},
        {"harmonic-minor", "HARM MINOR", {0, 2, 3, 5, 7, 8, 11}, 0.80f, 9},
    };
    constexpr int SCALE_COUNT = sizeof(SCALES) / sizeof(SCALES[0]);

    const char *const VOICINGS[] = {"close", "open", "drop-2", "spread"};
    const char *const VOICING_LABELS[] = {"CLOSE", "OPEN", "DROP 2", "SPREAD"};
    constexpr int VOICING_COUNT = 4;
    enum Voicing
    {
        CLOSE,
        OPEN,
        DROP_2,
        SPREAD,
    };

    const char *const CAPTIONS[] = {"KEY", "SCALE", "VOICING", "OCTAVE", "STRUM", "VELOCITY"};

    enum class Kind
    {
        TRIAD,
        SEVENTH,
        FLAT_SEVEN,
        SUS2,
        SUS4,
        ADD9,
        SIX,
    };

    struct PadDef
    {
        Kind kind;
        int degree;
        int octave;
        // The edge and slot used when "keys" does not name one.
        karl::sdk::Edge edge;
        int slot;
    };

    using karl::sdk::Edge;
    const PadDef PADS[] = {
        {Kind::TRIAD, 0, 0, Edge::TOP, 0},
        {Kind::TRIAD, 1, 0, Edge::TOP, 1},
        {Kind::TRIAD, 2, 0, Edge::TOP, 2},
        {Kind::TRIAD, 3, 0, Edge::TOP, 3},
        {Kind::TRIAD, 4, 0, Edge::TOP, 4},
        {Kind::TRIAD, 5, 0, Edge::TOP, 5},
        {Kind::TRIAD, 6, 0, Edge::TOP, 6},
        {Kind::TRIAD, 0, 1, Edge::TOP, 7},
        {Kind::TRIAD, 1, 1, Edge::TOP, 8},
        {Kind::TRIAD, 2, 1, Edge::TOP, 9},
        {Kind::TRIAD, 3, 1, Edge::TOP, 10},
        {Kind::TRIAD, 4, 1, Edge::TOP, 11},
        {Kind::SEVENTH, 0, 0, Edge::LEFT, 0},
        {Kind::SEVENTH, 1, 0, Edge::LEFT, 1},
        {Kind::SEVENTH, 2, 0, Edge::LEFT, 2},
        {Kind::SEVENTH, 3, 0, Edge::LEFT, 3},
        {Kind::SEVENTH, 4, 0, Edge::LEFT, 4},
        {Kind::SEVENTH, 5, 0, Edge::LEFT, 5},
        {Kind::SEVENTH, 6, 0, Edge::LEFT, 6},
        {Kind::FLAT_SEVEN, 0, 0, Edge::LEFT, 7},
        {Kind::SUS2, 0, 0, Edge::RIGHT, 0},
        {Kind::SUS4, 0, 0, Edge::RIGHT, 1},
        {Kind::ADD9, 3, 0, Edge::RIGHT, 2},
        {Kind::SIX, 3, 0, Edge::RIGHT, 3},
        {Kind::SUS4, 4, 0, Edge::RIGHT, 4},
        {Kind::ADD9, 4, 0, Edge::RIGHT, 5},
        {Kind::ADD9, 5, 0, Edge::RIGHT, 6},
        {Kind::SUS2, 5, 0, Edge::RIGHT, 7},
    };
    constexpr int PAD_COUNT = sizeof(PADS) / sizeof(PADS[0]);

    const char *const ROMANS[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    const Function FUNCTIONS[] = {Function::TONIC, Function::SUBDOMINANT, Function::TONIC, Function::SUBDOMINANT,
                                  Function::DOMINANT, Function::TONIC, Function::DOMINANT};

    const char *const SHARPS[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const char *const FLATS[] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
    // The white key a note is, or sits right of, within its octave.
    const int WHITE_OF[] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    const int PITCH_OF_WHITE[] = {0, 2, 4, 5, 7, 9, 11};

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 DARK_TEXT(0.04f, 0.04f, 0.05f, 1.0f);
    const osg::Vec4 CAPTION(0.50f, 0.51f, 0.55f, 1.0f);
    const osg::Vec4 DIAL(0.62f, 0.63f, 0.67f, 1.0f);
    const osg::Vec4 TRACK(0.17f, 0.18f, 0.21f, 1.0f);
    const osg::Vec4 PANEL(0.025f, 0.027f, 0.038f, 1.0f);
    const osg::Vec4 SLOT(0.07f, 0.075f, 0.09f, 1.0f);
    const osg::Vec4 WHITE_KEY(0.19f, 0.20f, 0.23f, 1.0f);
    const osg::Vec4 BLACK_KEY(0.055f, 0.06f, 0.075f, 1.0f);
    const osg::Vec4 KEY_MARK(0.42f, 0.43f, 0.47f, 1.0f);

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

    osg::Vec4 dimmed(const osg::Vec4 &color, float level)
    {
        return {color.r() * level, color.g() * level, color.b() * level, color.a()};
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

    osg::Vec3 around(float x, float y, float angle, float radius)
    {
        return {x + std::cos(angle) * radius, y + std::sin(angle) * radius, 0};
    }

    // A note's name as the key spells it: flats in the keys whose major
    // has flats, sharps otherwise.
    std::string spell(int pitchClass, int key, int scale)
    {
        const int major = (key - SCALES[scale].fromMajor + 12) % 12;
        const bool flats = major == 5 || major == 10 || major == 3 || major == 8 || major == 1;
        return (flats ? FLATS : SHARPS)[((pitchClass % 12) + 12) % 12];
    }

    int whiteIndex(int note)
    {
        return (note / 12) * 7 + WHITE_OF[note % 12];
    }

    bool isBlack(int note)
    {
        return PITCH_OF_WHITE[WHITE_OF[note % 12]] != note % 12;
    }

    std::string lowercase(std::string text)
    {
        for (char &c : text)
        {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return text;
    }

    const char *functionName(Function function)
    {
        switch (function)
        {
        case Function::TONIC:
            return "TONIC";
        case Function::SUBDOMINANT:
            return "SUBDOMINANT";
        case Function::DOMINANT:
            return "DOMINANT";
        case Function::BORROWED:
            return "BORROWED";
        }
        return "";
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

void Mesh::create()
{
    geometry = new osg::Geometry;
    geometry->setUseDisplayList(false);
    geometry->setDataVariance(osg::Object::DYNAMIC);
    vertices = new osg::Vec3Array;
    colors = new osg::Vec4Array;
    geometry->setVertexArray(vertices);
    geometry->setColorArray(colors, osg::Array::BIND_PER_VERTEX);
    geometry->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLES, 0, 0));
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

void Mesh::quad(const osg::Vec3 &a, const osg::Vec3 &b, const osg::Vec3 &c, const osg::Vec3 &d,
                const osg::Vec4 &ca, const osg::Vec4 &cb, const osg::Vec4 &cc, const osg::Vec4 &cd)
{
    add(a, ca);
    add(b, cb);
    add(c, cc);
    add(a, ca);
    add(c, cc);
    add(d, cd);
}

void Mesh::rect(float x0, float y0, float x1, float y1, const osg::Vec4 &color)
{
    quad({x0, y0, 0}, {x1, y0, 0}, {x1, y1, 0}, {x0, y1, 0}, color, color, color, color);
}

void Mesh::disc(float x, float y, float radius, const osg::Vec4 &color)
{
    constexpr int SEGMENTS = 20;
    for (int s = 0; s < SEGMENTS; s++)
    {
        add({x, y, 0}, color);
        add(around(x, y, TWO_PI * s / SEGMENTS, radius), color);
        add(around(x, y, TWO_PI * (s + 1) / SEGMENTS, radius), color);
    }
}

void Mesh::arc(float x, float y, float r0, float r1, float a0, float a1, const osg::Vec4 &color)
{
    const int segments = std::max(2, static_cast<int>(std::abs(a1 - a0) / 0.06f));
    for (int s = 0; s < segments; s++)
    {
        const float from = a0 + (a1 - a0) * s / segments;
        const float to = a0 + (a1 - a0) * (s + 1) / segments;
        quad(around(x, y, from, r0), around(x, y, from, r1), around(x, y, to, r1), around(x, y, to, r0), color, color,
             color, color);
    }
}

void Mesh::commit()
{
    static_cast<osg::DrawArrays *>(geometry->getPrimitiveSet(0))->setCount(vertices->size());
    vertices->dirty();
    colors->dirty();
    geometry->dirtyBound();
}

ChordPads::ChordPads(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _velocity(config.velocity)
{
    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    for (int row = 0; row < 4; row++)
    {
        float x = 0, y = 0;
        if (host->encoderCenter(host, host->encoderIndex(host, row, 0), &x, &y))
        {
            _rowY[row] = y;
        }
    }
    for (int col = 0; col < PARAMS; col++)
    {
        Knob knob;
        knob.param = static_cast<Param>(col);
        knob.encoder = host->encoderIndex(host, 0, col);
        if (knob.encoder < 0 || !host->encoderCenter(host, knob.encoder, &knob.x, &knob.y))
        {
            host->log(host, "Chord Pads needs the whole page: a top row knob is missing.");
            return;
        }
        host->claimEncoder(host, knob.encoder);
        _knobs.push_back(knob);
    }

    // "keys": {"pad1": [...], ...}, as the configurator places them; the
    // top, left and right edges in order otherwise.
    for (int i = 0; i < PAD_COUNT; i++)
    {
        Pad pad;
        pad.key = karl::sdk::configKey(host, ("pad" + std::to_string(i + 1)).c_str());
        if (pad.key < 0)
        {
            pad.key = host->keyIndex(host, PADS[i].edge, PADS[i].slot);
        }
        if (pad.key >= 0)
        {
            host->claimKey(host, pad.key, 1);
        }
        _pads.push_back(pad);
    }

    load();
    _ready = true;

    host->showEncoderBackground(host, false);
    _mesh.create();
    auto geode = new osg::Geode;
    geode->addDrawable(_mesh.geometry);
    _scene->addChild(geode);
    _pianoX = host->width / 2 - PIANO_WHITES * WHITE_WIDTH / 2;
    buildTexts();

    const std::vector<int> shown = shownNotes();
    if (!shown.empty())
    {
        const int low = whiteIndex(shown.front());
        _pianoTarget = low - low % 7;
        _pianoStart = static_cast<float>(_pianoTarget);
    }
    draw();
    refreshTexts();
    refreshKeys();
}

ChordPads::~ChordPads()
{
    releaseAll();
    if (_dirty)
    {
        save();
    }
}

Label ChordPads::makeLabel(float size, karl::sdk::Font font, const osg::Vec3 &at, osgText::Text::AlignmentType align)
{
    Label label;
    label.text = _host->makeText(_host, "", size, font);
    label.text->setAlignment(align);
    label.text->setPosition(at);
    _scene->addChild(label.text);
    return label;
}

void ChordPads::buildTexts()
{
    using karl::sdk::Font;
    const auto CENTER = osgText::Text::CENTER_CENTER;
    for (Knob &knob : _knobs)
    {
        knob.caption = makeLabel(CAPTION_SIZE, Font::BOLD, {knob.x, knob.y - CAPTION_DROP, 0}, CENTER);
        knob.caption.text->setColor(CAPTION);
        knob.caption.set(CAPTIONS[static_cast<int>(knob.param)]);
        knob.value = makeLabel(VALUE_SIZE, Font::BOLD, {knob.x, knob.y - VALUE_DROP, 0}, CENTER);
        knob.value.text->setColor(TEXT);
    }
    // The KEY dial: C at 12 o'clock, clockwise like a clock face.
    const Knob &keyKnob = _knobs[static_cast<int>(Param::KEY)];
    for (int note = 0; note < 12; note++)
    {
        _dial.push_back(makeLabel(DIAL_SIZE, Font::BOLD, around(keyKnob.x, keyKnob.y, TOP - note * SECTOR, DIAL_RADIUS),
                                  CENTER));
    }

    // The chord's name, big, between the second and third rows of knobs,
    // where no knob and no copper is. Its numeral and function on its left,
    // its notes on its right.
    const float nameY = (_rowY[1] + _rowY[2]) / 2;
    const float middle = _host->width / 2;
    _name = makeLabel(NAME_SIZE, Font::BOLD, {middle, nameY, 0}, CENTER);
    _numeral = makeLabel(NUMERAL_SIZE, Font::BOLD, {middle - SIDE_OFFSET, nameY + 10, 0}, CENTER);
    _function = makeLabel(SMALL_SIZE, Font::BOLD, {middle - SIDE_OFFSET, nameY - 22, 0}, CENTER);
    _function.text->setColor(CAPTION);
    _notes = makeLabel(NOTES_SIZE, Font::BOLD, {middle + SIDE_OFFSET, nameY + 10, 0}, CENTER);
    _notes.text->setColor(TEXT);
    _voicingText = makeLabel(SMALL_SIZE, Font::BOLD, {middle + SIDE_OFFSET, nameY - 22, 0}, CENTER);
    _voicingText.text->setColor(CAPTION);

    // The octave names on the piano's C keys: at most three show.
    for (int i = 0; i < 3; i++)
    {
        _octaveMarks.push_back(makeLabel(SMALL_SIZE, Font::BOLD, {0, 0, 0}, CENTER));
        _octaveMarks.back().text->setColor(KEY_MARK);
    }
    for (int i = 0; i < MOST_TILES; i++)
    {
        _tileTexts.push_back(makeLabel(TILE_TEXT, Font::BOLD, {0, 0, 0}, CENTER));
    }
}

void ChordPads::frame(const Input &input, float dt)
{
    if (!_ready)
    {
        return;
    }
    _showing = true;
    handlePads(input);
    handleKnobs(input);
    animate(dt);
    draw();
    refreshTexts();
    refreshKeys();
}

void ChordPads::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    if (!_showing)
    {
        releaseAll();
    }
    _showing = false;

    // The strums: each held pad sends its next note when its gap is up.
    for (Pad &pad : _pads)
    {
        if (!pad.held)
        {
            continue;
        }
        while (!pad.pending.empty() && pad.nextIn <= 0)
        {
            const int note = pad.pending.front();
            pad.pending.erase(pad.pending.begin());
            noteOn(note);
            pad.sent.push_back(note);
            pad.nextIn += pad.gap;
        }
        pad.nextIn -= dt;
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

void ChordPads::handleKnobs(const Input &input)
{
    for (Knob &knob : _knobs)
    {
        const int reading = input.angle[knob.encoder];
        if (reading < 0)
        {
            continue;
        }
        const float angle = reading * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (knob.param == Param::KEY)
        {
            knob.angle = angle;
            turnKey(knob);
            continue;
        }
        const float turned = std::isnan(knob.angle) ? 0.0f : std::remainder(angle - knob.angle, TWO_PI);
        knob.angle = angle;
        // Clockwise is a falling angle, and counts up. Gathered, so jitter
        // cancels out.
        knob.gathered -= turned;
        const float step = stepOf(knob.param);
        const int steps = static_cast<int>(knob.gathered / step);
        if (steps != 0)
        {
            knob.gathered -= steps * step;
            edit(knob.param, steps);
        }
    }
}

// KEY is absolute: the note the knob points at on its dial. The knob points
// where its angle says (anticlockwise from 3 o'clock, as drawn).
void ChordPads::turnKey(const Knob &knob)
{
    if (!_keyLive)
    {
        if (std::isnan(_keyFirstAngle))
        {
            _keyFirstAngle = knob.angle;
        }
        if (std::abs(std::remainder(knob.angle - _keyFirstAngle, TWO_PI)) < SECTOR * KEY_HYSTERESIS)
        {
            return;
        }
        _keyLive = true;
    }
    const float fromCurrent = std::remainder(knob.angle - (TOP - _key * SECTOR), TWO_PI);
    if (std::abs(fromCurrent) < SECTOR * KEY_HYSTERESIS)
    {
        return;
    }
    const int pointed = static_cast<int>(std::lround((TOP - knob.angle) / SECTOR));
    _key = ((pointed % 12) + 12) % 12;
    markDirty();
}

void ChordPads::edit(Param param, int steps)
{
    switch (param)
    {
    case Param::SCALE:
        _scale = std::clamp(_scale + steps, 0, SCALE_COUNT - 1);
        break;
    case Param::VOICING:
        _voicing = std::clamp(_voicing + steps, 0, VOICING_COUNT - 1);
        break;
    case Param::OCTAVE:
        _octave = std::clamp(_octave + steps, MIN_OCTAVE, MAX_OCTAVE);
        break;
    case Param::STRUM:
        _strum = std::clamp(_strum + steps * STRUM_STEP, 0, MAX_STRUM);
        break;
    case Param::VELOCITY:
        // Not saved: each start begins at the control's "velocity".
        _velocity = std::clamp(_velocity + steps, 1, 127);
        return;
    default:
        return;
    }
    markDirty();
}

void ChordPads::handlePads(const Input &input)
{
    for (size_t i = 0; i < _pads.size(); i++)
    {
        Pad &pad = _pads[i];
        const KeyState state = keyState(input, pad.key);
        if (state == KeyState::PUSHED)
        {
            press(static_cast<int>(i), input.alt);
            continue;
        }
        if (pad.held && !held(state))
        {
            release(pad);
        }
    }
}

// The notes go out from tick, which follows in the same frame: all at once
// without STRUM, one per gap with it.
void ChordPads::press(int index, bool downward)
{
    Pad &pad = _pads[index];
    release(pad);
    const Chord chord = chordOf(index);
    pad.notes = voiced(chord);
    if (pad.notes.empty())
    {
        return;
    }
    pad.pending = pad.notes;
    if (downward)
    {
        std::reverse(pad.pending.begin(), pad.pending.end());
    }
    pad.gap = _strum / 1000.0f;
    pad.nextIn = 0;
    pad.held = true;
    _current = index;
    _flash = 1;
    remember(nameOf(chord), colorOf(chord.function));
}

void ChordPads::release(Pad &pad)
{
    pad.held = false;
    pad.pending.clear();
    for (int note : pad.sent)
    {
        noteOff(note);
    }
    pad.sent.clear();
}

void ChordPads::releaseAll()
{
    for (Pad &pad : _pads)
    {
        release(pad);
    }
}

// A note two pads share is struck again by the second, and goes off with
// the last of them, so releasing one never cuts the other short.
void ChordPads::noteOn(int note)
{
    _noteHolds[note]++;
    _host->sendNote(_host, _config.port, _config.channel, note, _velocity);
}

void ChordPads::noteOff(int note)
{
    if (_noteHolds[note] == 0)
    {
        return;
    }
    _noteHolds[note]--;
    if (_noteHolds[note] == 0)
    {
        _host->sendNote(_host, _config.port, _config.channel, note, 0);
    }
}

// The same chord again flashes its tile rather than adding one.
void ChordPads::remember(const std::string &name, const osg::Vec4 &color)
{
    if (!_tiles.empty() && !_tiles.front().leaving && _tiles.front().name == name)
    {
        _tiles.front().flash = 1;
        return;
    }
    Tile tile;
    tile.name = name;
    tile.color = color;
    tile.x = _host->width / 2 + RIBBON_SLOTS * (TILE_WIDTH + TILE_GAP) / 2;
    _tiles.push_front(tile);
    while (static_cast<int>(_tiles.size()) > MOST_TILES)
    {
        _tiles.pop_back();
    }
}

Chord ChordPads::chordOf(int pad) const
{
    const PadDef &def = PADS[pad];
    const int *steps = SCALES[_scale].steps;
    const int d = def.degree;
    // The scale's note `k` steps above degree d, in semitones above the key.
    auto tone = [&](int k)
    { return steps[(d + k) % 7] + 12 * ((d + k) / 7); };

    Chord chord;
    chord.root = tone(0) + 12 * def.octave;
    chord.function = FUNCTIONS[d];
    const int third = tone(2) - tone(0);
    const int fifth = tone(4) - tone(0);
    std::string quality = third == 3 ? (fifth == 6 ? "°" : "m") : (fifth == 8 ? "+" : "");
    const std::string roman = third == 3 ? lowercase(ROMANS[d]) : ROMANS[d];
    const std::string upper = ROMANS[d];

    switch (def.kind)
    {
    case Kind::TRIAD:
        chord.intervals = {0, third, fifth};
        chord.suffix = quality;
        chord.numeral = roman + (quality == "m" ? "" : quality);
        break;
    case Kind::SEVENTH:
    {
        const int seventh = tone(6) - tone(0);
        chord.intervals = {0, third, fifth, seventh};
        // By third, fifth and seventh; the numeral says the same after it.
        if (third == 4 && fifth == 7)
        {
            chord.suffix = seventh == 11 ? "maj7" : "7";
        }
        else if (third == 3 && fifth == 7)
        {
            chord.suffix = seventh == 11 ? "mM7" : "m7";
        }
        else if (third == 3 && fifth == 6)
        {
            chord.suffix = seventh == 9 ? "°7" : "ø7";
        }
        else
        {
            chord.suffix = "+maj7";
        }
        chord.numeral = roman + (chord.suffix[0] == 'm' && chord.suffix != "maj7" ? chord.suffix.substr(1) : chord.suffix);
        break;
    }
    case Kind::FLAT_SEVEN:
        chord.root = 10;
        chord.intervals = {0, 4, 7};
        chord.numeral = "bVII";
        chord.function = Function::BORROWED;
        break;
    case Kind::SUS2:
        chord.intervals = {0, 2, 7};
        chord.suffix = "sus2";
        chord.numeral = upper + "sus2";
        break;
    case Kind::SUS4:
        chord.intervals = {0, 5, 7};
        chord.suffix = "sus4";
        chord.numeral = upper + "sus4";
        break;
    case Kind::ADD9:
        chord.intervals = {0, third, fifth, 14};
        chord.suffix = quality.empty() ? "add9" : quality + "add9";
        chord.numeral = roman + "add9";
        break;
    case Kind::SIX:
        chord.intervals = {0, third, fifth, 9};
        chord.suffix = quality + "6";
        chord.numeral = roman + "6";
        break;
    }
    return chord;
}

// Close: stacked from the root. Open: every other note up an octave. Drop
// 2: the second highest down an octave. Spread: the root alone an octave
// below, the chord close above it.
std::vector<int> ChordPads::voiced(const Chord &chord) const
{
    std::vector<int> intervals = chord.intervals;
    switch (_voicing)
    {
    case OPEN:
        for (size_t i = 1; i < intervals.size(); i += 2)
        {
            intervals[i] += 12;
        }
        break;
    case DROP_2:
        if (intervals.size() >= 3)
        {
            intervals[intervals.size() - 2] -= 12;
        }
        break;
    case SPREAD:
        intervals.insert(intervals.begin(), -12);
        break;
    default:
        break;
    }
    std::sort(intervals.begin(), intervals.end());

    const int root = 12 * (_octave + 1) + _key + chord.root;
    std::vector<int> notes;
    for (int interval : intervals)
    {
        const int note = root + interval;
        if (note >= 0 && note <= 127)
        {
            notes.push_back(note);
        }
    }
    return notes;
}

std::vector<int> ChordPads::shownNotes() const
{
    const Pad &pad = _pads[_current];
    return pad.held ? pad.notes : voiced(chordOf(_current));
}

// The borrowed bVII is a flat seventh whatever the key: Bb in C.
std::string ChordPads::nameOf(const Chord &chord) const
{
    const int pitchClass = (_key + chord.root) % 12;
    const std::string root = chord.function == Function::BORROWED ? FLATS[pitchClass] : noteName(pitchClass);
    return root + chord.suffix;
}

std::string ChordPads::noteName(int pitchClass) const
{
    return spell(pitchClass, _key, _scale);
}

// The scale's hue: tonic chords pale, subdominant fuller and a little one
// way round the wheel, dominant deep and the other way. The borrowed chord
// takes the opposite hue: it comes from outside the key.
osg::Vec4 ChordPads::colorOf(Function function) const
{
    const float hue = SCALES[_scale].hue;
    switch (function)
    {
    case Function::TONIC:
        return hsv(hue, 0.42f, 1.0f);
    case Function::SUBDOMINANT:
        return hsv(hue + 0.06f, 0.72f, 0.95f);
    case Function::DOMINANT:
        return hsv(hue - 0.06f, 0.95f, 1.0f);
    case Function::BORROWED:
        return hsv(hue + 0.5f, 0.55f, 0.95f);
    }
    return WHITE;
}

std::string ChordPads::valueOf(Param param) const
{
    switch (param)
    {
    case Param::KEY:
        return noteName(_key);
    case Param::SCALE:
        return SCALES[_scale].label;
    case Param::VOICING:
        return VOICING_LABELS[_voicing];
    case Param::OCTAVE:
        return std::to_string(_octave);
    case Param::STRUM:
        return _strum == 0 ? "OFF" : std::to_string(_strum) + " MS";
    case Param::VELOCITY:
        return std::to_string(_velocity);
    }
    return "";
}

void ChordPads::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string ChordPads::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void ChordPads::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Chord Pads: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    _key = std::clamp(data.value("key", _key), 0, 11);
    const std::string scale = data.value("scale", std::string());
    for (int i = 0; i < SCALE_COUNT; i++)
    {
        if (scale == SCALES[i].name)
        {
            _scale = i;
        }
    }
    const std::string voicing = data.value("voicing", std::string());
    for (int i = 0; i < VOICING_COUNT; i++)
    {
        if (voicing == VOICINGS[i])
        {
            _voicing = i;
        }
    }
    _octave = std::clamp(data.value("octave", _octave), MIN_OCTAVE, MAX_OCTAVE);
    _strum = std::clamp(data.value("strum", _strum), 0, MAX_STRUM);
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// settings rather than half of these.
void ChordPads::save()
{
    _dirty = false;
    const nlohmann::json data = {{"version", 1},
                                 {"key", _key},
                                 {"scale", SCALES[_scale].name},
                                 {"voicing", VOICINGS[_voicing]},
                                 {"octave", _octave},
                                 {"strum", _strum}};
    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Chord Pads: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Chord Pads: could not save " + path + ": " + error.message()).c_str());
    }
}

void ChordPads::animate(float dt)
{
    _flash = std::max(0.0f, _flash - dt * 2.5f);

    // Held notes glow in their pad's color, released ones fade.
    for (float &glow : _glow)
    {
        glow = std::max(0.0f, glow - dt * 4.0f);
    }
    for (size_t i = 0; i < _pads.size(); i++)
    {
        if (!_pads[i].held)
        {
            continue;
        }
        const osg::Vec4 color = colorOf(chordOf(static_cast<int>(i)).function);
        for (int note : _pads[i].sent)
        {
            _glow[note] = 1;
            _glowColor[note] = color;
        }
    }

    // The piano holds still while the chord fits on it, else glides to the
    // C or F below its lowest note (or that note itself, when the chord is
    // wide).
    const std::vector<int> shown = shownNotes();
    if (!shown.empty())
    {
        const int low = whiteIndex(shown.front());
        const int high = whiteIndex(shown.back()) + (isBlack(shown.back()) ? 1 : 0);
        auto fits = [&](int start)
        { return low >= start && high <= start + PIANO_WHITES - 1; };
        if (!fits(_pianoTarget))
        {
            const int step = low % 7;
            _pianoTarget = low - (step >= 3 ? step - 3 : step);
            if (!fits(_pianoTarget))
            {
                _pianoTarget = low;
            }
        }
    }
    _pianoStart += (_pianoTarget - _pianoStart) * std::min(1.0f, dt * 10.0f);

    // The ribbon: the newest on the right, the others slide left, the
    // ninth fades away.
    const float right = _host->width / 2 + RIBBON_SLOTS * (TILE_WIDTH + TILE_GAP) / 2 - TILE_GAP / 2;
    for (size_t i = 0; i < _tiles.size(); i++)
    {
        Tile &tile = _tiles[i];
        const float target = right - TILE_WIDTH - i * (TILE_WIDTH + TILE_GAP);
        tile.x += (target - tile.x) * std::min(1.0f, dt * 12.0f);
        tile.leaving = static_cast<int>(i) >= RIBBON_SLOTS;
        tile.alpha = tile.leaving ? std::max(0.0f, tile.alpha - dt * 4.0f) : std::min(1.0f, tile.alpha + dt * 6.0f);
        tile.flash = std::max(0.0f, tile.flash - dt * 3.0f);
    }
    while (!_tiles.empty() && _tiles.back().leaving && _tiles.back().alpha <= 0)
    {
        _tiles.pop_back();
    }
}

void ChordPads::draw()
{
    _mesh.clear();
    _mesh.rect(0, 0, _host->width, _host->height, PANEL);

    const Chord chord = chordOf(_current);
    const osg::Vec4 color = colorOf(chord.function);
    drawGlow(_host->width / 2, (_rowY[1] + _rowY[2]) / 2, 330, 46, faded(color, 0.10f + 0.22f * _flash));
    drawKnobs();
    drawPiano(shownNotes(), color);
    drawRibbon();
    _mesh.commit();
}

// A soft blob of light, strongest in the middle and gone at the edges.
void ChordPads::drawGlow(float x, float y, float halfWidth, float halfHeight, const osg::Vec4 &color)
{
    constexpr int COLUMNS = 16, ROWS = 6;
    auto at = [&](int c, int r)
    { return osg::Vec3(x + halfWidth * (2.0f * c / COLUMNS - 1), y + halfHeight * (2.0f * r / ROWS - 1), 0); };
    auto tint = [&](int c, int r)
    {
        const float u = 2.0f * c / COLUMNS - 1, v = 2.0f * r / ROWS - 1;
        return faded(color, color.a() * (1 - u * u) * (1 - v * v));
    };
    for (int c = 0; c < COLUMNS; c++)
    {
        for (int r = 0; r < ROWS; r++)
        {
            _mesh.quad(at(c, r), at(c + 1, r), at(c + 1, r + 1), at(c, r + 1), tint(c, r), tint(c + 1, r),
                       tint(c + 1, r + 1), tint(c, r + 1));
        }
    }
}

void ChordPads::drawKnobs()
{
    const osg::Vec4 accent = colorOf(Function::TONIC);
    for (const Knob &knob : _knobs)
    {
        if (knob.param == Param::KEY)
        {
            const osg::Vec3 chosen = around(knob.x, knob.y, TOP - _key * SECTOR, DIAL_RADIUS);
            _mesh.disc(chosen.x(), chosen.y(), DIAL_DOT, accent);
            // Where the knob points, which picks the key once it turns.
            if (!std::isnan(knob.angle))
            {
                const float half = 0.05f;
                _mesh.arc(knob.x, knob.y, POINTER_INNER, POINTER_OUTER, knob.angle - half, knob.angle + half,
                          _keyLive ? WHITE : CAPTION);
            }
            continue;
        }

        _mesh.arc(knob.x, knob.y, GAUGE_INNER, GAUGE_OUTER, GAUGE_FROM, GAUGE_FROM - GAUGE_SWEEP, TRACK);
        auto angleAt = [](float share)
        { return GAUGE_FROM - GAUGE_SWEEP * share; };
        const float middle = (GAUGE_INNER + GAUGE_OUTER) / 2;

        // Choices as dots along the gauge, amounts as a filled arc.
        int choices = 0, chosen = 0;
        switch (knob.param)
        {
        case Param::SCALE:
            choices = SCALE_COUNT, chosen = _scale;
            break;
        case Param::VOICING:
            choices = VOICING_COUNT, chosen = _voicing;
            break;
        case Param::OCTAVE:
            choices = MAX_OCTAVE - MIN_OCTAVE + 1, chosen = _octave - MIN_OCTAVE;
            break;
        default:
            break;
        }
        if (choices > 0)
        {
            for (int i = 0; i < choices; i++)
            {
                const osg::Vec3 dot = around(knob.x, knob.y, angleAt(float(i) / (choices - 1)), middle);
                _mesh.disc(dot.x(), dot.y(), i == chosen ? 6.0f : 3.5f, i == chosen ? accent : CAPTION);
            }
            continue;
        }
        const float share = knob.param == Param::STRUM ? float(_strum) / MAX_STRUM : (_velocity - 1) / 126.0f;
        if (share > 0)
        {
            _mesh.arc(knob.x, knob.y, GAUGE_INNER - 1, GAUGE_OUTER + 1, GAUGE_FROM, angleAt(share), accent);
        }
        const osg::Vec3 end = around(knob.x, knob.y, angleAt(share), middle);
        _mesh.disc(end.x(), end.y(), 5.0f, share > 0 ? accent : CAPTION);
    }
}

// Two octaves between the third and fourth rows of knobs. The flex's copper
// runs down through it in thin lines between the knob columns: the keys are
// big plain blocks, which a hairline does not hide.
void ChordPads::drawPiano(const std::vector<int> &shown, const osg::Vec4 &color)
{
    const float y0 = (_rowY[2] + _rowY[3]) / 2 - PIANO_HEIGHT / 2;
    const float y1 = y0 + PIANO_HEIGHT;
    const float left = _pianoX, right = _pianoX + PIANO_WHITES * WHITE_WIDTH;
    auto isShown = [&](int note)
    { return std::find(shown.begin(), shown.end(), note) != shown.end(); };
    // Lit while it sounds, a hint of the chord's color while it only shows.
    auto fill = [&](int note, const osg::Vec4 &base)
    {
        const float ghost = isShown(note) ? 0.3f : 0.0f;
        const float glow = _glow[note];
        const osg::Vec4 lit = glow > 0 ? mix(_glowColor[note], WHITE, 0.15f * glow) : color;
        return mix(base, lit, std::max(ghost, glow));
    };

    const int first = static_cast<int>(std::floor(_pianoStart));
    int mark = 0;
    for (int w = first; w <= first + PIANO_WHITES; w++)
    {
        const int note = (w / 7) * 12 + PITCH_OF_WHITE[w % 7];
        const float x0 = std::max(left, _pianoX + (w - _pianoStart) * WHITE_WIDTH + 1);
        const float x1 = std::min(right, _pianoX + (w + 1 - _pianoStart) * WHITE_WIDTH - 1);
        if (w < 0 || note > 127 || x1 - x0 <= 0)
        {
            continue;
        }
        _mesh.rect(x0, y0, x1, y1, fill(note, WHITE_KEY));
        if (isShown(note))
        {
            _mesh.disc((x0 + x1) / 2, y0 + 30, 5, _glow[note] > 0 ? WHITE : color);
        }
        // The C's octave, on keys wholly in view.
        if (note % 12 == 0 && mark < static_cast<int>(_octaveMarks.size()) && x1 - x0 >= WHITE_WIDTH - 3)
        {
            Label &label = _octaveMarks[mark++];
            label.set("C" + std::to_string(note / 12 - 1));
            label.text->setPosition({(x0 + x1) / 2, y0 + 11, 0});
            label.text->setNodeMask(~0u);
        }
    }
    for (; mark < static_cast<int>(_octaveMarks.size()); mark++)
    {
        _octaveMarks[mark].text->setNodeMask(0);
    }

    for (int w = first - 1; w <= first + PIANO_WHITES; w++)
    {
        const int step = ((w % 7) + 7) % 7;
        if (w < 0 || step == 2 || step == 6)
        {
            continue;
        }
        const int note = (w / 7) * 12 + PITCH_OF_WHITE[step] + 1;
        const float center = _pianoX + (w + 1 - _pianoStart) * WHITE_WIDTH;
        const float x0 = std::max(left, center - BLACK_WIDTH / 2);
        const float x1 = std::min(right, center + BLACK_WIDTH / 2);
        if (note > 127 || x1 - x0 <= 0)
        {
            continue;
        }
        _mesh.rect(x0, y1 - BLACK_HEIGHT, x1, y1, fill(note, BLACK_KEY));
        if (isShown(note) && x1 - x0 > 10)
        {
            _mesh.disc((x0 + x1) / 2, y1 - BLACK_HEIGHT + 12, 4, _glow[note] > 0 ? WHITE : color);
        }
    }
}

// Under the last row of knobs, above KARL's labels for the bottom keys. The
// copper there crosses the tiles in thin lines; like the piano keys, they
// are plain blocks of color that read through it.
void ChordPads::drawRibbon()
{
    const float y0 = BOTTOM_BAR + 4;
    const float y1 = y0 + TILE_HEIGHT;
    const float right = _host->width / 2 + RIBBON_SLOTS * (TILE_WIDTH + TILE_GAP) / 2 - TILE_GAP / 2;
    for (int i = 0; i < RIBBON_SLOTS; i++)
    {
        const float x = right - TILE_WIDTH - i * (TILE_WIDTH + TILE_GAP);
        _mesh.rect(x, y0, x + TILE_WIDTH, y1, SLOT);
    }
    for (size_t i = 0; i < _tileTexts.size(); i++)
    {
        Label &label = _tileTexts[i];
        if (i >= _tiles.size())
        {
            label.text->setNodeMask(0);
            continue;
        }
        const Tile &tile = _tiles[i];
        const osg::Vec4 body = mix(tile.color, WHITE, 0.6f * tile.flash);
        _mesh.rect(tile.x, y0, tile.x + TILE_WIDTH, y1, faded(body, tile.alpha));
        label.set(tile.name);
        label.text->setPosition({tile.x + TILE_WIDTH / 2, (y0 + y1) / 2, 0});
        label.text->setColor(faded(DARK_TEXT, tile.alpha));
        label.text->setNodeMask(~0u);
    }
}

void ChordPads::refreshTexts()
{
    for (Knob &knob : _knobs)
    {
        knob.value.set(valueOf(knob.param));
    }
    for (int note = 0; note < 12; note++)
    {
        _dial[note].set(spell(note, note, _scale));
        _dial[note].text->setColor(note == _key ? DARK_TEXT : DIAL);
    }

    const Chord chord = chordOf(_current);
    const osg::Vec4 color = colorOf(chord.function);
    const std::string name = nameOf(chord);
    if (name != _name.shown)
    {
        // Long names shrink to stay clear of the numeral and the notes.
        _name.set(name);
        _name.text->setCharacterSize(NAME_SIZE);
        const osg::BoundingBox box = _name.text->getBoundingBox();
        const float width = box.xMax() - box.xMin();
        if (width > NAME_MAX_WIDTH)
        {
            _name.text->setCharacterSize(NAME_SIZE * NAME_MAX_WIDTH / width);
        }
    }
    _name.text->setColor(mix(TEXT, WHITE, _flash));
    _numeral.set(chord.numeral);
    _numeral.text->setColor(color);
    _function.set(functionName(chord.function));

    std::string notes;
    for (int note : shownNotes())
    {
        notes += (notes.empty() ? "" : "  ") + noteName(note) + std::to_string(note / 12 - 1);
    }
    _notes.set(notes);
    _voicingText.set(std::string(VOICING_LABELS[_voicing]) + " VOICING");
}

// Pads in their chord's function color: dim at rest, brighter for the chord
// shown, near white while held.
void ChordPads::refreshKeys()
{
    for (size_t i = 0; i < _pads.size(); i++)
    {
        Pad &pad = _pads[i];
        if (pad.key < 0)
        {
            continue;
        }
        const Chord chord = chordOf(static_cast<int>(i));
        const std::string label = nameOf(chord);
        if (label != pad.shownLabel)
        {
            pad.shownLabel = label;
            _host->setLabel(_host, pad.key, label.c_str());
        }
        const osg::Vec4 color = colorOf(chord.function);
        const osg::Vec4 shown = pad.held                         ? mix(color, WHITE, 0.3f)
                                : static_cast<int>(i) == _current ? dimmed(color, 0.8f)
                                                                  : dimmed(color, 0.45f);
        setKeyColor(pad.key, rgb(shown), pad.shownColor);
    }
}

// Only on a change: a key's color is also its LED.
void ChordPads::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}
