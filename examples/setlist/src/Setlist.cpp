#include "Setlist.h"

#include <osg/BlendFunc>
#include <osg/Geode>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace setlist;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;

    constexpr int TICKS_PER_BEAT = 24;
    constexpr int BEATS_PER_BAR = 4;
    constexpr int TICKS_PER_BAR = TICKS_PER_BEAT * BEATS_PER_BAR;
    constexpr float MIN_BPM = 20;
    constexpr float MAX_BPM = 300;
    // A longer frame than this (a stall) drops the clock time it lost rather
    // than sending a burst of ticks.
    constexpr float MAX_TICK_DT = 0.1f;

    constexpr uint8_t MIDI_CLOCK = 0xF8;
    constexpr uint8_t MIDI_START = 0xFA;
    constexpr uint8_t MIDI_STOP = 0xFC;
    constexpr uint8_t PROGRAM_CHANGE = 0xC0;

    // Knob travel per step, in radians.
    constexpr float SCROLL_STEP = 0.35f;
    constexpr float TEMPO_STEP = 0.1f;
    constexpr float SIZE_STEP = 0.3f;
    constexpr float MIN_TEXT = 20;
    constexpr float MAX_TEXT = 48;
    constexpr float TEXT_STEP = 2;
    constexpr float VALUE_SECONDS = 1.5f;

    // The knob covers 48 px; the copper runs about 51 px under each knob row.
    constexpr float KNOB_RADIUS = 48;
    constexpr float BELOW_KNOB = 56;
    constexpr float ABOVE_KNOB = 52;
    // Key labels take a bar along a claimed edge: 26 px top and bottom, 75 px
    // strips left and right.
    constexpr float EDGE_BAR = 26;
    constexpr float SIDE_STRIP = 75;
    constexpr float MARGIN = 12;

    constexpr float NAME_SIZE = 64;
    constexpr float COUNT_SIZE = 100;
    constexpr float NEXT_SIZE = 20;
    constexpr float KNOB_LABEL_SIZE = 15;
    constexpr float TEMPO_SIZE = 28;
    constexpr float STATUS_SIZE = 20;
    constexpr float LINE_PITCH = 1.2f;
    constexpr int MAX_LINES_PER_BAND = 4;

    constexpr float BEAT_WIDTH = 84;
    constexpr float BEAT_GAP = 10;
    constexpr float BEAT_HEIGHT = 14;
    constexpr float SAVE_DELAY = 1.0f;
    constexpr size_t KEY_LABEL_CHARS = 10;

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.93f, 0.93f, 0.93f, 1.0f);
    const osg::Vec4 TITLE(0.55f, 0.56f, 0.6f, 1.0f);
    const osg::Vec4 DIM(0.16f, 0.17f, 0.2f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 NEXT_HINT(0.55f, 0.40f, 0.12f, 1.0f);
    const osg::Vec4 PLAYED(0.14f, 0.14f, 0.16f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.45f, 0.45f, 0.47f, 1.0f);
    const osg::Vec4 PANEL(0.03f, 0.032f, 0.045f, 1.0f);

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

    bool pushed(const Input &input, int key)
    {
        return keyState(input, key) == KeyState::PUSHED;
    }

    std::string upper(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c)
                       { return static_cast<char>(c < 128 ? std::toupper(c) : c); });
        return text;
    }

    // The first `count` characters of UTF-8 text, never half of one.
    std::string firstChars(const std::string &text, size_t count)
    {
        size_t chars = 0;
        for (size_t i = 0; i < text.size(); i++)
        {
            const bool starts = (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80;
            if (starts && chars++ == count)
            {
                return text.substr(0, i);
            }
        }
        return text;
    }

    std::string bpmText(float bpm)
    {
        std::ostringstream text;
        text.precision(bpm == std::floor(bpm) ? 0 : 1);
        text << std::fixed << bpm;
        return text.str();
    }

    std::vector<std::string> split(const std::string &text, char separator)
    {
        std::vector<std::string> parts;
        std::string part;
        std::istringstream stream(text);
        while (std::getline(stream, part, separator))
        {
            parts.push_back(part);
        }
        return parts;
    }

    // The key's label: the whole name when it fits, else its first words
    // that do, else its first characters.
    std::string shortLabel(const std::string &name)
    {
        const std::string label = upper(name);
        const std::string first = firstChars(label, KEY_LABEL_CHARS);
        if (first.size() == label.size() || label[first.size()] == ' ')
        {
            return first;
        }
        const size_t space = first.rfind(' ');
        return space != std::string::npos && space > 0 ? first.substr(0, space) : first;
    }

    Song song(const char *name, const char *label, float bpm, int program, const char *notes)
    {
        Song song;
        song.name = name;
        song.label = label;
        song.bpm = bpm;
        song.program = program;
        song.notes = notes;
        return song;
    }
}

std::vector<Song> setlist::demoSongs()
{
    return {
        song("Opening Lights", "OPENING", 92, 0,
             "Pads alone, 8 bars, lights down\n"
             "Drums in on the fill\n"
             "Verse soft, keep the hats closed\n"
             "Chorus: open the filter slowly\n"
             "Hold the last chord, count 4 for the drop\n"
             "End on the stab, blackout"),
        song("Glass Harbour", "HARBOUR", 118, 1,
             "Arp starts alone, 4 bars\n"
             "Verse 1: bass enters bar 5\n"
             "Pre chorus: snare roll 2 bars\n"
             "Chorus x2, second one with the choir patch\n"
             "Breakdown: only arp and vocal\n"
             "Last chorus up a semitone\n"
             "Outro: let the delay ring"),
        song("Night Bus", "NIGHT BUS", 104, 2,
             "Count off by voice, no click in the room\n"
             "Groove 16 bars\n"
             "Verse: \"the city hums beneath the rain\"\n"
             "Chorus: \"ride it out, ride it out\"\n"
             "Solo over 8 bars, then stop on the one"),
        song("Paper Moons", "MOONS", 76, 3,
             "Piano intro, rubato, wait for the nod\n"
             "Click starts at the verse\n"
             "Verse 1 and 2 quiet\n"
             "Bridge: strings swell\n"
             "Final chorus half time\n"
             "Ring out, no outro"),
        song("Copper Wire", "COPPER", 128, 4,
             "Kick only, 8 bars\n"
             "Add bass on the riser\n"
             "Drop at bar 17\n"
             "Break at 2:40, filter sweep on knob 3\n"
             "Second drop, full kit\n"
             "Hard stop after 32 bars"),
        song("Slow Tide", "SLOW TIDE", 68, 5,
             "Talk to the crowd first\n"
             "Guitar and voice only\n"
             "Verse, chorus, verse, chorus\n"
             "Everyone in for the last chorus\n"
             "Long fade, lights up slowly"),
        song("Run The Signal", "SIGNAL", 140, 6,
             "No intro: straight in on Start\n"
             "Verse 8 bars, chorus 8 bars, twice\n"
             "Breakdown: kill the bass, claps only\n"
             "Build 8 bars, drop\n"
             "Chorus out, end on the crash"),
        song("Last Train Home", "LAST TRAIN", 84, 7,
             "Thank the crew and the venue\n"
             "Synth intro 4 bars\n"
             "Verse: half the band out\n"
             "Chorus: everyone, crowd sings the hook\n"
             "Tag the chorus twice\n"
             "Final hit, goodnight"),
    };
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

void Mesh::rect(float x0, float y0, float x1, float y1, const osg::Vec4 &color)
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

void Line::set(const std::string &value)
{
    if (value == shown)
    {
        return;
    }
    shown = value;
    text->setText(value, osgText::String::ENCODING_UTF8);
}

Setlist::Setlist(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group)
{
    if (_config.songs.empty())
    {
        _config.songs = demoSongs();
    }
    if (_config.songs.size() > MAX_SONGS)
    {
        host->log(host, "Setlist: more than 20 songs, the rest are left out.");
        _config.songs.resize(MAX_SONGS);
    }
    for (Song &song : _config.songs)
    {
        song.label = shortLabel(song.label.empty() ? song.name : song.label);
    }
    _played.assign(_config.songs.size(), false);
    load();

    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    host->showEncoderBackground(host, false);
    layout();
    claimKeys();
    wrapNotes();
    refreshTexts();
    draw();
}

Setlist::~Setlist()
{
    stop();
    if (_dirty)
    {
        save();
    }
}

// Text goes in the bands between knob rows, where neither the knobs nor the
// copper under each row reach. The bands are wider than a cell of the copper
// grid (188 px), so the long lines (name, notes, next song) cross its thin
// vertical lines; they are all 20 px or larger, so a hairline never hides a
// letter. Short labels sit centred in one cell.
void Setlist::layout()
{
    const float width = _host->width;
    const float height = _host->height;
    auto center = [&](int row, int col)
    {
        float x = 165.0f + 188.0f * col, y = 687.0f - 189.0f * row;
        _host->encoderCenter(_host, _host->encoderIndex(_host, row, col), &x, &y);
        return osg::Vec2(x, y);
    };
    float rows[4];
    for (int row = 0; row < 4; row++)
    {
        rows[row] = center(row, 0).y();
    }
    for (int col = 0; col < 6; col++)
    {
        _columns.push_back(center(0, col).x());
    }

    _left = SIDE_STRIP + MARGIN;
    _right = width - SIDE_STRIP - MARGIN;
    _topY = (rows[0] + KNOB_RADIUS + height - EDGE_BAR) / 2;
    _bottomY = (EDGE_BAR + rows[3] - ABOVE_KNOB) / 2;
    _nameBand = {rows[1] + ABOVE_KNOB, rows[0] - BELOW_KNOB};
    _notesBands[0] = {rows[2] + ABOVE_KNOB, rows[1] - BELOW_KNOB};
    _notesBands[1] = {rows[3] + ABOVE_KNOB, rows[2] - BELOW_KNOB};

    auto geode = new osg::Geode;
    _shapes.create(GL_TRIANGLES);
    geode->addDrawable(_shapes.geometry);
    _scene->addChild(geode);

    auto text = [&](Line &line, float size, karl::sdk::Font font, osgText::Text::AlignmentType align,
                    float x, float y, const osg::Vec4 &color)
    {
        line.text = _host->makeText(_host, "", size, font);
        line.text->setAlignment(align);
        line.text->setPosition(osg::Vec3(x, y, 0));
        line.text->setColor(color);
        _scene->addChild(line.text);
    };
    text(_name, NAME_SIZE, karl::sdk::Font::BOLD, osgText::Text::CENTER_CENTER, width / 2, _nameBand.middle(), WHITE);
    text(_count, COUNT_SIZE, karl::sdk::Font::BOLD, osgText::Text::CENTER_CENTER, width / 2, _nameBand.middle(), AMBER);
    text(_next, NEXT_SIZE, karl::sdk::Font::BOLD, osgText::Text::RIGHT_CENTER, _right, _topY, TITLE);
    text(_tempo, TEMPO_SIZE, karl::sdk::Font::BOLD, osgText::Text::LEFT_CENTER, _left, _bottomY, WHITE);
    text(_program, STATUS_SIZE, karl::sdk::Font::BOLD, osgText::Text::CENTER_CENTER, _columns[1], _bottomY, TITLE);
    text(_bar, STATUS_SIZE, karl::sdk::Font::BOLD, osgText::Text::CENTER_CENTER, _columns[4], _bottomY, TEXT);
    text(_state, STATUS_SIZE, karl::sdk::Font::BOLD, osgText::Text::CENTER_CENTER, _columns[5], _bottomY, TITLE);
    _notes.resize(2 * MAX_LINES_PER_BAND);
    for (Line &line : _notes)
    {
        text(line, _textSize, karl::sdk::Font::REGULAR, osgText::Text::LEFT_CENTER, _left, 0, TEXT);
    }
    // Never added to the scene: they only lay text out to measure it.
    _measureRegular = _host->makeText(_host, "", NAME_SIZE, karl::sdk::Font::REGULAR);
    _measureBold = _host->makeText(_host, "", NAME_SIZE, karl::sdk::Font::BOLD);

    // The top row's first three knobs: scroll, tempo, text size, each named
    // above its knob.
    Knob *knobs[] = {&_scrollKnob, &_tempoKnob, &_sizeKnob};
    for (int col = 0; col < 3; col++)
    {
        Knob &knob = *knobs[col];
        knob.encoder = _host->encoderIndex(_host, 0, col);
        _host->claimEncoder(_host, knob.encoder);
        knob.label = _host->makeText(_host, "", KNOB_LABEL_SIZE, karl::sdk::Font::BOLD);
        knob.label->setAlignment(osgText::Text::CENTER_CENTER);
        knob.label->setPosition(osg::Vec3(_columns[col], _topY, 0));
        _scene->addChild(knob.label);
    }
}

// "keys": {"start": [...], "prev", "next", "song1".."song20"}, as the
// configurator places them; otherwise START on TOP 0-1, the songs on the rest
// of the top row, then down the right and the left edge, PREV and NEXT at the
// bottom of the left edge. Never the bottom row: the page links live there.
void Setlist::claimKeys()
{
    std::vector<int> taken;
    auto claim = [&](int key, int span)
    {
        if (key < 0)
        {
            return -1;
        }
        _host->claimKey(_host, key, span);
        taken.push_back(key);
        return key;
    };
    auto configured = [&](const char *role, karl::sdk::Edge edge, int slot)
    {
        const int key = karl::sdk::configKey(_host, role);
        return key >= 0 ? key : _host->keyIndex(_host, edge, slot);
    };
    _startKey = claim(configured("start", karl::sdk::Edge::TOP, 0), 2);
    _prevKey = claim(configured("prev", karl::sdk::Edge::LEFT, 6), 1);
    _nextKey = claim(configured("next", karl::sdk::Edge::LEFT, 7), 1);
    _host->setLabel(_host, _prevKey, "PREV");
    _host->setLabel(_host, _nextKey, "NEXT");

    std::vector<int> fallbacks;
    for (int slot = 2; slot < 12; slot++)
    {
        fallbacks.push_back(_host->keyIndex(_host, karl::sdk::Edge::TOP, slot));
    }
    for (int slot = 0; slot < 8; slot++)
    {
        fallbacks.push_back(_host->keyIndex(_host, karl::sdk::Edge::RIGHT, slot));
    }
    for (int slot = 0; slot < 2; slot++)
    {
        fallbacks.push_back(_host->keyIndex(_host, karl::sdk::Edge::LEFT, slot));
    }
    auto isTaken = [&](int key)
    { return std::find(taken.begin(), taken.end(), key) != taken.end(); };
    // Configured keys first, so a fallback never lands on one.
    std::vector<int> keys(_config.songs.size(), -1);
    for (size_t i = 0; i < keys.size(); i++)
    {
        const std::string role = "song" + std::to_string(i + 1);
        const int key = karl::sdk::configKey(_host, role.c_str());
        if (key >= 0 && !isTaken(key))
        {
            keys[i] = claim(key, 1);
        }
    }
    size_t next = 0;
    for (int &key : keys)
    {
        while (key < 0 && next < fallbacks.size())
        {
            const int fallback = fallbacks[next++];
            if (fallback >= 0 && !isTaken(fallback))
            {
                key = claim(fallback, 1);
            }
        }
    }
    _songKeys = keys;
    _songColors.assign(keys.size(), 0xffffffff);
    for (size_t i = 0; i < keys.size(); i++)
    {
        _host->setLabel(_host, keys[i], _config.songs[i].label.c_str());
    }
}

void Setlist::frame(const Input &input, float dt)
{
    handleKeys(input);
    handleKnobs(input, dt);
    refreshTexts();
    draw();
    refreshKeys();
}

void Setlist::handleKeys(const Input &input)
{
    if (pushed(input, _startKey))
    {
        if (input.alt)
        {
            select(_current + 1);
        }
        else
        {
            pressStart();
        }
    }
    if (pushed(input, _prevKey))
    {
        if (input.alt)
        {
            _played.assign(_played.size(), false);
        }
        else
        {
            select(_current - 1);
        }
    }
    if (pushed(input, _nextKey))
    {
        select(_current + 1);
    }
    for (size_t i = 0; i < _songKeys.size(); i++)
    {
        if (pushed(input, _songKeys[i]))
        {
            select(static_cast<int>(i));
        }
    }
}

// Whole steps from a knob's absolute angle. Clockwise is a falling angle and
// counts up; the turn is gathered, so jitter cancels out.
int Setlist::steps(Knob &knob, const Input &input, float step)
{
    if (knob.encoder < 0 || input.angle[knob.encoder] < 0)
    {
        return 0;
    }
    const float angle = input.angle[knob.encoder] * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
    if (std::isnan(knob.angle))
    {
        knob.angle = angle;
        return 0;
    }
    knob.gathered -= std::remainder(angle - knob.angle, TWO_PI);
    knob.angle = angle;
    const int steps = static_cast<int>(knob.gathered / step);
    knob.gathered -= steps * step;
    if (steps != 0)
    {
        knob.showValue = VALUE_SECONDS;
    }
    return steps;
}

void Setlist::handleKnobs(const Input &input, float dt)
{
    for (Knob *knob : {&_scrollKnob, &_tempoKnob, &_sizeKnob})
    {
        knob->showValue = std::max(0.0f, knob->showValue - dt);
    }

    const int maxScroll = std::max(0, static_cast<int>(_wrapped.size()) - visibleLines());
    _scroll = std::clamp(_scroll + steps(_scrollKnob, input, SCROLL_STEP), 0, maxScroll);

    const int tempo = steps(_tempoKnob, input, TEMPO_STEP);
    if (tempo != 0)
    {
        Song &song = _config.songs[_current];
        song.bpm = std::clamp(std::round(song.bpm) + tempo, MIN_BPM, MAX_BPM);
    }

    const int size = steps(_sizeKnob, input, SIZE_STEP);
    if (size != 0)
    {
        _textSize = std::clamp(_textSize + size * TEXT_STEP, MIN_TEXT, MAX_TEXT);
        wrapNotes();
        markDirty();
    }
}

// Any song key, even the current one, sends its Program Change again. A song
// that was running stops: the next one starts from its own count-in.
void Setlist::select(int index)
{
    if (index < 0 || index >= static_cast<int>(_config.songs.size()))
    {
        return;
    }
    stop();
    if (index != _current)
    {
        _current = index;
        _scroll = 0;
        wrapNotes();
        markDirty();
    }
    const int program = _config.songs[_current].program;
    if (program < 0)
    {
        return;
    }
    const uint8_t bytes[] = {static_cast<uint8_t>(PROGRAM_CHANGE | (_config.programChannel - 1)),
                             static_cast<uint8_t>(program)};
    _host->sendMidi(_host, _config.port, bytes, 2);
}

void Setlist::pressStart()
{
    switch (_transport)
    {
    case Transport::STOPPED:
        // From the next tick, so the bar counted in is a whole one.
        _transport = Transport::COUNT_IN;
        _countFrom = static_cast<int64_t>(std::floor(_ticks)) + 1;
        return;
    case Transport::COUNT_IN:
    case Transport::PLAYING:
        stop();
        return;
    }
}

// A count-in sent nothing yet, so it ends without a Stop.
void Setlist::stop()
{
    if (_transport == Transport::PLAYING)
    {
        sendByte(MIDI_STOP);
    }
    _transport = Transport::STOPPED;
}

void Setlist::sendByte(uint8_t byte)
{
    if (!_config.clockOut)
    {
        return;
    }
    _host->sendMidi(_host, _config.port, &byte, 1);
}

void Setlist::tick(float dt)
{
    _beatFlash = std::max(0.0f, _beatFlash - dt * 5.0f);
    if (_dirty)
    {
        _saveIn -= dt;
        if (_saveIn <= 0)
        {
            save();
        }
    }

    const double before = _ticks;
    _ticks += std::min(dt, MAX_TICK_DT) * _config.songs[_current].bpm * TICKS_PER_BEAT / 60.0;
    const int64_t last = static_cast<int64_t>(std::floor(_ticks));
    for (int64_t tick = static_cast<int64_t>(std::floor(before)) + 1; tick <= last; tick++)
    {
        onClockTick(tick);
    }
}

// The clock runs all the time, so a synth following it already has the tempo
// when Start comes. After a Start, the next clock tick is the downbeat.
void Setlist::onClockTick(int64_t tick)
{
    if (_transport == Transport::COUNT_IN && tick - _countFrom >= TICKS_PER_BAR)
    {
        _transport = Transport::PLAYING;
        _playFrom = tick;
        _played[_current] = true;
        sendByte(MIDI_START);
    }
    sendByte(MIDI_CLOCK);
    const int64_t from = _transport == Transport::COUNT_IN ? _countFrom : _playFrom;
    if (_transport != Transport::STOPPED && (tick - from) % TICKS_PER_BEAT == 0)
    {
        _beatFlash = 1.0f;
    }
}

// The notes broken into lines that fit between the side strips, at the
// current text size. Blank lines in the notes stay, as gaps.
void Setlist::wrapNotes()
{
    _wrapped.clear();
    const float width = _right - _left;
    for (const std::string &paragraph : split(_config.songs[_current].notes, '\n'))
    {
        std::string line;
        for (const std::string &word : split(paragraph, ' '))
        {
            if (word.empty())
            {
                continue;
            }
            const std::string longer = line.empty() ? word : line + " " + word;
            if (line.empty() || measure(longer, _textSize, karl::sdk::Font::REGULAR) <= width)
            {
                line = longer;
                continue;
            }
            _wrapped.push_back(line);
            line = word;
        }
        _wrapped.push_back(line);
    }
    _scroll = std::clamp(_scroll, 0, std::max(0, static_cast<int>(_wrapped.size()) - visibleLines()));
}

int Setlist::linesPerBand() const
{
    const int lines = static_cast<int>(_notesBands[0].height() / (_textSize * LINE_PITCH));
    return std::clamp(lines, 1, MAX_LINES_PER_BAND);
}

int Setlist::visibleLines() const
{
    return 2 * linesPerBand();
}

float Setlist::measure(const std::string &text, float size, karl::sdk::Font font) const
{
    osgText::Text *measurer = font == karl::sdk::Font::BOLD ? _measureBold.get() : _measureRegular.get();
    measurer->setCharacterSize(size);
    measurer->setText(text, osgText::String::ENCODING_UTF8);
    const osg::BoundingBox &box = measurer->getBoundingBox();
    return box.valid() ? box.xMax() - box.xMin() : 0;
}

void Setlist::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Setlist::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void Setlist::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Setlist: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    _current = std::clamp(data.value("current", 0), 0, static_cast<int>(_config.songs.size()) - 1);
    _textSize = std::clamp(data.value("textSize", _textSize), MIN_TEXT, MAX_TEXT);
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Setlist::save()
{
    _dirty = false;
    const nlohmann::json data = {{"version", 1}, {"current", _current}, {"textSize", _textSize}};
    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Setlist: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Setlist: could not save " + path + ": " + error.message()).c_str());
    }
}

void Setlist::draw()
{
    _shapes.clear();
    _shapes.rect(0, 0, _host->width, _host->height, PANEL);

    // The beat: four bars, the one sounding lit, centred under the notes.
    const int64_t now = static_cast<int64_t>(std::floor(_ticks));
    int beat = -1;
    if (_transport == Transport::COUNT_IN)
    {
        beat = static_cast<int>(std::max<int64_t>(0, now - _countFrom) / TICKS_PER_BEAT);
    }
    if (_transport == Transport::PLAYING)
    {
        beat = static_cast<int>((now - _playFrom) / TICKS_PER_BEAT % BEATS_PER_BAR);
    }
    const float total = BEATS_PER_BAR * BEAT_WIDTH + (BEATS_PER_BAR - 1) * BEAT_GAP;
    const float x0 = _host->width / 2 - total / 2;
    for (int i = 0; i < BEATS_PER_BAR; i++)
    {
        osg::Vec4 color = DIM;
        if (_transport == Transport::COUNT_IN && i <= beat)
        {
            color = i == beat ? mix(AMBER, WHITE, _beatFlash) : AMBER;
        }
        if (_transport == Transport::PLAYING && i == beat)
        {
            color = mix(GREEN, WHITE, _beatFlash);
        }
        const float x = x0 + i * (BEAT_WIDTH + BEAT_GAP);
        _shapes.rect(x, _bottomY - BEAT_HEIGHT / 2, x + BEAT_WIDTH, _bottomY + BEAT_HEIGHT / 2, color);
    }

    // The count-in flashes the whole page on each beat.
    if (_transport == Transport::COUNT_IN && _beatFlash > 0)
    {
        _shapes.rect(0, 0, _host->width, _host->height, faded(AMBER, 0.18f * _beatFlash));
    }
    _shapes.commit();
}

void Setlist::refreshTexts()
{
    const Song &song = _config.songs[_current];
    const int count = static_cast<int>(_config.songs.size());

    // The name, or during the count-in the beats left, in the same place.
    if (_transport == Transport::COUNT_IN)
    {
        const int64_t elapsed = std::max<int64_t>(0, static_cast<int64_t>(std::floor(_ticks)) - _countFrom);
        _name.set("");
        _count.set(std::to_string(BEATS_PER_BAR - static_cast<int>(elapsed / TICKS_PER_BEAT)));
    }
    else
    {
        _count.set("");
        if (_name.shown != song.name)
        {
            // A long name shrinks to fit between the side strips.
            const float width = measure(song.name, NAME_SIZE, karl::sdk::Font::BOLD);
            const float size = width > _right - _left ? NAME_SIZE * (_right - _left) / width : NAME_SIZE;
            if (size != _shownNameSize)
            {
                _shownNameSize = size;
                _name.text->setCharacterSize(size);
            }
        }
        _name.set(song.name);
    }

    const std::string position = std::to_string(_current + 1) + " / " + std::to_string(count);
    _next.set(_current + 1 < count ? position + "     NEXT: " + upper(_config.songs[_current + 1].name)
                                   : position + "     LAST SONG");

    _tempo.set(bpmText(song.bpm) + " BPM");
    _program.set(song.program >= 0 ? "PROG " + std::to_string(song.program) : "NO PROG");
    const int64_t played = static_cast<int64_t>(std::floor(_ticks)) - _playFrom;
    _bar.set(_transport == Transport::PLAYING ? "BAR " + std::to_string(played / TICKS_PER_BAR + 1) : "");
    _state.set(_transport == Transport::PLAYING ? "PLAYING" : _transport == Transport::COUNT_IN ? "COUNT-IN" : "STOPPED");
    _state.text->setColor(_transport == Transport::PLAYING ? GREEN : _transport == Transport::COUNT_IN ? AMBER : TITLE);

    // The notes, a few lines per band, centred in it.
    const int perBand = linesPerBand();
    if (_textSize != _shownNotesSize)
    {
        _shownNotesSize = _textSize;
        for (size_t i = 0; i < _notes.size(); i++)
        {
            const Band &band = _notesBands[i / MAX_LINES_PER_BAND];
            const int row = static_cast<int>(i % MAX_LINES_PER_BAND);
            const float pitch = band.height() / perBand;
            _notes[i].text->setCharacterSize(_textSize);
            _notes[i].text->setPosition(osg::Vec3(_left, band.top - pitch * (row + 0.5f), 0));
        }
    }
    int shown = _scroll;
    for (size_t i = 0; i < _notes.size(); i++)
    {
        const bool used = static_cast<int>(i % MAX_LINES_PER_BAND) < perBand;
        const int index = used ? shown++ : -1;
        _notes[i].set(index >= 0 && index < static_cast<int>(_wrapped.size()) ? _wrapped[index] : "");
    }

    const int lines = static_cast<int>(_wrapped.size());
    const int last = std::min(lines, _scroll + visibleLines());
    struct Labelled
    {
        Knob &knob;
        std::string name;
        std::string value;
    };
    for (const Labelled &entry : {Labelled{_scrollKnob, "SCROLL", "LINES " + std::to_string(_scroll + 1) + "-" + std::to_string(last) + " / " + std::to_string(lines)},
                                  Labelled{_tempoKnob, "TEMPO", bpmText(song.bpm) + " BPM"},
                                  Labelled{_sizeKnob, "TEXT SIZE", "SIZE " + bpmText(_textSize)}})
    {
        const bool value = entry.knob.showValue > 0;
        const std::string text = value ? entry.value : entry.name;
        if (text != entry.knob.shownLabel)
        {
            entry.knob.shownLabel = text;
            entry.knob.label->setText(text, osgText::String::ENCODING_UTF8);
            entry.knob.label->setColor(value ? WHITE : TITLE);
        }
    }
}

void Setlist::refreshKeys()
{
    const int count = static_cast<int>(_config.songs.size());
    osg::Vec4 running = WHITE;
    if (_transport == Transport::COUNT_IN)
    {
        running = mix(AMBER, WHITE, _beatFlash);
    }
    if (_transport == Transport::PLAYING)
    {
        running = mix(GREEN, WHITE, _beatFlash);
    }
    for (int i = 0; i < static_cast<int>(_songKeys.size()); i++)
    {
        osg::Vec4 color = _played[i] ? PLAYED : IDLE_KEY;
        if (i == _current + 1)
        {
            color = NEXT_HINT;
        }
        if (i == _current)
        {
            color = running;
        }
        setKeyColor(_songKeys[i], rgb(color), _songColors[i]);
    }

    std::string label = "START";
    if (_transport == Transport::COUNT_IN)
    {
        label = "CANCEL";
    }
    if (_transport == Transport::PLAYING)
    {
        label = "STOP";
    }
    if (label != _shownStartLabel)
    {
        _shownStartLabel = label;
        _host->setLabel(_host, _startKey, label.c_str());
    }
    setKeyColor(_startKey, rgb(_transport == Transport::STOPPED ? IDLE_KEY : running), _startColor);
    setKeyColor(_prevKey, rgb(_current > 0 ? IDLE_KEY : PLAYED), _prevColor);
    setKeyColor(_nextKey, rgb(_current + 1 < count ? IDLE_KEY : PLAYED), _nextColor);
}

// Only on a change: a key's color is also its LED.
void Setlist::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    if (key < 0)
    {
        return;
    }
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}
