#include "Fifths.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>

using namespace fifths;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;
    constexpr float TOP = PI / 2;
    constexpr float SECTOR = TWO_PI / 12;

    // The wheel around the key knob: the knob covers 48 px and its
    // neighbours are about 188 px away. Minor keys in the inner band, major
    // keys in the outer one.
    constexpr float WHEEL_INNER = 50.0f;
    constexpr float WHEEL_MID = 64.0f;
    constexpr float WHEEL_OUTER = 86.0f;
    constexpr float MAJOR_RADIUS = 75.0f;
    constexpr float MINOR_RADIUS = 57.0f;
    constexpr float MAJOR_SIZE = 15.0f;
    constexpr float MINOR_SIZE = 10.0f;
    // A sector is only left once the knob is this far (in sectors) past its
    // edge, so a knob resting on an edge does not flicker between two keys.
    constexpr float HYSTERESIS = 0.1f;

    // Positions on the other knobs, drawn on their outer side.
    constexpr float TICK_INNER = 55.0f;
    constexpr float TICK_OUTER = 62.0f;
    constexpr float TICK_SPAN = 100.0f * PI / 180.0f;

    // In the gap between the four knobs. The band across its middle is free
    // from edge to edge: the notes, then a wide piano. The chord name sits
    // lower, between the bottom knobs. A copper line runs down the middle
    // of the gap: the name and the piano are big enough to cross it.
    constexpr float NOTES_RISE = 4.0f;
    constexpr float NOTES_SIZE = 12.0f;
    constexpr float PIANO_DROP = 40.0f;
    constexpr float PIANO_WIDTH = 200.0f;
    constexpr float PIANO_HEIGHT = 30.0f;
    constexpr float NAME_RISE = 26.0f;
    constexpr float NAME_SIZE = 28.0f;
    constexpr float NAME_WIDTH = 84.0f;
    constexpr float TITLE_RISE = 60.0f;
    constexpr float TITLE_SHIFT = 12.0f;
    constexpr float TITLE_SIZE = 13.0f;
    constexpr float LABEL_DROP = 61.0f;
    constexpr float LABEL_SIZE = 12.0f;
    constexpr float PANEL_INSET = 6.0f;
    constexpr int ARC_SEGMENTS = 6;
    constexpr int CIRCLE_SEGMENTS = 96;

    constexpr int FILL_BIN = 1;
    constexpr int LINE_BIN = 2;
    constexpr int PIANO_BIN = 3;
    constexpr int TEXT_BIN = 4;

    // Knob travel per step, in radians.
    constexpr float LIST_TURN = 0.35f;
    constexpr float OCTAVE_TURN = 0.5f;
    constexpr float STRUM_TURN = 0.06f;
    constexpr int STRUM_STEP = 5;
    constexpr int MAX_STRUM = 250;
    constexpr int MIN_OCTAVE = 0;
    constexpr int MAX_OCTAVE = 7;
    constexpr int CHOICES = 10; // major and minor, five chords each
    constexpr float SAVE_DELAY = 1.0f;

    const int MAJOR_SCALE[7] = {0, 2, 4, 5, 7, 9, 11};
    const int MINOR_SCALE[7] = {0, 2, 3, 5, 7, 8, 10};

    const char *const SHARP_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const char *const FLAT_NAMES[12] = {"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
    const char *const EXTENSION_NAMES[5] = {"TRIAD", "7TH", "9TH", "SUS2", "SUS4"};
    const char *const VOICING_NAMES[5] = {"ROOT", "1ST INV", "2ND INV", "3RD INV", "OPEN"};

    // Intervals above the root, as the chords are built, and their names.
    const std::map<std::vector<int>, std::string> SUFFIXES = {
        {{0, 4, 7}, ""},
        {{0, 3, 7}, "m"},
        {{0, 3, 6}, "dim"},
        {{0, 4, 8}, "aug"},
        {{0, 2, 7}, "sus2"},
        {{0, 5, 7}, "sus4"},
        {{0, 4, 7, 11}, "maj7"},
        {{0, 3, 7, 10}, "m7"},
        {{0, 4, 7, 10}, "7"},
        {{0, 3, 6, 10}, "m7b5"},
        {{0, 4, 7, 11, 14}, "maj9"},
        {{0, 3, 7, 10, 14}, "m9"},
        {{0, 4, 7, 10, 14}, "9"},
        {{0, 3, 7, 10, 13}, "m7b9"},
        {{0, 3, 6, 10, 13}, "m7b5b9"},
    };

    enum class Function
    {
        TONIC,
        SUBDOMINANT,
        DOMINANT,
    };

    // By degree, in major as in minor: I iii vi / i III VI rest, ii IV / ii iv
    // lead away, V vii / v VII lead home.
    const Function FUNCTIONS[7] = {Function::TONIC, Function::SUBDOMINANT, Function::TONIC, Function::SUBDOMINANT,
                                   Function::DOMINANT, Function::TONIC, Function::DOMINANT};

    // Where each degree of a major key sits on the wheel, from the key's
    // sector: IV I V outside, ii vi iii inside, vii next to iii. A minor key
    // shares its relative major's chords, so the same seven cells.
    struct Cell
    {
        bool outer;
        int offset;
    };
    const Cell MAJOR_CELLS[7] = {{true, 0}, {false, -1}, {false, 1}, {true, -1}, {true, 1}, {false, 0}, {false, 2}};

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 BLACK(0, 0, 0, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 SOFT(0.78f, 0.79f, 0.82f, 1.0f);
    const osg::Vec4 DIM(0.40f, 0.41f, 0.45f, 1.0f);
    const osg::Vec4 TITLE(0.55f, 0.56f, 0.6f, 1.0f);
    const osg::Vec4 PANEL(0.03f, 0.032f, 0.045f, 1.0f);
    const osg::Vec4 PANEL_EDGE(0.16f, 0.17f, 0.2f, 1.0f);
    const osg::Vec4 IVORY(0.80f, 0.80f, 0.82f, 1.0f);
    const osg::Vec4 EBONY(0.10f, 0.10f, 0.12f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);
    const osg::Vec4 TONIC(0.35f, 0.62f, 1.0f, 1.0f);
    const osg::Vec4 SUBDOMINANT(0.98f, 0.72f, 0.25f, 1.0f);
    const osg::Vec4 DOMINANT(1.0f, 0.38f, 0.32f, 1.0f);

    osg::Vec4 colorOf(Function function)
    {
        switch (function)
        {
        case Function::SUBDOMINANT:
            return SUBDOMINANT;
        case Function::DOMINANT:
            return DOMINANT;
        default:
            return TONIC;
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

    int wrap12(int value)
    {
        return ((value % 12) + 12) % 12;
    }

    // The point at `angle` (radians, anticlockwise from 3 o'clock) on a
    // circle of `radius` around `center`.
    osg::Vec3 around(const osg::Vec3 &center, float angle, float radius)
    {
        return center + osg::Vec3(std::cos(angle), std::sin(angle), 0) * radius;
    }

    // The middle of a sector, clockwise from C at 12 o'clock.
    float sectorAngle(int sector)
    {
        return TOP - SECTOR * sector;
    }

    osg::Vec3 centerOf(const Knob &knob)
    {
        return osg::Vec3(knob.x, knob.y, 0);
    }

    // Key names of the wheel's sectors: sharps up to F#, flats from Db.
    bool flatsIn(int sector)
    {
        return sector >= 7;
    }

    std::string noteName(int note, bool flats)
    {
        return (flats ? FLAT_NAMES : SHARP_NAMES)[wrap12(note)];
    }

    std::string majorKeyName(int sector)
    {
        return noteName(7 * sector, flatsIn(sector));
    }

    std::string minorKeyName(int sector)
    {
        return noteName(7 * sector + 9, flatsIn(sector));
    }

    std::string suffixOf(const std::vector<int> &intervals)
    {
        const auto found = SUFFIXES.find(intervals);
        return found == SUFFIXES.end() ? "" : found->second;
    }

    std::vector<int> voiced(std::vector<int> intervals, Voicing voicing)
    {
        const int size = static_cast<int>(intervals.size());
        if (voicing == Voicing::OPEN)
        {
            if (size >= 3)
            {
                intervals[1] += 12;
            }
        }
        else
        {
            // A triad has no 3rd inversion: it stays on its 2nd.
            const int inversion = std::min(static_cast<int>(voicing), size - 1);
            for (int i = 0; i < inversion; i++)
            {
                intervals[i] += 12;
            }
        }
        std::sort(intervals.begin(), intervals.end());
        return intervals;
    }

    // Steps of `step` radians turned since the last frame. Clockwise is a
    // falling angle, and counts up. Gathered, so jitter cancels out.
    int turnSteps(Knob &knob, const Input &input, float step)
    {
        const int raw = input.angle[knob.encoder];
        if (raw < 0)
        {
            return 0;
        }
        const float angle = raw * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(knob.angle))
        {
            knob.angle = angle;
            return 0;
        }
        knob.gathered -= std::remainder(angle - knob.angle, TWO_PI);
        knob.angle = angle;
        const int steps = static_cast<int>(knob.gathered / step);
        knob.gathered -= steps * step;
        return steps;
    }

    int claimed(const karl::sdk::Host *host, const char *role, int fallbackSlot)
    {
        int key = karl::sdk::configKey(host, role);
        if (key < 0)
        {
            key = host->keyIndex(host, karl::sdk::Edge::TOP, fallbackSlot);
        }
        if (key >= 0)
        {
            host->claimKey(host, key, 1);
        }
        return key;
    }

    void rect(Mesh &mesh, float x0, float y0, float x1, float y1, const osg::Vec4 &color)
    {
        for (const auto &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0),
                              osg::Vec3(x0, y0, 0), osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0)})
        {
            mesh.add(v, color);
        }
    }

    // A ring sector between two radii, from angle a0 to a1.
    void band(Mesh &mesh, const osg::Vec3 &center, float r0, float r1, float a0, float a1, const osg::Vec4 &color)
    {
        for (int s = 0; s < ARC_SEGMENTS; s++)
        {
            const float b0 = a0 + (a1 - a0) * s / ARC_SEGMENTS;
            const float b1 = a0 + (a1 - a0) * (s + 1) / ARC_SEGMENTS;
            mesh.add(around(center, b0, r0), color);
            mesh.add(around(center, b0, r1), color);
            mesh.add(around(center, b1, r1), color);
            mesh.add(around(center, b0, r0), color);
            mesh.add(around(center, b1, r1), color);
            mesh.add(around(center, b1, r0), color);
        }
    }

    void circle(Mesh &mesh, const osg::Vec3 &center, float radius, const osg::Vec4 &color)
    {
        for (int s = 0; s < CIRCLE_SEGMENTS; s++)
        {
            mesh.add(around(center, TWO_PI * s / CIRCLE_SEGMENTS, radius), color);
            mesh.add(around(center, TWO_PI * (s + 1) / CIRCLE_SEGMENTS, radius), color);
        }
    }

    // `count` places on the outer side of a knob (`side` 0 = right, PI =
    // left), going clockwise, the one at `index` lit.
    void ticks(Mesh &mesh, const Knob &knob, float side, int count, int index, const osg::Vec4 &lit)
    {
        const osg::Vec3 center = centerOf(knob);
        for (int i = 0; i < count; i++)
        {
            const float angle = side + TICK_SPAN / 2 - TICK_SPAN * i / (count - 1);
            const osg::Vec4 color = i == index ? lit : faded(DIM, 0.7f);
            const float outer = i == index ? TICK_OUTER + 3 : TICK_OUTER;
            mesh.add(around(center, angle, TICK_INNER), color);
            mesh.add(around(center, angle, outer), color);
        }
    }
}

void Mesh::create(GLenum mode, int bin)
{
    geometry = new osg::Geometry;
    geometry->setUseDisplayList(false);
    geometry->setDataVariance(osg::Object::DYNAMIC);
    geometry->getOrCreateStateSet()->setRenderBinDetails(bin, "RenderBin");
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

Fifths::Fifths(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _strum(config.strum)
{
    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    if (!findKnobs())
    {
        host->log(host, "Fifths needs a 2x2 block of knobs (link and span [2, 2]).");
        return;
    }
    for (const Knob *knob : {&_keyKnob, &_chordKnob, &_voicingKnob, &_octaveKnob})
    {
        host->claimEncoder(host, knob->encoder);
    }
    _ready = true;
    load();

    // "keys": {"deg1": [...], ..., "hold": [...]}, as the configurator places
    // them; the top row from the left otherwise.
    for (int degree = 0; degree < 7; degree++)
    {
        const std::string role = "deg" + std::to_string(degree + 1);
        _chordKeys[degree].key = claimed(host, role.c_str(), degree);
    }
    _holdKey = claimed(host, "hold", 7);
    if (_holdKey >= 0)
    {
        host->setLabel(host, _holdKey, "HOLD");
    }

    host->showEncoderBackground(host, false);
    auto geode = new osg::Geode;
    _fill.create(GL_TRIANGLES, FILL_BIN);
    _lines.create(GL_LINES, LINE_BIN);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(1.5f));
    _piano.create(GL_TRIANGLES, PIANO_BIN);
    geode->addDrawable(_fill.geometry);
    geode->addDrawable(_lines.geometry);
    geode->addDrawable(_piano.geometry);
    _scene->addChild(geode);
    buildTexts();

    const Chord shown = chordOf(_lastDegree);
    draw(shown, false);
    refreshTexts(shown, false, false);
    refreshKeys();
}

Fifths::~Fifths()
{
    stop();
    if (_dirty)
    {
        save();
    }
}

// The top left 2x2 of the knobs under the surface.
bool Fifths::findKnobs()
{
    std::vector<Knob> knobs;
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        Knob knob;
        if (!_host->encoderCenter(_host, encoder, &knob.x, &knob.y))
        {
            continue;
        }
        if (knob.x >= 0 && knob.y >= 0 && knob.x <= _host->width && knob.y <= _host->height)
        {
            knob.encoder = encoder;
            knobs.push_back(knob);
        }
    }
    if (knobs.size() < 4)
    {
        return false;
    }
    // Top row first, then left to right.
    std::sort(knobs.begin(), knobs.end(), [](const Knob &a, const Knob &b)
              { return std::abs(a.y - b.y) > 1 ? a.y > b.y : a.x < b.x; });
    const float topY = knobs[0].y;
    const float leftX = knobs[0].x;
    auto next = [&](bool sameRow, bool sameColumn, Knob &out)
    {
        for (const Knob &knob : knobs)
        {
            const bool row = std::abs(knob.y - topY) < 1;
            const bool column = std::abs(knob.x - leftX) < 1;
            if (row == sameRow && column == sameColumn)
            {
                out = knob;
                return true;
            }
        }
        return false;
    };
    _keyKnob = knobs[0];
    return next(true, false, _chordKnob) && next(false, true, _voicingKnob) && next(false, false, _octaveKnob);
}

void Fifths::buildTexts()
{
    auto make = [&](float size, karl::sdk::Font font, const osg::Vec3 &at)
    {
        osg::ref_ptr<osgText::Text> text = _host->makeText(_host, "", size, font);
        text->setAlignment(osgText::Text::CENTER_CENTER);
        text->setPosition(at);
        text->getOrCreateStateSet()->setRenderBinDetails(TEXT_BIN, "RenderBin");
        _scene->addChild(text);
        return text;
    };

    const osg::Vec3 wheel = centerOf(_keyKnob);
    for (int sector = 0; sector < 12; sector++)
    {
        _majorLabels[sector] = make(MAJOR_SIZE, karl::sdk::Font::BOLD, around(wheel, sectorAngle(sector), MAJOR_RADIUS));
        _majorLabels[sector]->setText(majorKeyName(sector), osgText::String::ENCODING_UTF8);
        _minorLabels[sector] = make(MINOR_SIZE, karl::sdk::Font::REGULAR, around(wheel, sectorAngle(sector), MINOR_RADIUS));
        _minorLabels[sector]->setText(minorKeyName(sector) + "m", osgText::String::ENCODING_UTF8);
    }

    const osg::Vec3 gap = (centerOf(_keyKnob) + centerOf(_chordKnob) + centerOf(_voicingKnob) + centerOf(_octaveKnob)) / 4;
    // Up between the wheel and the chord knob, shifted right where the wheel
    // curves away.
    _title = make(TITLE_SIZE, karl::sdk::Font::BOLD, osg::Vec3(gap.x() + TITLE_SHIFT, _keyKnob.y + TITLE_RISE, 0));
    _title->setColor(TITLE);
    _notes = make(NOTES_SIZE, karl::sdk::Font::BOLD, gap + osg::Vec3(0, NOTES_RISE, 0));
    _name = make(NAME_SIZE, karl::sdk::Font::BOLD, osg::Vec3(gap.x(), _voicingKnob.y + NAME_RISE, 0));
    _chordLabel = make(LABEL_SIZE, karl::sdk::Font::BOLD, centerOf(_chordKnob) - osg::Vec3(0, LABEL_DROP, 0));
    _voicingLabel = make(LABEL_SIZE, karl::sdk::Font::BOLD, centerOf(_voicingKnob) - osg::Vec3(0, LABEL_DROP, 0));
    _octaveLabel = make(LABEL_SIZE, karl::sdk::Font::BOLD, centerOf(_octaveKnob) - osg::Vec3(0, LABEL_DROP, 0));
}

void Fifths::frame(const Input &input, float)
{
    if (!_ready)
    {
        return;
    }
    _visible = true;
    handleKeys(input);
    handleKnobs(input);

    // The chord sounding, or the one that the last key would play now.
    const bool lit = _sounding.active();
    const Chord shown = lit ? _sounding.chord : chordOf(_lastDegree);
    draw(shown, lit);
    refreshTexts(shown, lit, input.alt);
    refreshKeys();
}

void Fifths::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    if (!_visible && !_latched && _sounding.active())
    {
        stop();
    }
    _visible = false;
    strum(dt);

    if (_dirty)
    {
        _saveIn -= dt;
        if (_saveIn <= 0)
        {
            save();
        }
    }
}

void Fifths::handleKeys(const Input &input)
{
    if (keyState(input, _holdKey) == KeyState::PUSHED)
    {
        _latched = !_latched;
        // Unlatched, a chord goes on only while its key is down.
        if (!_latched && _sounding.active() && !held(keyState(input, _chordKeys[_sounding.chord.degree].key)))
        {
            stop();
        }
    }

    for (int degree = 0; degree < 7; degree++)
    {
        const KeyState state = keyState(input, _chordKeys[degree].key);
        const bool sounding = _sounding.active() && _sounding.chord.degree == degree;
        if (state == KeyState::PUSHED)
        {
            // Latched, the chord's own key stops it.
            if (_latched && sounding)
            {
                stop();
                continue;
            }
            play(degree);
            continue;
        }
        if (state == KeyState::RELEASED && !_latched && sounding)
        {
            stop();
        }
    }
}

void Fifths::handleKnobs(const Input &input)
{
    pointKey(input);

    const int chordSteps = turnSteps(_chordKnob, input, LIST_TURN);
    if (chordSteps != 0)
    {
        const int choice = std::clamp((_minor ? 5 : 0) + static_cast<int>(_extension) + chordSteps, 0, CHOICES - 1);
        _minor = choice >= 5;
        _extension = static_cast<Extension>(choice % 5);
        markDirty();
    }

    const int voicingSteps = turnSteps(_voicingKnob, input, LIST_TURN);
    if (voicingSteps != 0)
    {
        _voicing = static_cast<Voicing>(std::clamp(static_cast<int>(_voicing) + voicingSteps, 0, static_cast<int>(Voicing::OPEN)));
        markDirty();
    }

    const int octaveSteps = turnSteps(_octaveKnob, input, input.alt ? STRUM_TURN : OCTAVE_TURN);
    if (octaveSteps != 0)
    {
        if (input.alt)
        {
            _strum = std::clamp(_strum + octaveSteps * STRUM_STEP, 0, MAX_STRUM);
        }
        else
        {
            _octave = std::clamp(_octave + octaveSteps, MIN_OCTAVE, MAX_OCTAVE);
        }
        markDirty();
    }
}

// The key is where the knob points: its absolute angle, in twelve sectors
// clockwise from C at 12 o'clock.
void Fifths::pointKey(const Input &input)
{
    const int raw = input.angle[_keyKnob.encoder];
    if (raw < 0)
    {
        return;
    }
    const float angle = raw * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
    _keyKnob.angle = angle;
    float position = (TOP - angle) / SECTOR;
    position -= 12 * std::floor(position / 12);
    if (std::abs(std::remainder(position - _key, 12.0f)) < 0.5f + HYSTERESIS)
    {
        return;
    }
    const int key = static_cast<int>(std::lround(position)) % 12;
    if (key != _key)
    {
        _key = key;
        markDirty();
    }
}

// The diatonic chord on `degree` (0 = I) of the key, stacked in thirds of
// its scale (natural minor in minor). Sus chords take a major 2nd or a
// perfect 4th and a perfect 5th on every degree.
Chord Fifths::chordOf(int degree) const
{
    const int *scale = _minor ? MINOR_SCALE : MAJOR_SCALE;
    const int tonic = wrap12(7 * _key + (_minor ? 9 : 0));
    auto above = [&](int steps)
    {
        const int index = degree + steps;
        return scale[index % 7] + 12 * (index / 7) - scale[degree];
    };

    std::vector<int> intervals;
    switch (_extension)
    {
    case Extension::TRIAD:
        intervals = {0, above(2), above(4)};
        break;
    case Extension::SEVENTH:
        intervals = {0, above(2), above(4), above(6)};
        break;
    case Extension::NINTH:
        intervals = {0, above(2), above(4), above(6), above(8)};
        break;
    case Extension::SUS2:
        intervals = {0, 2, 7};
        break;
    case Extension::SUS4:
        intervals = {0, 5, 7};
        break;
    }

    const int root = 12 * (_octave + 1) + tonic + scale[degree];
    const bool flats = flatsIn(_key);
    Chord chord;
    chord.degree = degree;
    for (int interval : voiced(intervals, _voicing))
    {
        const int note = root + interval;
        if (note >= 0 && note <= 127)
        {
            chord.notes.push_back(note);
        }
    }
    chord.name = noteName(root, flats) + suffixOf(intervals);
    const bool rootInBass = chord.notes.empty() || wrap12(chord.notes.front()) == wrap12(root);
    chord.slashName = rootInBass ? chord.name : chord.name + "/" + noteName(chord.notes.front(), flats);
    return chord;
}

void Fifths::play(int degree)
{
    stop();
    _lastDegree = degree;
    _sounding.chord = chordOf(degree);
    _sounding.channel = _config.channel;
    strum(0);
}

void Fifths::stop()
{
    for (size_t i = 0; i < _sounding.sent; i++)
    {
        _host->sendNote(_host, _config.port, _sounding.channel, _sounding.chord.notes[i], 0);
    }
    _sounding = Sounding();
}

// The chord's notes go out low to high, `_strum` ms apart, all at once at 0.
void Fifths::strum(float dt)
{
    const std::vector<int> &notes = _sounding.chord.notes;
    if (_sounding.sent >= notes.size())
    {
        return;
    }
    _sounding.nextIn -= dt;
    while (_sounding.sent < notes.size() && _sounding.nextIn <= 0)
    {
        _host->sendNote(_host, _config.port, _sounding.channel, notes[_sounding.sent], _config.velocity);
        _sounding.sent++;
        _sounding.nextIn += _strum / 1000.0f;
    }
}

void Fifths::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Fifths::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void Fifths::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Fifths: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    _key = wrap12(data.value("key", _key));
    _minor = data.value("minor", _minor);
    _extension = static_cast<Extension>(std::clamp(data.value("extension", 0), 0, static_cast<int>(Extension::SUS4)));
    _voicing = static_cast<Voicing>(std::clamp(data.value("voicing", 0), 0, static_cast<int>(Voicing::OPEN)));
    _octave = std::clamp(data.value("octave", _octave), MIN_OCTAVE, MAX_OCTAVE);
    _strum = std::clamp(data.value("strum", _strum), 0, MAX_STRUM);
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Fifths::save()
{
    _dirty = false;
    const nlohmann::json data = {{"version", 1},
                                 {"key", _key},
                                 {"minor", _minor},
                                 {"extension", static_cast<int>(_extension)},
                                 {"voicing", static_cast<int>(_voicing)},
                                 {"octave", _octave},
                                 {"strum", _strum}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Fifths: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Fifths: could not save " + path + ": " + error.message()).c_str());
    }
}

void Fifths::draw(const Chord &shown, bool lit)
{
    _fill.clear();
    _lines.clear();
    _piano.clear();

    // A dark panel over the surface.
    const float x0 = PANEL_INSET, y0 = PANEL_INSET;
    const float x1 = _host->width - PANEL_INSET, y1 = _host->height - PANEL_INSET;
    rect(_fill, x0, y0, x1, y1, PANEL);
    const osg::Vec3 corners[4] = {{x0, y0, 0}, {x1, y0, 0}, {x1, y1, 0}, {x0, y1, 0}};
    for (int i = 0; i < 4; i++)
    {
        _lines.add(corners[i], PANEL_EDGE);
        _lines.add(corners[(i + 1) % 4], PANEL_EDGE);
    }

    // The wheel: the key's seven chords shaded, its tonic in blue, the chord
    // shown in its function's colour.
    const osg::Vec3 wheel = centerOf(_keyKnob);
    auto cell = [&](int degree, const osg::Vec4 &color)
    {
        const Cell at = MAJOR_CELLS[_minor ? (degree + 5) % 7 : degree];
        const float middle = sectorAngle(_key + at.offset);
        const float r0 = at.outer ? WHEEL_MID : WHEEL_INNER;
        const float r1 = at.outer ? WHEEL_OUTER : WHEEL_MID;
        band(_fill, wheel, r0, r1, middle + SECTOR / 2, middle - SECTOR / 2, color);
    };
    for (int degree = 0; degree < 7; degree++)
    {
        cell(degree, faded(WHITE, 0.09f));
    }
    cell(0, faded(TONIC, 0.25f));
    cell(shown.degree, faded(colorOf(FUNCTIONS[shown.degree]), lit ? 0.75f : 0.3f));

    for (float radius : {WHEEL_INNER, WHEEL_MID, WHEEL_OUTER})
    {
        circle(_lines, wheel, radius, faded(SOFT, 0.25f));
    }
    for (int sector = 0; sector < 12; sector++)
    {
        const float edge = sectorAngle(sector) + SECTOR / 2;
        _lines.add(around(wheel, edge, WHEEL_INNER), faded(SOFT, 0.15f));
        _lines.add(around(wheel, edge, WHEEL_OUTER), faded(SOFT, 0.15f));
    }
    // Where the knob points exactly, on the rim.
    if (!std::isnan(_keyKnob.angle))
    {
        _lines.add(around(wheel, _keyKnob.angle, WHEEL_OUTER - 5), WHITE);
        _lines.add(around(wheel, _keyKnob.angle, WHEEL_OUTER + 3), WHITE);
    }

    // Each other knob's place in its list, on its outer side.
    ticks(_lines, _chordKnob, 0, CHOICES, (_minor ? 5 : 0) + static_cast<int>(_extension), WHITE);
    ticks(_lines, _voicingKnob, PI, static_cast<int>(Voicing::OPEN) + 1, static_cast<int>(_voicing), WHITE);
    ticks(_lines, _octaveKnob, 0, MAX_OCTAVE - MIN_OCTAVE + 1, _octave - MIN_OCTAVE, WHITE);

    // The piano: two octaves from the C under the bass, three when the chord
    // needs them, the chord's keys in its colour and a mark under the bass.
    const int low = shown.notes.empty() ? 12 * (_octave + 1) : shown.notes.front();
    const int high = shown.notes.empty() ? low : shown.notes.back();
    const int first = low - wrap12(low);
    const int octaves = std::clamp(high / 12 - low / 12 + 1, 2, 3);
    const float whiteWidth = PIANO_WIDTH / (7 * octaves);
    const float blackWidth = whiteWidth * 0.6f;
    const osg::Vec3 gap = (centerOf(_keyKnob) + centerOf(_chordKnob) + centerOf(_voicingKnob) + centerOf(_octaveKnob)) / 4;
    const float left = gap.x() - PIANO_WIDTH / 2;
    const float bottom = gap.y() - PIANO_DROP;
    const float top = bottom + PIANO_HEIGHT;
    const osg::Vec4 color = colorOf(FUNCTIONS[shown.degree]);
    const osg::Vec4 pressed = lit ? color : mix(color, IVORY, 0.45f);
    // White key index within the octave, -1 for a black key.
    const int WHITE_INDEX[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};

    auto inChord = [&](int note)
    { return std::find(shown.notes.begin(), shown.notes.end(), note) != shown.notes.end(); };
    auto keyLeft = [&](int note)
    {
        const int octave = (note - first) / 12;
        const int pc = wrap12(note);
        if (WHITE_INDEX[pc] >= 0)
        {
            return left + (octave * 7 + WHITE_INDEX[pc]) * whiteWidth;
        }
        return left + (octave * 7 + WHITE_INDEX[pc - 1] + 1) * whiteWidth - blackWidth / 2;
    };
    const int last = first + 12 * octaves;
    for (int note = first; note < last; note++)
    {
        if (WHITE_INDEX[wrap12(note)] < 0)
        {
            continue;
        }
        const float x = keyLeft(note);
        rect(_piano, x + 0.5f, bottom, x + whiteWidth - 0.5f, top, inChord(note) ? pressed : IVORY);
    }
    for (int note = first; note < last; note++)
    {
        if (WHITE_INDEX[wrap12(note)] >= 0)
        {
            continue;
        }
        const float x = keyLeft(note);
        rect(_piano, x, bottom + PIANO_HEIGHT * 0.4f, x + blackWidth, top, inChord(note) ? pressed : EBONY);
    }
    if (!shown.notes.empty() && low < last)
    {
        const float x = keyLeft(low);
        const float width = WHITE_INDEX[wrap12(low)] >= 0 ? whiteWidth : blackWidth;
        rect(_piano, x + 1, bottom - 5, x + width - 1, bottom - 2, pressed);
    }

    _fill.commit();
    _lines.commit();
    _piano.commit();
}

void Fifths::refreshTexts(const Chord &shown, bool lit, bool alt)
{
    // The wheel's labels: the key's seven chords brighter, its tonic white.
    auto inKey = [&](bool outer, int sector)
    {
        for (const Cell &cell : MAJOR_CELLS)
        {
            if (cell.outer == outer && wrap12(_key + cell.offset) == sector)
            {
                return true;
            }
        }
        return false;
    };
    for (int sector = 0; sector < 12; sector++)
    {
        const bool majorTonic = !_minor && sector == _key;
        const bool minorTonic = _minor && sector == _key;
        _majorLabels[sector]->setColor(majorTonic ? WHITE : inKey(true, sector) ? SOFT : DIM);
        _minorLabels[sector]->setColor(minorTonic ? WHITE : inKey(false, sector) ? SOFT : DIM);
    }

    const std::string tonic = _minor ? minorKeyName(_key) : majorKeyName(_key);
    setText(_title, _shownTitle, tonic + (_minor ? " MINOR" : " MAJOR"));

    if (shown.slashName != _shownName)
    {
        // Long names shrink to stay clear of the wheel.
        const float size = std::min(NAME_SIZE, NAME_WIDTH / (0.72f * std::max<size_t>(1, shown.slashName.size())));
        _name->setCharacterSize(size);
    }
    setText(_name, _shownName, shown.slashName);
    _name->setColor(lit ? TEXT : SOFT);

    std::string notes;
    for (int note : shown.notes)
    {
        notes += (notes.empty() ? "" : "  ") + noteName(note, flatsIn(_key));
    }
    setText(_notes, _shownNotes, notes);
    _notes->setColor(lit ? colorOf(FUNCTIONS[shown.degree]) : DIM);

    setText(_chordLabel, _shownChord, std::string(_minor ? "MINOR " : "MAJOR ") + EXTENSION_NAMES[static_cast<int>(_extension)]);
    setText(_voicingLabel, _shownVoicing, VOICING_NAMES[static_cast<int>(_voicing)]);
    const std::string strum = "STRUM " + std::to_string(_strum) + " MS";
    std::string octave = "OCTAVE " + std::to_string(_octave);
    if (alt)
    {
        octave = strum;
    }
    else if (_strum > 0)
    {
        octave += "  " + strum;
    }
    setText(_octaveLabel, _shownOctave, octave);
}

void Fifths::setText(osgText::Text *text, std::string &shown, const std::string &value)
{
    if (value == shown)
    {
        return;
    }
    shown = value;
    text->setText(value, osgText::String::ENCODING_UTF8);
}

void Fifths::refreshKeys()
{
    for (int degree = 0; degree < 7; degree++)
    {
        ChordKey &chordKey = _chordKeys[degree];
        if (chordKey.key < 0)
        {
            continue;
        }
        const std::string label = chordOf(degree).name;
        if (label != chordKey.shownLabel)
        {
            chordKey.shownLabel = label;
            _host->setLabel(_host, chordKey.key, label.c_str());
        }
        const osg::Vec4 color = colorOf(FUNCTIONS[degree]);
        const bool sounding = _sounding.active() && _sounding.chord.degree == degree;
        setKeyColor(chordKey.key, rgb(sounding ? mix(color, WHITE, 0.35f) : mix(color, BLACK, 0.5f)), chordKey.shownColor);
    }
    if (_holdKey >= 0)
    {
        setKeyColor(_holdKey, rgb(_latched ? GREEN : IDLE_KEY), _shownHoldColor);
    }
}

// Only on a change: a key's color is also its LED.
void Fifths::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}
