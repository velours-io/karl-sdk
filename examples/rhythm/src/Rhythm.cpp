#include "Rhythm.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace rhythm;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;

    // The knob covers 48 px. The ring sits just outside it, and a note is
    // on time when it touches the ring's top.
    constexpr float KNOB_RADIUS = 48.0f;
    constexpr float RING_RADIUS = 62.0f;
    constexpr float RING_WIDTH = 2.5f;
    constexpr float BURST_GROWTH = 26.0f;
    constexpr float LANE_HALF = 30.0f;
    constexpr float NOTE_HALF = 18.0f;
    constexpr float NOTE_RADIUS = 7.0f;
    constexpr float GLOW_RADIUS = 13.0f;
    constexpr float JUDGEMENT_RISE = 30.0f;
    constexpr float JUDGEMENT_SECONDS = 0.6f;
    constexpr float CAPTION_SIZE = 11.0f;
    constexpr float VALUE_SIZE = 17.0f;
    constexpr float BIG_SIZE = 30.0f;
    constexpr float JUDGEMENT_SIZE = 14.0f;
    constexpr int RING_SEGMENTS = 64;
    constexpr int CAP_SEGMENTS = 8;

    constexpr float PERFECT_MS = 40.0f;
    constexpr float GOOD_MS = 90.0f;
    // A flick this close to a note, but outside GOOD, misses it. Further
    // away, it hits nothing.
    constexpr float MISS_MS = 150.0f;

    // A flick: this much turn, either way, within the window. It re-arms
    // once the turn within the window falls back under REARM_TURN.
    constexpr float FLICK_WINDOW = 0.06f;
    constexpr float FLICK_TURN = 0.3f;
    constexpr float REARM_TURN = 0.08f;
    // A flick this big plays at full velocity.
    constexpr float FLICK_FULL = 1.2f;
    constexpr int SOFTEST = 60;
    constexpr int KEY_VELOCITY = 100;
    constexpr float GATE_SECONDS = 0.1f;

    // Knob travel per BPM, with ALT.
    constexpr float BPM_STEP = 0.12f;

    constexpr int ROUND_BARS = 16;
    constexpr int BARS_PER_LEVEL = 4;
    constexpr int LEVELS = 4;
    constexpr double BEATS_PER_BAR = 4.0;
    constexpr int STEPS_PER_BAR = 16;
    // Extra lead before the first bar, on top of the fall time, in beats.
    constexpr double LEAD_BEATS = 0.5;

    constexpr float CLOCK_TIMEOUT = 0.5f;
    constexpr float SAVE_DELAY = 1.0f;

    constexpr int PERFECT_POINTS = 300;
    constexpr int GOOD_POINTS = 100;
    // The combo multiplies the points: one more every 10, up to 5.
    constexpr int COMBO_STEP = 10;
    constexpr int MAX_MULTIPLIER = 5;

    struct Speed
    {
        const char *name;
        // From the top of the display to the ring.
        float seconds;
    };

    const Speed SPEEDS[] = {
        {"SLOW", 2.2f},
        {"NORMAL", 1.5f},
        {"FAST", 1.0f},
    };
    constexpr int SPEED_COUNT = sizeof(SPEEDS) / sizeof(SPEEDS[0]);

    // One string per lane (kick, snare, closed hat, open hat, tom, crash by
    // default), 16 steps a bar, '|' between bars. A digit is a note, and the
    // level from which it plays: the round fills in every 4 bars.
    struct Pattern
    {
        const char *id;
        const char *name;
        const char *lanes[LANES];
    };

    const Pattern PATTERNS[] = {
        {"rock",
         "ROCK",
         {"1.......1.3.....|1.....4.1.2.....",
          "....1.......1...|....1.......1..4",
          "2.3.2.3.2.3.2.3.|2.3.2.3.2.3.2...",
          "................|..............3.",
          "................|................",
          "2...............|................"}},
        {"funk",
         "FUNK",
         {"1..3..2...1..3..|1..3......1.4.2.",
          "....1..4.4..1...|....1..4.4..1..3",
          "2.3.2.3.2.3.2.3.|2.3.2...2.3.2.3.",
          "................|......3.........",
          "................|................",
          "3...............|................"}},
        {"half-time",
         "HALF TIME",
         {"1.........3.....|1.....3...2.....",
          "........1.......|........1.....4.",
          "2.3.2.3.2.3.2.3.|2.3.2.3.2.3.2...",
          "................|..............3.",
          "................|............4...",
          "2...............|................"}},
        {"breakbeat",
         "BREAKBEAT",
         {"1.1.......3.....|..1.......1.4...",
          "....1..4.4..1..4|.4..1..4.4....1.",
          "2.3.2.3.2.3.2...|2.3.2.3.2.3.2.3.",
          "..............4.|................",
          "................|................",
          "3...............|................"}},
        {"four-floor",
         "FOUR FLOOR",
         {"1...1...1...1...|1...1...1...1...",
          "....2.......2...|....2.......2...",
          "...4...4...4...4|...4...4...4...4",
          "..3...3...3...3.|..3...3...3...3.",
          "................|................",
          "2...............|................"}},
        {"fills",
         "FILLS",
         {"1.......1.3.....|1.......1.......|1.......1.3.....|1...............",
          "....1.......1...|....1.......23..|....1.......1...|....1323....1.2.",
          "2.3.2.3.2.3.2.3.|2.3.2.3.2.3.....|2.3.2.3.2.3.2.3.|2.3.............",
          "................|................|................|................",
          "................|..............23|................|........1323.3.1",
          "1...............|................|3...............|................"}},
    };
    constexpr int PATTERN_COUNT = sizeof(PATTERNS) / sizeof(PATTERNS[0]);

    struct Step
    {
        int lane;
        // From the pattern's start, in 16ths.
        int step;
        int level;
    };

    std::vector<Step> stepsOf(const Pattern &pattern, int &bars)
    {
        std::vector<Step> steps;
        int length = 0;
        for (int lane = 0; lane < LANES; lane++)
        {
            int step = 0;
            for (const char *c = pattern.lanes[lane]; *c; c++)
            {
                if (*c == '|')
                {
                    continue;
                }
                if (*c >= '1' && *c <= '9')
                {
                    steps.push_back({lane, step, *c - '0'});
                }
                step++;
            }
            length = std::max(length, step);
        }
        bars = std::max(1, length / STEPS_PER_BAR);
        return steps;
    }

    const float LANE_HUES[LANES] = {0.0f, 0.12f, 0.5f, 0.6f, 0.78f, 0.33f};

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 CAPTION(0.55f, 0.56f, 0.6f, 1.0f);
    const osg::Vec4 MISSED(0.45f, 0.46f, 0.5f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 RED(0.95f, 0.35f, 0.35f, 1.0f);
    const osg::Vec4 GOLD(1.0f, 0.86f, 0.35f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);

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

    osg::Vec4 dimmed(const osg::Vec4 &color, float factor)
    {
        return {color.r() * factor, color.g() * factor, color.b() * factor, color.a()};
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

    osg::Vec3 around(const osg::Vec3 &center, float angle, float radius)
    {
        return center + osg::Vec3(std::cos(angle), std::sin(angle), 0) * radius;
    }

    // The internal clock: seconds since the first plugin of this library
    // asked, running whether a round plays or not.
    double sharedSeconds()
    {
        static const auto start = std::chrono::steady_clock::now();
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    std::string syncName(Sync sync)
    {
        return sync == Sync::MIDI ? "midi" : sync == Sync::LIVE ? "live" : "internal";
    }

    // The General MIDI drum name of a note, for the lane keys.
    std::string drumName(int note)
    {
        switch (note)
        {
        case 35:
        case 36:
            return "KICK";
        case 37:
            return "STICK";
        case 38:
        case 40:
            return "SNARE";
        case 39:
            return "CLAP";
        case 42:
            return "HAT";
        case 44:
            return "PEDAL";
        case 46:
            return "OPEN HAT";
        case 41:
        case 43:
        case 45:
        case 47:
        case 48:
        case 50:
            return "TOM";
        case 49:
        case 57:
            return "CRASH";
        case 51:
        case 59:
            return "RIDE";
        case 53:
            return "BELL";
        case 54:
            return "TAMB";
        case 56:
            return "COWBELL";
        default:
            return "NOTE " + std::to_string(note);
        }
    }

    std::string percent(float value)
    {
        char text[16];
        std::snprintf(text, sizeof(text), "%.1f%%", value);
        return text;
    }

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

Rhythm::Rhythm(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _sync(config.sync), _bpm(config.bpm),
      _advancedAt(std::chrono::steady_clock::now())
{
    _knobs.fill(NAN);
    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    // The lanes are the knob columns, the bottom row the targets.
    for (int col = 0; col < LANES; col++)
    {
        Lane &lane = _lanes[col];
        lane.encoder = host->encoderIndex(host, 3, col);
        if (lane.encoder < 0 || !host->encoderCenter(host, lane.encoder, &lane.x, &lane.y))
        {
            host->log(host, "Rhythm needs the whole page: a knob is missing from the bottom row.");
            return;
        }
        for (int row = 0; row < 3; row++)
        {
            float x = 0, y = 0;
            const int encoder = host->encoderIndex(host, row, col);
            if (encoder < 0 || !host->encoderCenter(host, encoder, &x, &y))
            {
                host->log(host, "Rhythm needs the whole page: a knob is missing.");
                return;
            }
            lane.knobsAbove.push_back(y);
        }
        lane.color = hsv(LANE_HUES[col], 0.7f, 1.0f);
    }
    _targetY = _lanes[0].y + RING_RADIUS;
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        host->claimEncoder(host, encoder);
    }
    _ready = true;
    load();
    _beatOffset = _beats - sharedSeconds() * _bpm / 60.0;

    // "keys": {"start": [...], ...}, as the configurator places them; the
    // top row from the left otherwise. The bottom row is the page links'.
    _start.key = claimed(host, _start.role, _start.fallbackSlot, 2);
    _patternKey.key = claimed(host, _patternKey.role, _patternKey.fallbackSlot, 1);
    _speedKey.key = claimed(host, _speedKey.role, _speedKey.fallbackSlot, 1);
    _reset.key = claimed(host, _reset.role, _reset.fallbackSlot, 1);
    for (int i = 0; i < LANES; i++)
    {
        const std::string role = "lane" + std::to_string(i + 1);
        _lanes[i].key = claimed(host, role.c_str(), 6 + i, 1);
        if (_lanes[i].key >= 0)
        {
            host->setLabel(host, _lanes[i].key, drumName(_config.notes[i]).c_str());
        }
    }

    host->subscribe(host, karl::sdk::LIVE_TRANSPORT);
    host->publish(host, karl::sdk::LIVE_TRANSPORT_GET, "{}");

    host->showEncoderBackground(host, false);
    auto geode = new osg::Geode;
    _back.create(GL_TRIANGLES);
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(1.5f));
    _bodies.create(GL_TRIANGLES);
    geode->addDrawable(_back.geometry);
    geode->addDrawable(_lines.geometry);
    geode->addDrawable(_bodies.geometry);
    _scene->addChild(geode);

    buildTexts();
    draw();
    refreshTexts();
}

Rhythm::~Rhythm()
{
    noteOffAll();
    if (_dirty)
    {
        save();
    }
}

// The free spots are the gaps between four knobs: two bands of five, between
// the top three rows, clear of the falling notes. A copper trace runs down
// the middle of every gap, so the texts must cross it: they are bold and
// short, and read through a hairline.
void Rhythm::buildTexts()
{
    const float bands[2] = {(_lanes[0].knobsAbove[0] + _lanes[0].knobsAbove[1]) / 2,
                            (_lanes[0].knobsAbove[1] + _lanes[0].knobsAbove[2]) / 2};
    for (int band = 0; band < 2; band++)
    {
        for (int gap = 0; gap < LANES - 1; gap++)
        {
            Slot &slot = _slots[band * (LANES - 1) + gap];
            const float x = (_lanes[gap].x + _lanes[gap + 1].x) / 2;
            slot.caption = _host->makeText(_host, "", CAPTION_SIZE, karl::sdk::Font::BOLD);
            slot.caption->setAlignment(osgText::Text::CENTER_CENTER);
            slot.caption->setColor(CAPTION);
            slot.caption->setPosition(osg::Vec3(x, bands[band] + 16, 0));
            _scene->addChild(slot.caption);
            slot.value = _host->makeText(_host, "", VALUE_SIZE, karl::sdk::Font::BOLD);
            slot.value->setAlignment(osgText::Text::CENTER_CENTER);
            slot.value->setColor(TEXT);
            slot.value->setPosition(osg::Vec3(x, bands[band] - 6, 0));
            _scene->addChild(slot.value);
        }
    }
    for (Lane &lane : _lanes)
    {
        lane.judgement = _host->makeText(_host, "", JUDGEMENT_SIZE, karl::sdk::Font::BOLD);
        lane.judgement->setAlignment(osgText::Text::CENTER_CENTER);
        _scene->addChild(lane.judgement);
    }
}

void Rhythm::frame(const Input &input, float dt)
{
    if (!_ready)
    {
        return;
    }
    _now += dt;
    _alt = input.alt;
    handleKeys(input);
    handleKnobs(input);
    draw();
    refreshTexts();
    refreshKeys();
}

void Rhythm::handleKeys(const Input &input)
{
    auto pushed = [&](int key)
    { return keyState(input, key) == KeyState::PUSHED; };

    if (pushed(_start.key))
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
    if (pushed(_patternKey.key))
    {
        _pattern = (_pattern + (input.alt ? PATTERN_COUNT - 1 : 1)) % PATTERN_COUNT;
        // A round in play starts over with the new pattern.
        if (_phase == Phase::PLAYING)
        {
            _phase = Phase::WAITING;
        }
        markDirty();
    }
    if (pushed(_speedKey.key))
    {
        _speed = (_speed + (input.alt ? SPEED_COUNT - 1 : 1)) % SPEED_COUNT;
        markDirty();
    }
    if (pushed(_reset.key))
    {
        if (input.alt)
        {
            _best.erase(PATTERNS[_pattern].id);
            markDirty();
        }
        else if (_phase == Phase::PLAYING)
        {
            _phase = Phase::WAITING;
        }
        else if (_phase == Phase::RESULTS)
        {
            _phase = Phase::IDLE;
        }
    }
    for (int i = 0; i < LANES; i++)
    {
        if (!input.alt && pushed(_lanes[i].key))
        {
            hit(i, KEY_VELOCITY);
        }
    }
}

void Rhythm::handleKnobs(const Input &input)
{
    std::array<float, karl::sdk::ENCODERS> turned{};
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        const int angle = input.angle[encoder];
        if (angle < 0)
        {
            continue;
        }
        const float knob = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (!std::isnan(_knobs[encoder]))
        {
            turned[encoder] = std::remainder(knob - _knobs[encoder], TWO_PI);
        }
        _knobs[encoder] = knob;
    }

    if (input.alt)
    {
        // ALT + any knob: the tempo, clockwise up. Gathered, so jitter
        // cancels out.
        for (float turn : turned)
        {
            _gathered -= turn;
        }
        const int steps = static_cast<int>(_gathered / BPM_STEP);
        if (steps != 0)
        {
            _gathered -= steps * BPM_STEP;
            if (_sync == Sync::INTERNAL)
            {
                const double beats = beatsNow();
                _bpm = std::clamp(_bpm + steps, 20.0f, 300.0f);
                _beatOffset = beats - sharedSeconds() * _bpm / 60.0;
                markDirty();
            }
        }
        for (Lane &lane : _lanes)
        {
            lane.recent.clear();
            lane.armed = true;
        }
        return;
    }
    _gathered = 0;

    // A flick: the turn within the last FLICK_WINDOW, either way. The sum
    // keeps jitter from adding up.
    for (int i = 0; i < LANES; i++)
    {
        Lane &lane = _lanes[i];
        lane.recent.emplace_back(_now, turned[lane.encoder]);
        lane.recent.erase(std::remove_if(lane.recent.begin(), lane.recent.end(),
                                         [&](const std::pair<float, float> &sample)
                                         { return _now - sample.first > FLICK_WINDOW; }),
                          lane.recent.end());
        float sum = 0;
        for (const auto &sample : lane.recent)
        {
            sum += sample.second;
        }
        const float size = std::abs(sum);
        if (lane.armed && size >= FLICK_TURN)
        {
            lane.armed = false;
            const float strength = (size - FLICK_TURN) / (FLICK_FULL - FLICK_TURN);
            hit(i, std::clamp(SOFTEST + static_cast<int>(strength * (127 - SOFTEST)), 1, 127));
        }
        else if (!lane.armed && size < REARM_TURN)
        {
            lane.armed = true;
        }
    }
}

// Outside a round, every hit plays. In a round, only notes hit in time do.
void Rhythm::hit(int index, int velocity)
{
    Lane &lane = _lanes[index];
    if (_phase != Phase::PLAYING)
    {
        playDrum(lane, velocity);
        lane.flash = 1;
        return;
    }
    const double now = beatsNow();
    const float secondsPerBeat = 60.0f / std::max(20.0f, tempo());
    Note *closest = nullptr;
    float closestMs = MISS_MS;
    for (Note &note : _notes)
    {
        if (note.lane != index || note.judged != Judgement::NONE)
        {
            continue;
        }
        const float offsetMs = static_cast<float>(now - note.beat) * secondsPerBeat * 1000.0f;
        if (std::abs(offsetMs) < std::abs(closestMs))
        {
            closest = &note;
            closestMs = offsetMs;
        }
    }
    if (!closest)
    {
        lane.stray = 1;
        return;
    }
    const float distance = std::abs(closestMs);
    const Judgement judgement = distance <= PERFECT_MS ? Judgement::PERFECT
                                : distance <= GOOD_MS  ? Judgement::GOOD
                                                       : Judgement::MISS;
    judge(*closest, judgement, closestMs);
    if (judgement == Judgement::MISS)
    {
        return;
    }
    playDrum(lane, velocity);
    lane.flash = 1;
    lane.burst = 1;
}

void Rhythm::judge(Note &note, Judgement judgement, float offsetMs)
{
    note.judged = judgement;
    Lane &lane = _lanes[note.lane];
    lane.judgementAge = 0;
    switch (judgement)
    {
    case Judgement::PERFECT:
    case Judgement::GOOD:
    {
        const bool perfect = judgement == Judgement::PERFECT;
        (perfect ? _perfect : _good)++;
        _combo++;
        _maxCombo = std::max(_maxCombo, _combo);
        const int multiplier = std::min(1 + _combo / COMBO_STEP, MAX_MULTIPLIER);
        _score += (perfect ? PERFECT_POINTS : GOOD_POINTS) * multiplier;
        _offsetSum += offsetMs;
        lane.shownJudgement = perfect ? "PERFECT" : "GOOD";
        lane.judgement->setColor(perfect ? GOLD : lane.color);
        break;
    }
    default:
        _miss++;
        _combo = 0;
        lane.shownJudgement = "MISS";
        lane.judgement->setColor(RED);
        break;
    }
    lane.judgement->setText(lane.shownJudgement, osgText::String::ENCODING_UTF8);
}

void Rhythm::pressStart()
{
    if (_phase == Phase::PLAYING || _phase == Phase::WAITING)
    {
        stopRound();
        if (_sync == Sync::LIVE && _livePlaying)
        {
            _host->publish(_host, karl::sdk::LIVE_TRANSPORT_SET, "{\"playing\": false}");
        }
        return;
    }
    // The round begins once the clock runs: at once with the internal one.
    _phase = Phase::WAITING;
    if (_sync == Sync::LIVE && !_livePlaying)
    {
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_SET, "{\"playing\": true}");
    }
}

void Rhythm::cycleSync()
{
    stopRound();
    noteOffAll();
    const double beats = beatsNow();
    _sync = _sync == Sync::INTERNAL ? Sync::MIDI : _sync == Sync::MIDI ? Sync::LIVE : Sync::INTERNAL;
    if (_sync == Sync::INTERNAL)
    {
        _beatOffset = beats - sharedSeconds() * _bpm / 60.0;
    }
    if (_sync == Sync::LIVE)
    {
        _host->publish(_host, karl::sdk::LIVE_TRANSPORT_GET, "{}");
    }
    markDirty();
}

// The round's first bar is the first one far enough ahead for its notes to
// fall in from the top.
void Rhythm::beginRound()
{
    const double now = beatsNow();
    const double fallBeats = fallSeconds() * std::max(20.0f, tempo()) / 60.0;
    _roundStart = std::ceil((now + fallBeats + LEAD_BEATS) / BEATS_PER_BAR) * BEATS_PER_BAR;

    int bars = 1;
    const std::vector<Step> steps = stepsOf(PATTERNS[_pattern], bars);
    _notes.clear();
    for (int bar = 0; bar < ROUND_BARS; bar++)
    {
        const int level = std::min(1 + bar / BARS_PER_LEVEL, LEVELS);
        const int patternBar = bar % bars;
        for (const Step &step : steps)
        {
            if (step.step / STEPS_PER_BAR != patternBar || step.level > level)
            {
                continue;
            }
            const double beat = _roundStart + bar * BEATS_PER_BAR +
                                (step.step % STEPS_PER_BAR) * BEATS_PER_BAR / STEPS_PER_BAR;
            _notes.push_back({step.lane, beat});
        }
    }
    std::sort(_notes.begin(), _notes.end(), [](const Note &a, const Note &b)
              { return a.beat < b.beat; });

    _score = _combo = _maxCombo = _perfect = _good = _miss = 0;
    _offsetSum = 0;
    _newBest = false;
    _phase = Phase::PLAYING;
}

void Rhythm::finishRound()
{
    _phase = Phase::RESULTS;
    Best &best = _best[PATTERNS[_pattern].id];
    if (_score > best.score)
    {
        best = {_score, accuracy(), _maxCombo};
        _newBest = true;
        markDirty();
    }
}

void Rhythm::stopRound()
{
    _phase = Phase::IDLE;
    _notes.clear();
}

bool Rhythm::clockRunning() const
{
    switch (_sync)
    {
    case Sync::INTERNAL:
        return true;
    case Sync::MIDI:
        return _clockRunning;
    case Sync::LIVE:
        return _livePlaying;
    }
    return false;
}

float Rhythm::tempo() const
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

float Rhythm::fallSeconds() const
{
    return SPEEDS[_speed].seconds;
}

double Rhythm::beatsNow() const
{
    if (_sync == Sync::INTERNAL)
    {
        return sharedSeconds() * _bpm / 60.0 + _beatOffset;
    }
    if (!clockRunning())
    {
        return _beats;
    }
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - _advancedAt).count();
    const double beats = _beats + elapsed * tempo() / 60.0;
    // Up to, never past, the next MIDI tick.
    return _sync == Sync::MIDI ? std::min(beats, _tickBeats + 0.999 / 24.0) : beats;
}

void Rhythm::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    for (Lane &lane : _lanes)
    {
        lane.flash = std::max(0.0f, lane.flash - dt * 4.0f);
        lane.burst = std::max(0.0f, lane.burst - dt * 3.0f);
        lane.stray = std::max(0.0f, lane.stray - dt * 4.0f);
        lane.judgementAge = std::min(1.0f, lane.judgementAge + dt / JUDGEMENT_SECONDS);
        if (lane.sounding >= 0)
        {
            lane.gateLeft -= dt;
            if (lane.gateLeft <= 0)
            {
                noteOff(lane);
            }
        }
    }
    for (Note &note : _notes)
    {
        if (note.judged == Judgement::MISS)
        {
            note.fade = std::max(0.0f, note.fade - dt * 2.5f);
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
    if (_phase == Phase::WAITING && clockRunning())
    {
        beginRound();
    }
    if (_phase == Phase::PLAYING && !clockRunning())
    {
        stopRound();
    }
    if (_phase != Phase::PLAYING)
    {
        return;
    }
    judgeLate();
    const bool allJudged = std::none_of(_notes.begin(), _notes.end(), [](const Note &note)
                                        { return note.judged == Judgement::NONE; });
    if (allJudged && _beats >= _roundStart + ROUND_BARS * BEATS_PER_BAR)
    {
        finishRound();
    }
}

void Rhythm::advance(float dt)
{
    const double before = _beats;
    switch (_sync)
    {
    case Sync::INTERNAL:
        _beats = sharedSeconds() * _bpm / 60.0 + _beatOffset;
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
        _beats = _tickBeats + std::min(_sinceClockTick / _clockTickSeconds, 0.999f) / 24.0;
        break;
    }
    _advancedAt = std::chrono::steady_clock::now();
    if (std::floor(_beats) > std::floor(before))
    {
        _beatFlash = 1.0f;
    }
}

// A note not hit by the end of the GOOD window is missed.
void Rhythm::judgeLate()
{
    const double now = beatsNow();
    const float secondsPerBeat = 60.0f / std::max(20.0f, tempo());
    for (Note &note : _notes)
    {
        if (note.judged != Judgement::NONE)
        {
            continue;
        }
        const float lateMs = static_cast<float>(now - note.beat) * secondsPerBeat * 1000.0f;
        if (lateMs < GOOD_MS)
        {
            break;
        }
        judge(note, Judgement::MISS, lateMs);
    }
}

void Rhythm::playDrum(Lane &lane, int velocity)
{
    noteOff(lane);
    lane.sounding = _config.notes[&lane - _lanes.data()];
    lane.gateLeft = GATE_SECONDS;
    _host->sendNote(_host, _config.port, _config.channel, lane.sounding, velocity);
}

void Rhythm::noteOff(Lane &lane)
{
    if (lane.sounding < 0)
    {
        return;
    }
    _host->sendNote(_host, _config.port, _config.channel, lane.sounding, 0);
    lane.sounding = -1;
}

void Rhythm::noteOffAll()
{
    for (Lane &lane : _lanes)
    {
        noteOff(lane);
    }
}

void Rhythm::clock(int tick)
{
    if (!_ready || _sync != Sync::MIDI)
    {
        return;
    }
    if (tick == 0)
    {
        // Start: the downbeat is the first tick that follows. A round in
        // play is laid out again from there.
        _clockRunning = true;
        _lastClockTick = 0;
        _sinceClockTick = 0;
        _tickBeats = -1.0 / 24.0;
        _beats = _tickBeats;
        if (_phase == Phase::PLAYING)
        {
            _phase = Phase::WAITING;
        }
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
        // A Continue, or a clock already running.
        _clockRunning = true;
    }
    _beats = _tickBeats;
    _advancedAt = std::chrono::steady_clock::now();
    _lastClockTick = tick;
    _sinceClockTick = 0;
}

void Rhythm::event(const std::string &name, const std::string &json)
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
    if (_sync != Sync::LIVE || !started)
    {
        return;
    }
    // In phase with Live's bars, from its song position.
    _beats = data.value("beats", 0.0);
    _advancedAt = std::chrono::steady_clock::now();
    if (_phase == Phase::PLAYING)
    {
        _phase = Phase::WAITING;
    }
}

float Rhythm::accuracy() const
{
    const int judged = _perfect + _good + _miss;
    return judged == 0 ? 0.0f : 100.0f * (_perfect + 0.5f * _good) / judged;
}

void Rhythm::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Rhythm::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void Rhythm::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Rhythm: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    const std::string sync = data.value("sync", std::string());
    if (sync == "internal" || sync == "midi" || sync == "live")
    {
        _sync = sync == "midi" ? Sync::MIDI : sync == "live" ? Sync::LIVE : Sync::INTERNAL;
    }
    _bpm = std::clamp(data.value("bpm", _bpm), 20.0f, 300.0f);
    _speed = std::clamp(data.value("speed", _speed), 0, SPEED_COUNT - 1);
    const std::string pattern = data.value("pattern", std::string());
    for (int i = 0; i < PATTERN_COUNT; i++)
    {
        if (pattern == PATTERNS[i].id)
        {
            _pattern = i;
        }
    }
    if (data.contains("best") && data["best"].is_object())
    {
        for (const auto &[id, saved] : data["best"].items())
        {
            if (!saved.is_object())
            {
                continue;
            }
            _best[id] = {saved.value("score", 0), saved.value("accuracy", 0.0f), saved.value("maxCombo", 0)};
        }
    }
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Rhythm::save()
{
    _dirty = false;
    nlohmann::json best = nlohmann::json::object();
    for (const auto &[id, result] : _best)
    {
        best[id] = {{"score", result.score}, {"accuracy", result.accuracy}, {"maxCombo", result.maxCombo}};
    }
    const nlohmann::json data = {{"version", 1},
                                 {"sync", syncName(_sync)},
                                 {"bpm", _bpm},
                                 {"speed", _speed},
                                 {"pattern", PATTERNS[_pattern].id},
                                 {"best", best}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Rhythm: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Rhythm: could not save " + path + ": " + error.message()).c_str());
    }
}

void Rhythm::draw()
{
    _back.clear();
    _lines.clear();
    _bodies.clear();

    const float top = _host->height;
    const double now = beatsNow();
    const float secondsPerBeat = 60.0f / std::max(20.0f, tempo());
    const float travel = top + NOTE_RADIUS - _targetY;
    auto yOf = [&](double beat)
    { return _targetY + static_cast<float>(beat - now) * secondsPerBeat / fallSeconds() * travel; };

    auto quad = [](Mesh &mesh, const osg::Vec3 &a, const osg::Vec3 &b, const osg::Vec3 &c, const osg::Vec3 &d,
                   const osg::Vec4 &low, const osg::Vec4 &high)
    {
        mesh.add(a, low);
        mesh.add(b, low);
        mesh.add(c, high);
        mesh.add(a, low);
        mesh.add(c, high);
        mesh.add(d, high);
    };
    auto ring = [&](const osg::Vec3 &center, float radius, float width, const osg::Vec4 &color)
    {
        for (int s = 0; s < RING_SEGMENTS; s++)
        {
            const float a0 = TWO_PI * s / RING_SEGMENTS, a1 = TWO_PI * (s + 1) / RING_SEGMENTS;
            quad(_bodies, around(center, a0, radius - width), around(center, a1, radius - width),
                 around(center, a1, radius + width), around(center, a0, radius + width), color, color);
        }
    };
    // A lying capsule: a bar with round ends.
    auto capsule = [&](const osg::Vec3 &center, float half, float radius, const osg::Vec4 &color)
    {
        const osg::Vec3 left = center - osg::Vec3(half, 0, 0), right = center + osg::Vec3(half, 0, 0);
        const osg::Vec3 up(0, radius, 0);
        quad(_bodies, left - up, right - up, right + up, left + up, color, color);
        for (int s = 0; s < CAP_SEGMENTS; s++)
        {
            const float a0 = PI / 2 + PI * s / CAP_SEGMENTS, a1 = PI / 2 + PI * (s + 1) / CAP_SEGMENTS;
            _bodies.add(left, color);
            _bodies.add(around(left, a0, radius), color);
            _bodies.add(around(left, a1, radius), color);
            _bodies.add(right, color);
            _bodies.add(around(right, -a0, radius), color);
            _bodies.add(around(right, -a1, radius), color);
        }
    };

    // The lanes, brighter toward their target.
    for (const Lane &lane : _lanes)
    {
        quad(_back, osg::Vec3(lane.x - LANE_HALF, _targetY, 0), osg::Vec3(lane.x + LANE_HALF, _targetY, 0),
             osg::Vec3(lane.x + LANE_HALF, top, 0), osg::Vec3(lane.x - LANE_HALF, top, 0), faded(lane.color, 0.1f),
             faded(lane.color, 0.0f));
    }

    // The beats, falling with the notes, the bars brighter.
    if (clockRunning())
    {
        const float left = _lanes.front().x - LANE_HALF, right = _lanes.back().x + LANE_HALF;
        for (long long beat = static_cast<long long>(std::ceil(now)); yOf(static_cast<double>(beat)) <= top; beat++)
        {
            const float y = yOf(static_cast<double>(beat));
            const bool bar = ((beat % 4) + 4) % 4 == 0;
            const osg::Vec4 color = faded(WHITE, bar ? 0.2f : 0.07f);
            _lines.add(osg::Vec3(left, y, 0), color);
            _lines.add(osg::Vec3(right, y, 0), color);
        }
    }

    for (const Lane &lane : _lanes)
    {
        const osg::Vec3 center(lane.x, lane.y, 0);
        ring(center, RING_RADIUS, RING_WIDTH + lane.flash * 2.0f, mix(faded(lane.color, 0.55f), WHITE, lane.flash));
        if (lane.burst > 0)
        {
            ring(center, RING_RADIUS + BURST_GROWTH * (1 - lane.burst), 1.5f, faded(lane.color, 0.6f * lane.burst));
        }
        if (lane.stray > 0)
        {
            ring(center, RING_RADIUS + 6, 1.0f, faded(WHITE, 0.25f * lane.stray));
        }
        // Where a note sits when it is on time.
        capsule(osg::Vec3(lane.x, _targetY, 0), NOTE_HALF, NOTE_RADIUS + 2, faded(lane.color, 0.15f + 0.3f * lane.flash));
    }

    for (const Note &note : _notes)
    {
        if (note.judged == Judgement::PERFECT || note.judged == Judgement::GOOD || note.fade <= 0)
        {
            continue;
        }
        const float y = yOf(note.beat);
        if (y > top + GLOW_RADIUS || y < _targetY - RING_RADIUS * 2)
        {
            continue;
        }
        const Lane &lane = _lanes[note.lane];
        // Under a knob it hardly shows anyway: dimmed, so the eye goes to
        // the ones in the open.
        const bool covered = std::any_of(lane.knobsAbove.begin(), lane.knobsAbove.end(), [&](float knobY)
                                         { return std::abs(y - knobY) < KNOB_RADIUS + NOTE_RADIUS; });
        const float presence = (covered ? 0.35f : 1.0f) * note.fade;
        const osg::Vec4 color = note.judged == Judgement::MISS ? MISSED : lane.color;
        const osg::Vec3 at(lane.x, y, 0);
        capsule(at, NOTE_HALF + 4, GLOW_RADIUS, faded(color, 0.22f * presence));
        capsule(at, NOTE_HALF, NOTE_RADIUS, faded(mix(color, WHITE, 0.3f), presence));
    }

    _back.commit();
    _lines.commit();
    _bodies.commit();
}

void Rhythm::refreshTexts()
{
    for (Lane &lane : _lanes)
    {
        const float age = lane.judgementAge;
        lane.judgement->setPosition(osg::Vec3(lane.x, _targetY + 18 + JUDGEMENT_RISE * age, 0));
        osg::Vec4 color = lane.judgement->getColor();
        color.a() = age >= 1 ? 0.0f : 1.0f - age * age;
        lane.judgement->setColor(color);
    }

    const int bpm = static_cast<int>(std::lround(tempo()));
    std::string tempoText;
    switch (_sync)
    {
    case Sync::INTERNAL:
        tempoText = std::to_string(bpm) + " BPM";
        break;
    case Sync::MIDI:
        tempoText = _clockRunning ? "MIDI " + std::to_string(bpm) : "MIDI --";
        break;
    case Sync::LIVE:
        tempoText = _liveConnected ? "LIVE " + std::to_string(bpm) : "LIVE --";
        break;
    }

    const Pattern &pattern = PATTERNS[_pattern];
    const auto found = _best.find(pattern.id);
    const Best best = found == _best.end() ? Best{} : found->second;
    const std::string bestScore = best.score > 0 ? std::to_string(best.score) : "--";
    const std::string bestAccuracy = best.score > 0 ? percent(best.accuracy) : "--";
    const std::string bestCombo = best.score > 0 ? std::to_string(best.maxCombo) : "--";
    const bool judged = _perfect + _good + _miss > 0;

    struct Content
    {
        std::string caption, value;
        float size = VALUE_SIZE;
    };
    std::array<Content, 10> c;
    switch (_phase)
    {
    case Phase::IDLE:
    case Phase::WAITING:
        c[0] = {"PATTERN", pattern.name};
        c[1] = {"ROUND", std::to_string(ROUND_BARS) + " BARS"};
        c[2] = {"SPEED", SPEEDS[_speed].name};
        c[3] = {"BEST ACCURACY", bestAccuracy};
        c[4] = {"TEMPO", tempoText};
        c[5] = {"BEST SCORE", bestScore};
        c[9] = {"BEST COMBO", bestCombo};
        if (_phase == Phase::IDLE)
        {
            c[7] = {"", "PRESS START"};
        }
        else if (_sync == Sync::LIVE)
        {
            c[7] = {"WAITING FOR", _liveConnected ? "LIVE" : "NO LIVE"};
        }
        else
        {
            c[7] = {"WAITING FOR", "MIDI CLOCK"};
        }
        break;
    case Phase::PLAYING:
    {
        const double now = beatsNow();
        const int bar = std::clamp(static_cast<int>(std::floor((now - _roundStart) / BEATS_PER_BAR)), 0, ROUND_BARS - 1);
        c[0] = {"PATTERN", pattern.name};
        c[1] = {"LEVEL", std::to_string(std::min(1 + bar / BARS_PER_LEVEL, LEVELS)) + " / " + std::to_string(LEVELS)};
        c[2] = {"BAR", std::to_string(bar + 1) + " / " + std::to_string(ROUND_BARS)};
        c[3] = {"ACCURACY", judged ? percent(accuracy()) : "--"};
        c[4] = {"TEMPO", tempoText};
        c[5] = {"SCORE", std::to_string(_score)};
        c[6] = {"PERFECT", std::to_string(_perfect)};
        c[8] = {"GOOD", std::to_string(_good)};
        c[9] = {"MISS", std::to_string(_miss)};
        if (now < _roundStart)
        {
            // The count in, over the last bar before the first.
            const int left = static_cast<int>(std::ceil(_roundStart - now));
            c[7] = {"GET READY", left <= BEATS_PER_BAR ? std::to_string(left) : "", BIG_SIZE};
        }
        else
        {
            c[7] = {"COMBO", std::to_string(_combo), BIG_SIZE};
        }
        break;
    }
    case Phase::RESULTS:
    {
        const int hits = _perfect + _good;
        std::string timing = "--";
        if (hits > 0)
        {
            const int average = static_cast<int>(std::lround(_offsetSum / hits));
            timing = std::abs(average) < 3 ? "ON TIME"
                     : average > 0         ? std::to_string(average) + " MS LATE"
                                           : std::to_string(-average) + " MS EARLY";
        }
        c[0] = {"PATTERN", pattern.name};
        c[1] = {"SCORE", std::to_string(_score)};
        c[2] = {"MAX COMBO", std::to_string(_maxCombo)};
        c[3] = {"TIMING", timing};
        c[4] = {"BEST SCORE", bestScore};
        c[5] = {"PERFECT", std::to_string(_perfect)};
        c[6] = {"GOOD", std::to_string(_good)};
        c[7] = {_newBest ? "NEW BEST" : "ACCURACY", percent(accuracy()), BIG_SIZE * 0.8f};
        c[8] = {"MISS", std::to_string(_miss)};
        c[9] = {"BEST ACCURACY", bestAccuracy};
        break;
    }
    }
    for (size_t i = 0; i < _slots.size(); i++)
    {
        setSlot(_slots[i], c[i].caption, c[i].value, c[i].size);
    }
}

void Rhythm::setSlot(Slot &slot, const std::string &caption, const std::string &value, float size)
{
    if (caption != slot.shownCaption)
    {
        slot.shownCaption = caption;
        slot.caption->setText(caption, osgText::String::ENCODING_UTF8);
    }
    if (value != slot.shownValue)
    {
        slot.shownValue = value;
        slot.value->setText(value, osgText::String::ENCODING_UTF8);
    }
    if (size != slot.shownSize)
    {
        slot.shownSize = size;
        slot.value->setCharacterSize(size);
    }
}

void Rhythm::refreshKeys()
{
    const bool playing = _phase == Phase::PLAYING;
    const bool waiting = _phase == Phase::WAITING;
    std::string startLabel = playing ? "STOP" : waiting ? "WAITING" : "START";
    if (_sync == Sync::LIVE && !_liveConnected)
    {
        startLabel = "NO LIVE";
    }
    setKeyLabel(_start, startLabel);
    setKeyColor(_start.key, rgb(playing ? mix(GREEN, WHITE, _beatFlash) : waiting ? AMBER : IDLE_KEY),
                _start.shownColor);

    setKeyLabel(_patternKey, PATTERNS[_pattern].name);
    setKeyColor(_patternKey.key, rgb(IDLE_KEY), _patternKey.shownColor);
    setKeyLabel(_speedKey, SPEEDS[_speed].name);
    setKeyColor(_speedKey.key, rgb(IDLE_KEY), _speedKey.shownColor);
    setKeyLabel(_reset, _alt ? "CLEAR BEST" : "RESET");
    setKeyColor(_reset.key, rgb(_alt ? AMBER : IDLE_KEY), _reset.shownColor);
    for (Lane &lane : _lanes)
    {
        setKeyColor(lane.key, rgb(mix(dimmed(lane.color, 0.3f), lane.color, lane.flash)), lane.shownColor);
    }
}

void Rhythm::setKeyLabel(PressKey &press, const std::string &label)
{
    if (press.key < 0 || label == press.shownLabel)
    {
        return;
    }
    press.shownLabel = label;
    _host->setLabel(_host, press.key, label.c_str());
}

// Only on a change: a key's color is also its LED.
void Rhythm::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (key < 0 || packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}
