#include "Morph.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

using namespace morph;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;

    // Rings as KARL draws its own: just outside the knob, 260 degrees from
    // 7 o'clock round to 5 o'clock. The opening at the bottom holds the
    // label. Neighbouring knobs are about 188 px away.
    constexpr float RING_START_DEG = 230.0f;
    constexpr float RING_SWEEP_DEG = 260.0f;
    constexpr int RING_SEGMENTS = 64;
    constexpr float RING_INNER = 50.0f;
    constexpr float RING_OUTER = 56.0f;
    constexpr float TICK_INNER = 59.0f;
    constexpr float TICK_OUTER = 66.0f;
    constexpr float TICK_NEAREST = 70.0f;
    constexpr float SLOT_RADIUS = 58.0f;
    constexpr float LETTER_RADIUS = 77.0f;
    constexpr float LABEL_DROP = 68.0f;
    constexpr float LABEL_SIZE = 12.0f;
    constexpr float LETTER_SIZE = 10.0f;
    constexpr float AXIS_SIZE = 10.0f;
    constexpr float TITLE_SIZE = 13.0f;
    constexpr float PANEL_INSET = 6.0f;
    constexpr int DISC_SEGMENTS = 16;
    // Half the constellation's side. Its corners stay about 80 px from the
    // four knobs around the gap, clear of their ticks.
    constexpr float BOX = 34.0f;

    // Half a turn covers a parameter's 0..127, and the morph's whole run.
    constexpr float PARAM_STEP = PI / 127.0f;
    constexpr int MORPH_STEPS = 256;
    constexpr float MORPH_STEP = PI / MORPH_STEPS;
    constexpr float SAVE_DELAY = 1.0f;
    constexpr float FLASH_SECONDS = 0.35f;

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 MUTED(0.32f, 0.33f, 0.36f, 1.0f);
    const osg::Vec4 NEUTRAL(0.75f, 0.76f, 0.8f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 EMPTY_KEY(0.06f, 0.06f, 0.07f, 1.0f);
    const osg::Vec4 PANEL(0.03f, 0.032f, 0.045f, 1.0f);
    const osg::Vec4 PANEL_EDGE(0.16f, 0.17f, 0.2f, 1.0f);
    const osg::Vec4 TITLE(0.55f, 0.56f, 0.6f, 1.0f);

    const char *const LETTERS[SLOTS] = {"A", "B", "C", "D", "E", "F", "G", "H"};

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

    // Each snapshot's own color, A red round the wheel to H magenta.
    osg::Vec4 hueOf(int slot)
    {
        return hsv(static_cast<float>(slot) / SLOTS, 0.7f, 1.0f);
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

    KeyState keyState(const Input &input, int key)
    {
        return key >= 0 && key < karl::sdk::KEYS ? input.key[key] : KeyState::IDLE;
    }

    int midiValue(float value)
    {
        return std::clamp(static_cast<int>(std::lround(value)), 0, 127);
    }

    osg::Vec3 around(const osg::Vec3 &center, float angle, float radius)
    {
        return center + osg::Vec3(std::cos(angle), std::sin(angle), 0) * radius;
    }

    // `t` 0..1 along a ring, clockwise from its start.
    float ringAngle(float t)
    {
        return (RING_START_DEG - RING_SWEEP_DEG * t) * PI / 180.0f;
    }

    // Where slot A..H sits on the morph ring.
    float slotTurn(int slot)
    {
        return static_cast<float>(slot) / (SLOTS - 1);
    }

    void disc(Mesh &mesh, const osg::Vec3 &center, float radius, const osg::Vec4 &color)
    {
        for (int s = 0; s < DISC_SEGMENTS; s++)
        {
            mesh.add(center, color);
            mesh.add(around(center, TWO_PI * s / DISC_SEGMENTS, radius), color);
            mesh.add(around(center, TWO_PI * (s + 1) / DISC_SEGMENTS, radius), color);
        }
    }

    std::string percent(float fraction)
    {
        return std::to_string(static_cast<int>(std::lround(fraction * 100))) + "%";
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

Morph::Morph(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group)
{
    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    // The knobs under the surface, top row first, left to right. The last
    // (bottom right) morphs, the ones before it are the parameters.
    std::vector<Param> knobs;
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        Param knob;
        if (!host->encoderCenter(host, encoder, &knob.x, &knob.y))
        {
            continue;
        }
        if (knob.x >= 0 && knob.y >= 0 && knob.x <= host->width && knob.y <= host->height)
        {
            knob.encoder = encoder;
            knobs.push_back(knob);
        }
    }
    if (knobs.size() < 2)
    {
        host->log(host, "Morph needs a surface over at least two knobs (link and span, or x, y, width, height).");
        return;
    }
    std::sort(knobs.begin(), knobs.end(), [](const Param &a, const Param &b)
              { return std::abs(a.y - b.y) > 1 ? a.y > b.y : a.x < b.x; });
    _morphEncoder = knobs.back().encoder;
    _morphX = knobs.back().x;
    _morphY = knobs.back().y;
    knobs.pop_back();
    knobs.resize(std::min<size_t>(knobs.size(), PARAMS));
    _params = knobs;
    for (const Param &param : _params)
    {
        host->claimEncoder(host, param.encoder);
    }
    host->claimEncoder(host, _morphEncoder);
    _ready = true;
    load();
    // Nothing goes out until something changes.
    for (Param &param : _params)
    {
        param.sent = midiValue(param.value);
    }

    // "keys": {"snap1": [...], ...}, as the configurator places them; the
    // right edge, top to bottom, otherwise.
    for (int slot = 0; slot < SLOTS; slot++)
    {
        const std::string role = "snap" + std::to_string(slot + 1);
        int key = karl::sdk::configKey(host, role.c_str());
        if (key < 0)
        {
            key = host->keyIndex(host, karl::sdk::Edge::RIGHT, slot);
        }
        if (key < 0)
        {
            continue;
        }
        _keys[slot].key = key;
        host->claimKey(host, key, 1);
    }

    host->showEncoderBackground(host, false);
    buildPanel();
    auto geode = new osg::Geode;
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(1.5f));
    _ticks.create(GL_LINES);
    _ticks.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(3.0f));
    _bodies.create(GL_TRIANGLES);
    geode->addDrawable(_lines.geometry);
    geode->addDrawable(_bodies.geometry);
    geode->addDrawable(_ticks.geometry);
    _scene->addChild(geode);

    auto text = [&](float size, const osg::Vec3 &at)
    {
        osg::ref_ptr<osgText::Text> made = host->makeText(host, "", size, karl::sdk::Font::BOLD);
        made->setAlignment(osgText::Text::CENTER_CENTER);
        made->setPosition(at);
        _scene->addChild(made);
        return made;
    };
    for (Param &param : _params)
    {
        param.label = text(LABEL_SIZE, osg::Vec3(param.x, param.y - LABEL_DROP, 0));
    }
    const osg::Vec3 morphCenter(_morphX, _morphY, 0);
    _morphLabel = text(LABEL_SIZE, morphCenter - osg::Vec3(0, LABEL_DROP, 0));
    for (int slot = 0; slot < SLOTS; slot++)
    {
        _slotLetters[slot] = text(LETTER_SIZE, around(morphCenter, ringAngle(slotTurn(slot)), LETTER_RADIUS));
        _slotLetters[slot]->setText(LETTERS[slot]);
    }
    if (_hasGap)
    {
        _axisXLabel = text(AXIS_SIZE, _gap - osg::Vec3(0, BOX + 10, 0));
        _axisYLabel = text(AXIS_SIZE, _gap + osg::Vec3(0, BOX + 10, 0));
        _axisXLabel->setColor(TITLE);
        _axisYLabel->setColor(TITLE);
    }
    draw();
    refreshTexts();
    refreshKeys(false);
}

Morph::~Morph()
{
    if (_dirty)
    {
        save();
    }
}

// A dark panel over the surface. The gaps between four knobs hold the name,
// the constellation and the status, left to right.
void Morph::buildPanel()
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

    std::vector<float> xs{_morphX}, ys{_morphY};
    for (const Param &param : _params)
    {
        xs.push_back(param.x);
        ys.push_back(param.y);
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

    // Between the top two rows. A single row or column has no gap: the name
    // and status take the top corners and there is no constellation.
    std::vector<osg::Vec3> gaps;
    if (xs.size() >= 2 && ys.size() >= 2)
    {
        const float gapY = (ys[ys.size() - 1] + ys[ys.size() - 2]) / 2;
        for (size_t i = 0; i + 1 < xs.size(); i++)
        {
            gaps.emplace_back((xs[i] + xs[i + 1]) / 2, gapY, 0);
        }
    }
    _hasGap = !gaps.empty() && _params.size() >= 2;
    if (_hasGap)
    {
        _gap = gaps[(gaps.size() - 1) / 2];
    }

    osg::Vec3 titleAt(x0 + 10, y1 - 14, 0), statusAt(x1 - 10, y1 - 14, 0);
    auto titleAlign = osgText::Text::LEFT_CENTER, statusAlign = osgText::Text::RIGHT_CENTER;
    if (gaps.size() >= 3)
    {
        titleAt = gaps.front();
        statusAt = gaps.back();
        titleAlign = statusAlign = osgText::Text::CENTER_CENTER;
    }

    _title = _host->makeText(_host, "MORPH", TITLE_SIZE, karl::sdk::Font::BOLD);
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

void Morph::frame(const Input &input, float)
{
    if (!_ready)
    {
        return;
    }
    handleKeys(input);
    handleKnobs(input);
    output();
    draw();
    refreshTexts();
    refreshKeys(input.alt);
}

// Tap: recall. ALT + tap: store. ALT + hold: clear. ALT counts as it was
// when the key went down, so letting go of ALT first still stores.
void Morph::handleKeys(const Input &input)
{
    for (int slot = 0; slot < SLOTS; slot++)
    {
        SnapKey &snap = _keys[slot];
        switch (keyState(input, snap.key))
        {
        case KeyState::PUSHED:
            snap.altPush = input.alt;
            snap.cleared = false;
            if (!input.alt)
            {
                recall(slot);
            }
            break;
        case KeyState::LONG_PUSHED:
            if (snap.altPush && _snapshots[slot].stored)
            {
                clear(slot);
                snap.cleared = true;
            }
            break;
        case KeyState::RELEASED:
            if (snap.altPush && !snap.cleared)
            {
                store(slot);
            }
            snap.altPush = false;
            break;
        default:
            break;
        }
    }
}

void Morph::handleKnobs(const Input &input)
{
    // The knob's turn since the last frame, in radians. Clockwise is a
    // falling angle.
    auto turnOf = [&](int encoder, float &last)
    {
        const int angle = input.angle[encoder];
        if (angle < 0)
        {
            return 0.0f;
        }
        const float knob = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(last))
        {
            last = knob;
            return 0.0f;
        }
        const float turned = std::remainder(knob - last, TWO_PI);
        last = knob;
        return turned;
    };
    for (size_t i = 0; i < _params.size(); i++)
    {
        const float turned = turnOf(_params[i].encoder, _params[i].knob);
        if (turned != 0)
        {
            turnParam(static_cast<int>(i), turned);
        }
    }
    const float turned = turnOf(_morphEncoder, _morphKnob);
    if (turned != 0)
    {
        turnMorph(turned);
    }
}

// Gathered, so jitter cancels out instead of nudging the value.
void Morph::turnParam(int index, float turned)
{
    Param &param = _params[index];
    param.gathered -= turned;
    const int steps = static_cast<int>(param.gathered / PARAM_STEP);
    if (steps == 0)
    {
        return;
    }
    param.gathered -= steps * PARAM_STEP;
    param.value = static_cast<float>(std::clamp(midiValue(param.value) + steps, 0, 127));
    // Turning takes over from a recall still gliding there.
    _glideLeft = 0;
    if (index != _axisX)
    {
        _axisY = _axisX;
        _axisX = index;
    }
    markDirty();
}

void Morph::turnMorph(float turned)
{
    if (blend().count < 2)
    {
        return;
    }
    _morphGathered -= turned;
    const int steps = static_cast<int>(_morphGathered / MORPH_STEP);
    if (steps == 0)
    {
        return;
    }
    _morphGathered -= steps * MORPH_STEP;
    _position = std::clamp(_position + static_cast<float>(steps) / MORPH_STEPS, 0.0f, 1.0f);
    applyBlend();
    markDirty();
}

void Morph::recall(int slot)
{
    if (!_snapshots[slot].stored)
    {
        return;
    }
    _keys[slot].flash = 1.0f;
    _position = positionOf(slot);
    for (size_t i = 0; i < _params.size(); i++)
    {
        _glideFrom[i] = _params[i].value;
        _glideTo[i] = static_cast<float>(_snapshots[slot].values[i]);
    }
    _glideLeft = _config.glideMs / 1000.0f;
    if (_glideLeft <= 0)
    {
        for (size_t i = 0; i < _params.size(); i++)
        {
            _params[i].value = _glideTo[i];
        }
    }
    markDirty();
}

void Morph::store(int slot)
{
    Snapshot &snapshot = _snapshots[slot];
    snapshot.stored = true;
    for (size_t i = 0; i < _params.size(); i++)
    {
        snapshot.values[i] = midiValue(_params[i].value);
    }
    // What was stored is where we are now.
    _glideLeft = 0;
    _position = positionOf(slot);
    _keys[slot].flash = 1.0f;
    markDirty();
}

// The live values stay: with one snapshot less they may show as edited.
void Morph::clear(int slot)
{
    _snapshots[slot].stored = false;
    _keys[slot].flash = 1.0f;
    markDirty();
}

void Morph::applyBlend()
{
    _glideLeft = 0;
    const std::array<float, PARAMS> blended = blendedValues();
    for (size_t i = 0; i < _params.size(); i++)
    {
        _params[i].value = blended[i];
    }
}

std::vector<int> Morph::storedSlots() const
{
    std::vector<int> slots;
    for (int slot = 0; slot < SLOTS; slot++)
    {
        if (_snapshots[slot].stored)
        {
            slots.push_back(slot);
        }
    }
    return slots;
}

Blend Morph::blend() const
{
    Blend result;
    result.count = static_cast<int>(storedSlots().size());
    if (result.count < 2)
    {
        return result;
    }
    const float at = _position * (result.count - 1);
    result.a = std::min(static_cast<int>(at), result.count - 2);
    result.b = result.a + 1;
    result.mix = at - result.a;
    return result;
}

std::array<float, PARAMS> Morph::blendedValues() const
{
    std::array<float, PARAMS> values{};
    for (size_t i = 0; i < _params.size(); i++)
    {
        values[i] = _params[i].value;
    }
    const std::vector<int> slots = storedSlots();
    if (slots.empty())
    {
        return values;
    }
    const Blend at = blend();
    const Snapshot &a = _snapshots[slots[at.a]];
    const Snapshot &b = _snapshots[slots[at.b]];
    for (size_t i = 0; i < _params.size(); i++)
    {
        values[i] = a.values[i] + (b.values[i] - a.values[i]) * at.mix;
    }
    return values;
}

bool Morph::isDirty(int index, const std::array<float, PARAMS> &blended) const
{
    // On its way to a snapshot is not edited.
    if (blend().count == 0 || _glideLeft > 0)
    {
        return false;
    }
    return midiValue(_params[index].value) != midiValue(blended[index]);
}

float Morph::positionOf(int slot) const
{
    const std::vector<int> slots = storedSlots();
    const auto found = std::find(slots.begin(), slots.end(), slot);
    if (slots.size() < 2 || found == slots.end())
    {
        return 0;
    }
    return static_cast<float>(found - slots.begin()) / (slots.size() - 1);
}

int Morph::nearestSlot() const
{
    const std::vector<int> slots = storedSlots();
    if (slots.empty())
    {
        return -1;
    }
    const Blend at = blend();
    return slots[at.mix < 0.5f ? at.a : at.b];
}

// The two snapshots' colors, blended as the values are.
osg::Vec4 Morph::blendColor() const
{
    const std::vector<int> slots = storedSlots();
    if (slots.empty())
    {
        return NEUTRAL;
    }
    const Blend at = blend();
    return mix(hueOf(slots[at.a]), hueOf(slots[at.b]), at.mix);
}

void Morph::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    for (SnapKey &snap : _keys)
    {
        snap.flash = std::max(0.0f, snap.flash - dt / FLASH_SECONDS);
    }
    if (_glideLeft > 0)
    {
        _glideLeft = std::max(0.0f, _glideLeft - dt);
        const float t = 1.0f - _glideLeft / (_config.glideMs / 1000.0f);
        for (size_t i = 0; i < _params.size(); i++)
        {
            _params[i].value = _glideFrom[i] + (_glideTo[i] - _glideFrom[i]) * t;
        }
        output();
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

// Only a value that changed as MIDI goes out: a slow morph sends each CC
// as it crosses a whole number, not every frame.
void Morph::output()
{
    for (size_t i = 0; i < _params.size(); i++)
    {
        Param &param = _params[i];
        const int value = midiValue(param.value);
        if (value == param.sent)
        {
            continue;
        }
        param.sent = value;
        const int cc = std::min(_config.ccBase + static_cast<int>(i), 127);
        _host->sendCC(_host, _config.port, _config.channel, cc, value);
    }
}

void Morph::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Morph::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void Morph::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        seed();
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object() || !data.contains("snapshots") || !data["snapshots"].is_array())
    {
        _host->log(_host, ("Morph: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    const auto &snapshots = data["snapshots"];
    for (size_t slot = 0; slot < snapshots.size() && slot < SLOTS; slot++)
    {
        if (!snapshots[slot].is_array())
        {
            continue;
        }
        Snapshot &snapshot = _snapshots[slot];
        snapshot.stored = true;
        for (size_t i = 0; i < snapshots[slot].size() && i < PARAMS; i++)
        {
            if (snapshots[slot][i].is_number())
            {
                snapshot.values[i] = std::clamp(snapshots[slot][i].get<int>(), 0, 127);
            }
        }
    }
    if (data.contains("values") && data["values"].is_array())
    {
        const auto &values = data["values"];
        for (size_t i = 0; i < values.size() && i < _params.size(); i++)
        {
            if (values[i].is_number())
            {
                _params[i].value = std::clamp(values[i].get<float>(), 0.0f, 127.0f);
            }
        }
    }
    _position = std::clamp(data.value("position", 0.0f), 0.0f, 1.0f);
}

// Something to morph through on the first start: A low and calm, B rising,
// C high on every other parameter, D a zigzag. E to H stay empty.
void Morph::seed()
{
    const std::array<std::array<int, PARAMS>, 4> seeds = {{
        {20, 15, 25, 10, 30, 20, 15},
        {10, 30, 50, 70, 90, 110, 127},
        {120, 30, 115, 25, 125, 35, 110},
        {100, 10, 100, 10, 100, 10, 100},
    }};
    for (size_t slot = 0; slot < seeds.size(); slot++)
    {
        _snapshots[slot].stored = true;
        _snapshots[slot].values = seeds[slot];
    }
    _position = 0;
    for (size_t i = 0; i < _params.size(); i++)
    {
        _params[i].value = static_cast<float>(seeds[0][i]);
    }
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Morph::save()
{
    _dirty = false;
    nlohmann::json snapshots = nlohmann::json::array();
    for (const Snapshot &snapshot : _snapshots)
    {
        snapshots.push_back(snapshot.stored ? nlohmann::json(snapshot.values) : nlohmann::json());
    }
    nlohmann::json values = nlohmann::json::array();
    for (const Param &param : _params)
    {
        values.push_back(param.value);
    }
    const nlohmann::json data = {{"version", 1}, {"snapshots", snapshots}, {"values", values}, {"position", _position}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Morph: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Morph: could not save " + path + ": " + error.message()).c_str());
    }
}

void Morph::draw()
{
    _lines.clear();
    _ticks.clear();
    _bodies.clear();

    // A band of a ring from t0 to t1, its color running from c0 to c1.
    auto band = [&](const osg::Vec3 &center, float t0, float t1, float inner, float outer, const osg::Vec4 &c0,
                    const osg::Vec4 &c1)
    {
        const int segments = std::max(1, static_cast<int>(std::ceil((t1 - t0) * RING_SEGMENTS)));
        for (int s = 0; s < segments; s++)
        {
            const float u0 = static_cast<float>(s) / segments, u1 = static_cast<float>(s + 1) / segments;
            const float a0 = ringAngle(t0 + (t1 - t0) * u0), a1 = ringAngle(t0 + (t1 - t0) * u1);
            const osg::Vec4 k0 = mix(c0, c1, u0), k1 = mix(c0, c1, u1);
            _bodies.add(around(center, a0, inner), k0);
            _bodies.add(around(center, a0, outer), k0);
            _bodies.add(around(center, a1, outer), k1);
            _bodies.add(around(center, a0, inner), k0);
            _bodies.add(around(center, a1, outer), k1);
            _bodies.add(around(center, a1, inner), k1);
        }
    };
    auto radial = [&](const osg::Vec3 &center, float t, float inner, float outer, const osg::Vec4 &color)
    {
        _ticks.add(around(center, ringAngle(t), inner), color);
        _ticks.add(around(center, ringAngle(t), outer), color);
    };

    const std::vector<int> slots = storedSlots();
    const int nearest = nearestSlot();
    const osg::Vec4 hue = blendColor();
    const osg::Vec4 track = faded(WHITE, 0.12f);

    // Each parameter: its value, and where every stored snapshot has it.
    for (size_t i = 0; i < _params.size(); i++)
    {
        const Param &param = _params[i];
        const osg::Vec3 center(param.x, param.y, 0);
        const float value = param.value / 127.0f;
        band(center, 0, 1, RING_INNER, RING_OUTER, track, track);
        band(center, 0, value, RING_INNER, RING_OUTER, hue, hue);
        for (int slot : slots)
        {
            const float at = _snapshots[slot].values[i] / 127.0f;
            const bool isNearest = slot == nearest;
            radial(center, at, TICK_INNER, isNearest ? TICK_NEAREST : TICK_OUTER, faded(hueOf(slot), isNearest ? 1.0f : 0.7f));
        }
    }

    // MORPH: the slots on its ring, the stored ones joined in their colors,
    // and the marker where it stands.
    const osg::Vec3 morph(_morphX, _morphY, 0);
    constexpr int TRACK_SEGMENTS = 48;
    for (int s = 0; s < TRACK_SEGMENTS; s++)
    {
        _lines.add(around(morph, ringAngle(static_cast<float>(s) / TRACK_SEGMENTS), SLOT_RADIUS), track);
        _lines.add(around(morph, ringAngle(static_cast<float>(s + 1) / TRACK_SEGMENTS), SLOT_RADIUS), track);
    }
    for (size_t k = 0; k + 1 < slots.size(); k++)
    {
        band(morph, slotTurn(slots[k]), slotTurn(slots[k + 1]), SLOT_RADIUS - 2, SLOT_RADIUS + 2,
             faded(hueOf(slots[k]), 0.6f), faded(hueOf(slots[k + 1]), 0.6f));
    }
    for (int slot = 0; slot < SLOTS; slot++)
    {
        const osg::Vec3 at = around(morph, ringAngle(slotTurn(slot)), SLOT_RADIUS);
        if (!_snapshots[slot].stored)
        {
            disc(_bodies, at, 2.5f, MUTED);
            continue;
        }
        disc(_bodies, at, slot == nearest ? 7.0f : 5.0f, slot == nearest ? mix(hueOf(slot), WHITE, 0.2f) : hueOf(slot));
    }
    if (!slots.empty())
    {
        const Blend at = blend();
        const float t = slotTurn(slots[at.a]) + (slotTurn(slots[at.b]) - slotTurn(slots[at.a])) * at.mix;
        radial(morph, t, RING_INNER - 2, TICK_NEAREST, WHITE);
    }

    if (_hasGap)
    {
        drawConstellation(blendedValues());
    }

    _lines.commit();
    _ticks.commit();
    _bodies.commit();
}

// The snapshots as points over two parameters, joined in morph order, and
// the live values as a white dot. Edited values pull the dot off the path.
void Morph::drawConstellation(const std::array<float, PARAMS> &blended)
{
    auto point = [&](float x, float y)
    {
        return _gap + osg::Vec3((x / 127.0f * 2 - 1) * BOX, (y / 127.0f * 2 - 1) * BOX, 0);
    };

    const osg::Vec4 frame = faded(WHITE, 0.15f);
    const osg::Vec3 corners[] = {_gap + osg::Vec3(-BOX, -BOX, 0), _gap + osg::Vec3(BOX, -BOX, 0),
                                 _gap + osg::Vec3(BOX, BOX, 0), _gap + osg::Vec3(-BOX, BOX, 0)};
    for (int c = 0; c < 4; c++)
    {
        _lines.add(corners[c], frame);
        _lines.add(corners[(c + 1) % 4], frame);
    }

    const std::vector<int> slots = storedSlots();
    const int nearest = nearestSlot();
    auto snapshotPoint = [&](int slot)
    {
        const Snapshot &snapshot = _snapshots[slot];
        return point(static_cast<float>(snapshot.values[_axisX]), static_cast<float>(snapshot.values[_axisY]));
    };
    for (size_t k = 0; k + 1 < slots.size(); k++)
    {
        _lines.add(snapshotPoint(slots[k]), faded(hueOf(slots[k]), 0.5f));
        _lines.add(snapshotPoint(slots[k + 1]), faded(hueOf(slots[k + 1]), 0.5f));
    }
    for (int slot : slots)
    {
        disc(_bodies, snapshotPoint(slot), slot == nearest ? 5.0f : 3.5f, hueOf(slot));
    }

    const osg::Vec3 live = point(_params[_axisX].value, _params[_axisY].value);
    const osg::Vec3 onPath = point(blended[_axisX], blended[_axisY]);
    if (!slots.empty() && (live - onPath).length() > 0.5f)
    {
        _lines.add(onPath, faded(AMBER, 0.6f));
        _lines.add(live, faded(AMBER, 0.6f));
    }
    disc(_bodies, live, 3.0f, WHITE);
}

void Morph::refreshTexts()
{
    const std::array<float, PARAMS> blended = blendedValues();
    bool anyDirty = false;
    for (int i = 0; i < static_cast<int>(_params.size()); i++)
    {
        Param &param = _params[i];
        const int cc = std::min(_config.ccBase + i, 127);
        const std::string text = "CC " + std::to_string(cc) + "  " + std::to_string(midiValue(param.value));
        if (text != param.shownLabel)
        {
            param.shownLabel = text;
            param.label->setText(text, osgText::String::ENCODING_UTF8);
        }
        const bool dirty = isDirty(i, blended);
        anyDirty = anyDirty || dirty;
        if (dirty != param.shownDirty)
        {
            param.shownDirty = dirty;
            param.label->setColor(dirty ? AMBER : TEXT);
        }
    }

    const std::vector<int> slots = storedSlots();
    const Blend at = blend();
    std::string morphText = "MORPH";
    if (slots.size() == 1)
    {
        morphText = LETTERS[slots[0]];
    }
    else if (slots.size() >= 2)
    {
        const char *a = LETTERS[slots[at.a]];
        const char *b = LETTERS[slots[at.b]];
        if (at.mix < 0.005f)
        {
            morphText = a;
        }
        else if (at.mix > 0.995f)
        {
            morphText = b;
        }
        else
        {
            morphText = std::string(a) + " > " + b + "  " + percent(at.mix);
        }
    }
    if (morphText != _shownMorph)
    {
        _shownMorph = morphText;
        _morphLabel->setText(morphText, osgText::String::ENCODING_UTF8);
    }
    for (int slot = 0; slot < SLOTS; slot++)
    {
        _slotLetters[slot]->setColor(_snapshots[slot].stored ? hueOf(slot) : MUTED);
    }

    std::string status;
    if (slots.empty())
    {
        status = "ALT + KEY STORES";
    }
    else if (anyDirty)
    {
        status = "EDITED";
    }
    else
    {
        status = std::to_string(slots.size()) + " STORED";
    }
    if (status != _shownStatus)
    {
        _shownStatus = status;
        _status->setText(status, osgText::String::ENCODING_UTF8);
        _status->setColor(status == "EDITED" ? AMBER : TITLE);
    }

    if (_hasGap)
    {
        const int ccX = std::min(_config.ccBase + _axisX, 127);
        const int ccY = std::min(_config.ccBase + _axisY, 127);
        const std::string axes = std::to_string(ccX) + "/" + std::to_string(ccY);
        if (axes != _shownAxes)
        {
            _shownAxes = axes;
            _axisXLabel->setText("X  CC " + std::to_string(ccX), osgText::String::ENCODING_UTF8);
            _axisYLabel->setText("Y  CC " + std::to_string(ccY), osgText::String::ENCODING_UTF8);
        }
    }
}

// Stored snapshots glow dim in their color, the nearest one bright, empty
// ones barely lit. With ALT down every key says it stores.
void Morph::refreshKeys(bool alt)
{
    const int nearest = nearestSlot();
    for (int slot = 0; slot < SLOTS; slot++)
    {
        SnapKey &snap = _keys[slot];
        if (snap.key < 0)
        {
            continue;
        }
        const bool stored = _snapshots[slot].stored;
        const std::string label = alt ? std::string("STORE ") + LETTERS[slot]
                                      : stored ? std::string("SNAP ") + LETTERS[slot]
                                               : std::string(LETTERS[slot]) + "  EMPTY";
        if (label != snap.shownLabel)
        {
            snap.shownLabel = label;
            _host->setLabel(_host, snap.key, label.c_str());
        }
        osg::Vec4 color = EMPTY_KEY;
        if (stored)
        {
            color = slot == nearest ? mix(hueOf(slot), WHITE, 0.1f) : hueOf(slot) * 0.3f;
            color.a() = 1;
        }
        setKeyColor(snap.key, rgb(mix(color, WHITE, snap.flash)), snap.shownColor);
    }
}

// Only on a change: a key's color is also its LED.
void Morph::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}
