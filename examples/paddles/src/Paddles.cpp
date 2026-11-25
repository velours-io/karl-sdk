#include "Paddles.h"

#include <osg/BlendFunc>
#include <osg/Geode>
#include <osg/LineWidth>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <climits>
#include <filesystem>
#include <fstream>

using namespace paddles;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;

    // Around each knob: the knob covers 48 px, its neighbours are about
    // 188 px away. The paddle swings just outside the knob, the lives sit
    // above it and the score below right, all inside half the distance.
    constexpr float CORE_RADIUS = 48.0f;
    constexpr float CORE_RING_INNER = 50.0f;
    constexpr float CORE_RING_OUTER = 54.0f;
    constexpr float PADDLE_RADIUS = 62.0f;
    constexpr float PADDLE_INNER = 58.0f;
    constexpr float PADDLE_OUTER = 66.0f;
    constexpr float PADDLE_HALF_ARC = 25.0f * PI / 180.0f;
    constexpr float PIP_RADIUS = 76.0f;
    constexpr float PIP_SIZE = 3.5f;
    constexpr float PIP_SPACING = 11.0f * PI / 180.0f;
    // Up and right of the knob: the copper runs in a grid about 50 px below
    // each knob and 90 px to its left, and small text stays off it.
    constexpr float LABEL_RADIUS = 88.0f;
    constexpr float LABEL_ANGLE = PI / 4;
    constexpr float LABEL_SIZE = 13.0f;
    constexpr float STATUS_SIZE = 13.0f;
    constexpr float HEADLINE_SIZE = 24.0f;
    constexpr float LINE_SIZE = 14.0f;
    constexpr float BAND_HEIGHT = 54.0f;
    constexpr float HEADLINE_RISE = 8.0f;
    constexpr float SUBLINE_DROP = 16.0f;
    constexpr int SEGMENTS = 48;

    // KARL draws the claimed keys' labels in bars along the edges: 26 px at
    // the top and bottom (the page links are always at the bottom), 75 px
    // strips at the sides. The arena stays inside them. Its side walls fall
    // on the copper's outer verticals, which only darken an edge the change
    // of fill already shows.
    constexpr float EDGE_BAR = 26.0f;
    constexpr float SIDE_STRIP = 75.0f;

    constexpr float BALL_RADIUS = 7.0f;
    constexpr float HALO_RADIUS = 22.0f;
    constexpr int TRAIL_POINTS = 10;
    constexpr int START_BALLS = 2;
    constexpr int MAX_BALLS = 16;
    constexpr float SERVE_SECONDS = 20.0f;
    // Pixels a second, growing by the base speed every RAMP_SECONDS.
    constexpr float BASE_SPEED = 240.0f;
    constexpr float MAX_SPEED = 640.0f;
    constexpr float RAMP_SECONDS = 100.0f;
    // No substep moves a ball or a paddle tip further than this, so neither
    // jumps over the other.
    constexpr float SUBSTEP_PIXELS = 4.0f;
    constexpr int MAX_SUBSTEPS = 48;
    constexpr float MAX_DT = 0.05f;
    // How much of the paddle's own speed it gives the ball.
    constexpr float SPIN_SHARE = 0.6f;
    // Between the rows and the columns of knobs run lanes with nothing in
    // them: a ball flying straight along one would never meet a paddle.
    // sin(12 degrees): the least a ball crosses each axis.
    constexpr float MIN_AXIS = 0.2079f;
    // At least this much of a sent back ball goes away from the core.
    constexpr float MIN_OUTWARD = 0.25f;
    // Radians either way a sent back ball may stray from a clean bounce.
    constexpr float SCATTER = 0.12f;

    constexpr int ROOT = 48;
    constexpr int SCALE[] = {0, 3, 5, 7, 10};
    constexpr int SCALE_SIZE = sizeof(SCALE) / sizeof(SCALE[0]);
    constexpr int CORE_NOTE = ROOT - 12;
    constexpr int CORE_VELOCITY = 110;
    constexpr float PADDLE_GATE = 0.15f;
    constexpr float CORE_GATE = 0.3f;

    constexpr int BEST_COUNT = 5;
    constexpr float SAVE_DELAY = 1.0f;

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 TEXT(0.96f, 0.96f, 0.96f, 1.0f);
    const osg::Vec4 DIM(0.30f, 0.31f, 0.34f, 1.0f);
    const osg::Vec4 BALL(1.0f, 0.86f, 0.58f, 1.0f);
    const osg::Vec4 HURT(1.0f, 0.25f, 0.2f, 1.0f);
    const osg::Vec4 GREEN(0.30f, 0.85f, 0.45f, 1.0f);
    const osg::Vec4 AMBER(0.95f, 0.70f, 0.25f, 1.0f);
    const osg::Vec4 CYAN(0.30f, 0.80f, 0.95f, 1.0f);
    const osg::Vec4 RED(0.95f, 0.30f, 0.25f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);
    const osg::Vec4 OUTSIDE(0.015f, 0.016f, 0.024f, 1.0f);
    const osg::Vec4 ARENA(0.035f, 0.038f, 0.058f, 1.0f);
    const osg::Vec4 WALL(0.20f, 0.22f, 0.28f, 1.0f);
    const osg::Vec4 BAND(0.0f, 0.0f, 0.0f, 0.75f);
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

    KeyState keyState(const Input &input, int key)
    {
        return key >= 0 && key < karl::sdk::KEYS ? input.key[key] : KeyState::IDLE;
    }

    float dot(const osg::Vec2 &a, const osg::Vec2 &b)
    {
        return a.x() * b.x() + a.y() * b.y();
    }

    osg::Vec3 flat(const osg::Vec2 &v)
    {
        return osg::Vec3(v.x(), v.y(), 0);
    }

    // The point at `angle` (radians, anticlockwise from 3 o'clock) on a
    // circle of `radius` around `center`.
    osg::Vec2 around(const osg::Vec2 &center, float angle, float radius)
    {
        return center + osg::Vec2(std::cos(angle), std::sin(angle)) * radius;
    }

    // Tilts a direction off the knob lanes, keeping its signs.
    osg::Vec2 offTheLanes(osg::Vec2 direction)
    {
        const float other = std::sqrt(1 - MIN_AXIS * MIN_AXIS);
        if (std::abs(direction.x()) < MIN_AXIS)
        {
            direction = osg::Vec2(std::copysign(MIN_AXIS, direction.x()), std::copysign(other, direction.y()));
        }
        if (std::abs(direction.y()) < MIN_AXIS)
        {
            direction = osg::Vec2(std::copysign(other, direction.x()), std::copysign(MIN_AXIS, direction.y()));
        }
        return direction;
    }

    osg::Vec2 reflected(const osg::Vec2 &v, const osg::Vec2 &normal)
    {
        return v - normal * (2 * dot(v, normal));
    }

    void band(Mesh &mesh, const osg::Vec2 &center, float inner, float outer, float from, float to,
              const osg::Vec4 &color)
    {
        const int segments = std::max(2, static_cast<int>(SEGMENTS * (to - from) / TWO_PI));
        for (int s = 0; s < segments; s++)
        {
            const float a0 = from + (to - from) * s / segments;
            const float a1 = from + (to - from) * (s + 1) / segments;
            const osg::Vec3 i0 = flat(around(center, a0, inner)), o0 = flat(around(center, a0, outer));
            const osg::Vec3 i1 = flat(around(center, a1, inner)), o1 = flat(around(center, a1, outer));
            mesh.add(i0, color);
            mesh.add(o0, color);
            mesh.add(o1, color);
            mesh.add(i0, color);
            mesh.add(o1, color);
            mesh.add(i1, color);
        }
    }

    // Brightest in the middle, fading out to the rim: on the additive mesh,
    // a glow.
    void glowDisc(Mesh &mesh, const osg::Vec2 &center, float radius, const osg::Vec4 &middle, const osg::Vec4 &rim)
    {
        constexpr int DISC_SEGMENTS = 20;
        for (int s = 0; s < DISC_SEGMENTS; s++)
        {
            mesh.add(flat(center), middle);
            mesh.add(flat(around(center, TWO_PI * s / DISC_SEGMENTS, radius)), rim);
            mesh.add(flat(around(center, TWO_PI * (s + 1) / DISC_SEGMENTS, radius)), rim);
        }
    }

    void circle(Mesh &lines, const osg::Vec2 &center, float radius, const osg::Vec4 &color)
    {
        for (int s = 0; s < SEGMENTS; s++)
        {
            lines.add(flat(around(center, TWO_PI * s / SEGMENTS, radius)), color);
            lines.add(flat(around(center, TWO_PI * (s + 1) / SEGMENTS, radius)), color);
        }
    }

    void rectangle(Mesh &mesh, float x0, float y0, float x1, float y1, const osg::Vec4 &color)
    {
        for (const auto &v : {osg::Vec3(x0, y0, 0), osg::Vec3(x1, y0, 0), osg::Vec3(x1, y1, 0),
                              osg::Vec3(x0, y0, 0), osg::Vec3(x1, y1, 0), osg::Vec3(x0, y1, 0)})
        {
            mesh.add(v, color);
        }
    }

    std::string modeName(Mode mode)
    {
        return mode == Mode::ENDLESS ? "endless" : "survival";
    }

    std::string upper(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c)
                       { return static_cast<char>(std::toupper(c)); });
        return text;
    }

    // A title, then "C2  31" for each score, as many as there are columns.
    std::vector<std::string> entries(const std::string &title, const std::vector<Score> &scores, size_t columns)
    {
        std::vector<std::string> list{title};
        for (size_t i = 0; i < scores.size() && list.size() < columns; i++)
        {
            list.push_back(scores[i].name + "  " + std::to_string(scores[i].hits));
        }
        return list;
    }

    void claim(const karl::sdk::Host *host, Key &key)
    {
        key.key = karl::sdk::configKey(host, key.role);
        if (key.key < 0)
        {
            key.key = host->keyIndex(host, karl::sdk::Edge::TOP, key.fallbackSlot);
        }
        host->claimKey(host, key.key, key.span);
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

Paddles::Paddles(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group), _random(std::random_device{}())
{
    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    // Every knob over the surface is a player.
    int rows = 0;
    for (int row = 0; row < 4; row++)
    {
        for (int col = 0; col < 6; col++)
        {
            Core core;
            core.encoder = host->encoderIndex(host, row, col);
            if (core.encoder < 0 || !host->encoderCenter(host, core.encoder, &core.x, &core.y))
            {
                continue;
            }
            if (core.x < 0 || core.y < 0 || core.x > host->width || core.y > host->height)
            {
                continue;
            }
            core.row = row;
            core.col = col;
            core.name = std::string(1, static_cast<char>('A' + col)) + std::to_string(row + 1);
            rows = std::max(rows, row + 1);
            _cores.push_back(core);
        }
    }
    if (_cores.empty())
    {
        host->log(host, "Paddles needs a surface over at least one knob: give it the whole page.");
        return;
    }
    // Up the scale from the bottom left, three steps a row, so neighbours
    // sound apart. Colors scattered round the wheel so neighbours differ.
    for (size_t i = 0; i < _cores.size(); i++)
    {
        Core &core = _cores[i];
        const int index = core.col + 3 * (rows - 1 - core.row);
        core.note = std::clamp(ROOT + 12 * (index / SCALE_SIZE) + SCALE[index % SCALE_SIZE], 0, 127);
        const float hue = std::fmod(static_cast<float>(core.row * 6 + core.col) * 0.381966f, 1.0f);
        core.color = hsv(hue, 0.6f, 1.0f);
        host->claimEncoder(host, core.encoder);
    }
    _ready = true;
    load();

    // "keys": {"start": [...], ...}, as the configurator places them; the
    // top row from the left otherwise (the bottom row is the page links).
    claim(host, _start);
    claim(host, _more);
    claim(host, _reset);
    claim(host, _modeKey);

    host->showEncoderBackground(host, false);
    buildArena();
    buildOverlay();
    draw();
    refreshTexts();
    refreshKeys();
}

Paddles::~Paddles()
{
    noteOffAll();
    if (_dirty)
    {
        save();
    }
}

void Paddles::buildArena()
{
    _left = std::min(SIDE_STRIP, _host->width / 4);
    _right = _host->width - _left;
    _bottom = std::min(EDGE_BAR, _host->height / 4);
    _top = _host->height - _bottom;

    Mesh background;
    background.create(GL_TRIANGLES);
    rectangle(background, 0, 0, _host->width, _host->height, OUTSIDE);
    rectangle(background, _left, _bottom, _right, _top, ARENA);
    background.commit();
    auto backdrop = new osg::Geode;
    backdrop->addDrawable(background.geometry);
    _scene->addChild(backdrop);

    // The gaps between knob rows and columns: balls are served where four
    // knobs meet, and the text goes in the lanes between rows.
    std::vector<float> xs, ys;
    for (const Core &core : _cores)
    {
        xs.push_back(core.x);
        ys.push_back(core.y);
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
    _columns = xs;
    for (size_t i = 0; i + 1 < xs.size(); i++)
    {
        for (size_t j = 0; j + 1 < ys.size(); j++)
        {
            _serves.push_back(osg::Vec2((xs[i] + xs[i + 1]) / 2, (ys[j] + ys[j + 1]) / 2));
        }
    }
    if (_serves.empty())
    {
        _serves.push_back(osg::Vec2((_left + _right) / 2, (_bottom + _top) / 2));
    }
    for (size_t j = ys.size(); j-- > 1;)
    {
        _bands.push_back((ys[j] + ys[j - 1]) / 2);
    }
    // Fewer than four rows: the lines stack over the arena instead.
    const float fallbacks[] = {0.75f, 0.5f, 0.25f};
    for (size_t i = _bands.size(); i < 3; i++)
    {
        _bands.push_back(_bottom + (_top - _bottom) * fallbacks[i]);
    }

    auto geode = new osg::Geode;
    _lines.create(GL_LINES);
    _lines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(1.5f));
    _solid.create(GL_TRIANGLES);
    geode->addDrawable(_lines.geometry);
    geode->addDrawable(_solid.geometry);
    _scene->addChild(geode);

    // Light adds up: balls, trails and sparks glow where they overlap.
    auto glow = new osg::Geode;
    glow->getOrCreateStateSet()->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE));
    _glow.create(GL_TRIANGLES);
    _sparkLines.create(GL_LINES);
    _sparkLines.geometry->getOrCreateStateSet()->setAttributeAndModes(new osg::LineWidth(2.0f));
    glow->addDrawable(_glow.geometry);
    glow->addDrawable(_sparkLines.geometry);
    _scene->addChild(glow);

    for (Core &core : _cores)
    {
        core.label = _host->makeText(_host, "", LABEL_SIZE, karl::sdk::Font::BOLD);
        core.label->setAlignment(osgText::Text::CENTER_CENTER);
        core.label->setPosition(flat(around(osg::Vec2(core.x, core.y), LABEL_ANGLE, LABEL_RADIUS)));
        _scene->addChild(core.label);
    }

    _status = _host->makeText(_host, "", STATUS_SIZE, karl::sdk::Font::BOLD);
    _status->setAlignment(osgText::Text::CENTER_CENTER);
    _status->setColor(TITLE);
    _status->setPosition(osg::Vec3(_host->width / 2, _bands[1], 0));
    _scene->addChild(_status);
}

// Between rounds: three dark lanes between the knob rows. The middle one,
// which no copper crosses, holds the headline and a line under it. The
// copper's verticals cross the top and bottom lanes between the knob
// columns, so those hold one short entry per column, each between two
// verticals: the round's ranking above, the best scores below.
void Paddles::buildOverlay()
{
    _overlay = new osg::Group;
    auto text = [&](float size, float x, float y)
    {
        osg::ref_ptr<osgText::Text> made = _host->makeText(_host, "", size, karl::sdk::Font::BOLD);
        made->setAlignment(osgText::Text::CENTER_CENTER);
        made->setPosition(osg::Vec3(x, y, 0));
        _overlay->addChild(made);
        return made;
    };
    auto backdrop = [&](float y)
    {
        Mesh lane;
        lane.create(GL_TRIANGLES);
        rectangle(lane, _left, y - BAND_HEIGHT / 2, _right, y + BAND_HEIGHT / 2, BAND);
        lane.commit();
        osg::ref_ptr<osg::Geode> geode = new osg::Geode;
        geode->addDrawable(lane.geometry);
        _overlay->addChild(geode);
        return geode;
    };
    auto lane = [&](float y)
    {
        Lane made;
        made.backdrop = backdrop(y);
        for (float x : _columns)
        {
            made.cells.push_back(text(LINE_SIZE, x, y));
        }
        made.shown.resize(made.cells.size());
        return made;
    };
    _resultsLane = lane(_bands[0]);
    backdrop(_bands[1]);
    _headline = text(HEADLINE_SIZE, _host->width / 2, _bands[1] + HEADLINE_RISE);
    _subline = text(LINE_SIZE, _host->width / 2, _bands[1] - SUBLINE_DROP);
    _subline->setColor(TITLE);
    _bestLane = lane(_bands[2]);
    _scene->addChild(_overlay);
}

// One entry per column, left to right; a lane with nothing to say hides.
void Paddles::fillLane(Lane &lane, const std::vector<std::string> &entries)
{
    for (size_t i = 0; i < lane.cells.size(); i++)
    {
        setText(lane.cells[i].get(), lane.shown[i], i < entries.size() ? entries[i] : "");
    }
    lane.backdrop->setNodeMask(entries.empty() ? 0u : ~0u);
}

void Paddles::frame(const Input &input, float dt)
{
    if (!_ready)
    {
        return;
    }
    dt = std::clamp(dt, 0.0f, MAX_DT);
    readKnobs(input, dt);
    handleKeys(input);

    if (_phase == Phase::PLAYING)
    {
        _elapsed += dt;
        _sinceServe += dt;
        if (_sinceServe >= SERVE_SECONDS)
        {
            _sinceServe = 0;
            serve();
        }
        float swing = 0;
        for (const Core &core : _cores)
        {
            swing = std::max(swing, std::abs(core.turned) * PADDLE_OUTER);
        }
        const float travel = std::max(ballSpeed() * dt, swing);
        const int substeps = std::clamp(static_cast<int>(std::ceil(travel / SUBSTEP_PIXELS)), 1, MAX_SUBSTEPS);
        for (int s = 0; s < substeps && _phase == Phase::PLAYING; s++)
        {
            step(dt / substeps, s, substeps);
        }
        if (_phase == Phase::PLAYING && _roundMode == Mode::SURVIVAL)
        {
            const int left = alive();
            if (left == 0 || (_players >= 2 && left <= 1))
            {
                endRound();
            }
        }
    }

    for (Core &core : _cores)
    {
        core.paddle = std::isnan(core.knob) ? 0 : core.knob;
        core.paddleFlash = std::max(0.0f, core.paddleFlash - dt * 4.0f);
        core.coreFlash = std::max(0.0f, core.coreFlash - dt * 2.5f);
    }
    for (Ball &ball : _balls)
    {
        ball.born += dt;
        ball.trail.push_front(ball.position);
        while (ball.trail.size() > TRAIL_POINTS)
        {
            ball.trail.pop_back();
        }
    }
    for (Spark &spark : _sparks)
    {
        spark.position += spark.velocity * dt;
        spark.velocity *= std::max(0.0f, 1.0f - 2.5f * dt);
        spark.life -= dt * 2.0f;
    }
    _sparks.erase(std::remove_if(_sparks.begin(), _sparks.end(), [](const Spark &spark)
                                 { return spark.life <= 0; }),
                  _sparks.end());

    draw();
    refreshTexts();
    refreshKeys();
}

void Paddles::readKnobs(const Input &input, float dt)
{
    for (Core &core : _cores)
    {
        core.turned = 0;
        const int angle = input.angle[core.encoder];
        if (angle < 0)
        {
            continue;
        }
        // The paddle sits at the knob's angle, as the knob turns it:
        // clockwise lowers the angle and swings the paddle clockwise.
        const float knob = angle * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(core.knob))
        {
            core.knob = core.paddle = core.paddleFrom = knob;
            continue;
        }
        core.turned = std::remainder(knob - core.knob, TWO_PI);
        core.paddleFrom = core.knob;
        core.knob = knob;
        // Smoothed over a couple of frames, so jitter gives no spin.
        const float speed = dt > 0 ? core.turned / dt : 0;
        core.spin += (speed - core.spin) * 0.5f;
    }
}

void Paddles::handleKeys(const Input &input)
{
    _alt = input.alt;
    if (keyState(input, _start.key) == KeyState::PUSHED)
    {
        if (_phase == Phase::PLAYING)
        {
            endRound();
        }
        else
        {
            startRound();
        }
    }
    if (keyState(input, _more.key) == KeyState::PUSHED && _phase == Phase::PLAYING)
    {
        serve();
    }
    if (keyState(input, _reset.key) == KeyState::PUSHED)
    {
        if (input.alt)
        {
            _bestSurvival.clear();
            _bestEndless.clear();
            markDirty();
        }
        reset();
    }
    if (keyState(input, _modeKey.key) == KeyState::PUSHED)
    {
        _mode = _mode == Mode::SURVIVAL ? Mode::ENDLESS : Mode::SURVIVAL;
        markDirty();
    }
}

void Paddles::startRound()
{
    _roundMode = _mode;
    // Players are the knobs that have been read; on a KARL that reads none
    // yet, every knob.
    const bool anyRead = std::any_of(_cores.begin(), _cores.end(), [](const Core &core)
                                     { return !std::isnan(core.knob); });
    _players = 0;
    for (Core &core : _cores)
    {
        core.playing = !anyRead || !std::isnan(core.knob);
        core.out = false;
        core.outOrder = 0;
        core.lives = _config.lives;
        core.hits = 0;
        _players += core.playing ? 1 : 0;
    }
    _outCount = 0;
    _elapsed = 0;
    _sinceServe = 0;
    _results.clear();
    _balls.clear();
    _phase = Phase::PLAYING;
    for (int i = 0; i < START_BALLS; i++)
    {
        serve();
    }
}

void Paddles::endRound()
{
    _phase = Phase::OVER;
    _balls.clear();
    _results = ranking();
    std::vector<Score> &best = bestOf(_roundMode);
    for (const Score &score : _results)
    {
        if (score.hits > 0)
        {
            best.push_back(score);
        }
    }
    std::stable_sort(best.begin(), best.end(), [](const Score &a, const Score &b)
                     { return a.hits > b.hits; });
    if (best.size() > BEST_COUNT)
    {
        best.resize(BEST_COUNT);
    }
    markDirty();
}

void Paddles::reset()
{
    _phase = Phase::IDLE;
    _balls.clear();
    _results.clear();
    for (Core &core : _cores)
    {
        core.playing = false;
        core.out = false;
        core.hits = 0;
    }
}

void Paddles::serve()
{
    if (_balls.size() >= MAX_BALLS)
    {
        return;
    }
    std::uniform_int_distribution<size_t> where(0, _serves.size() - 1);
    std::uniform_real_distribution<float> heading(0, TWO_PI);
    const float angle = heading(_random);
    Ball ball;
    ball.position = _serves[where(_random)];
    ball.direction = offTheLanes(osg::Vec2(std::cos(angle), std::sin(angle)));
    _balls.push_back(ball);
}

float Paddles::ballSpeed() const
{
    return std::min(MAX_SPEED, BASE_SPEED * (1.0f + _elapsed / RAMP_SECONDS));
}

int Paddles::alive() const
{
    return static_cast<int>(std::count_if(_cores.begin(), _cores.end(), [](const Core &core)
                                          { return core.playing && !core.out; }));
}

void Paddles::step(float dt, int substep, int substeps)
{
    for (Core &core : _cores)
    {
        core.paddle = core.paddleFrom + core.turned * (substep + 1) / substeps;
    }
    const float speed = ballSpeed();
    for (Ball &ball : _balls)
    {
        ball.position += ball.direction * (speed * dt);
        bounceOffWalls(ball);
        for (Core &core : _cores)
        {
            collide(ball, core);
        }
    }
}

void Paddles::bounceOffWalls(Ball &ball)
{
    osg::Vec2 &p = ball.position;
    osg::Vec2 &d = ball.direction;
    if (p.x() < _left + BALL_RADIUS)
    {
        p.x() = _left + BALL_RADIUS;
        d.x() = std::abs(d.x());
    }
    if (p.x() > _right - BALL_RADIUS)
    {
        p.x() = _right - BALL_RADIUS;
        d.x() = -std::abs(d.x());
    }
    if (p.y() < _bottom + BALL_RADIUS)
    {
        p.y() = _bottom + BALL_RADIUS;
        d.y() = std::abs(d.y());
    }
    if (p.y() > _top - BALL_RADIUS)
    {
        p.y() = _top - BALL_RADIUS;
        d.y() = -std::abs(d.y());
    }
}

// Paddles only stop balls coming in: one that leaves its core (after a hit)
// passes out through its own paddle. A core that is out lets balls fly over.
void Paddles::collide(Ball &ball, Core &core)
{
    if (!core.playing || core.out)
    {
        return;
    }
    const osg::Vec2 offset = ball.position - osg::Vec2(core.x, core.y);
    const float distance = offset.length();
    if (distance >= PADDLE_OUTER + BALL_RADIUS || distance < 0.001f)
    {
        return;
    }
    const osg::Vec2 normal = offset / distance;
    if (dot(ball.direction, normal) >= 0)
    {
        return;
    }
    const float impact = std::atan2(normal.y(), normal.x());
    const float off = std::abs(std::remainder(impact - core.paddle, TWO_PI));
    if (distance > PADDLE_INNER && off <= PADDLE_HALF_ARC + BALL_RADIUS / PADDLE_RADIUS)
    {
        deflect(ball, core, normal);
        return;
    }
    if (distance < CORE_RADIUS + BALL_RADIUS)
    {
        hitCore(ball, core, normal);
    }
}

void Paddles::deflect(Ball &ball, Core &core, const osg::Vec2 &normal)
{
    const float speed = ballSpeed();
    const float headOn = -dot(ball.direction, normal);
    // Off the arc, plus a share of the paddle's swing along it.
    osg::Vec2 velocity = reflected(ball.direction * speed, normal);
    const osg::Vec2 along(-normal.y(), normal.x());
    const float kick = std::clamp(core.spin * PADDLE_RADIUS * SPIN_SHARE, -0.8f * speed, 0.8f * speed);
    velocity += along * kick;
    // A little scatter, so a still paddle facing a wall cannot rally the
    // same ball for ever.
    std::uniform_real_distribution<float> scatter(-SCATTER, SCATTER);
    const float turn = std::atan2(velocity.y(), velocity.x()) + scatter(_random);
    osg::Vec2 direction(std::cos(turn), std::sin(turn));
    const float outward = dot(direction, normal);
    if (outward < MIN_OUTWARD)
    {
        direction += normal * (MIN_OUTWARD - outward);
        direction.normalize();
    }
    ball.direction = offTheLanes(direction);
    ball.position = osg::Vec2(core.x, core.y) + normal * (PADDLE_OUTER + BALL_RADIUS + 0.5f);

    core.hits++;
    core.paddleFlash = 1.0f;
    // Louder as the balls speed up, and for a hit straight on.
    const float fast = (speed - BASE_SPEED) / (MAX_SPEED - BASE_SPEED);
    const int velocityOut = static_cast<int>(40 + 60 * fast + 27 * headOn);
    play(core.note, std::clamp(velocityOut, 1, 127), PADDLE_GATE);
    burst(osg::Vec2(core.x, core.y) + normal * PADDLE_OUTER, normal, core.color, 10, 170);
}

void Paddles::hitCore(Ball &ball, Core &core, const osg::Vec2 &normal)
{
    ball.direction = offTheLanes(reflected(ball.direction, normal));
    ball.position = osg::Vec2(core.x, core.y) + normal * (CORE_RADIUS + BALL_RADIUS + 0.5f);
    core.coreFlash = 1.0f;
    play(CORE_NOTE, CORE_VELOCITY, CORE_GATE);
    const osg::Vec2 at = osg::Vec2(core.x, core.y) + normal * CORE_RING_OUTER;
    if (_roundMode == Mode::ENDLESS)
    {
        core.hits = std::max(0, core.hits - 1);
        burst(at, normal, HURT, 14, 200);
        return;
    }
    core.lives--;
    if (core.lives > 0)
    {
        burst(at, normal, HURT, 14, 200);
        return;
    }
    core.out = true;
    core.outOrder = ++_outCount;
    for (int i = 0; i < 4; i++)
    {
        const float angle = TWO_PI * i / 4;
        const osg::Vec2 n(std::cos(angle), std::sin(angle));
        burst(osg::Vec2(core.x, core.y) + n * CORE_RING_OUTER, n, mix(core.color, HURT, 0.5f), 10, 260);
    }
}

void Paddles::burst(const osg::Vec2 &at, const osg::Vec2 &normal, const osg::Vec4 &color, int count, float speed)
{
    std::uniform_real_distribution<float> spread(-1.1f, 1.1f), pace(0.4f, 1.0f), life(0.6f, 1.0f);
    const float base = std::atan2(normal.y(), normal.x());
    for (int i = 0; i < count; i++)
    {
        const float angle = base + spread(_random);
        _sparks.push_back({at, osg::Vec2(std::cos(angle), std::sin(angle)) * (speed * pace(_random)), life(_random),
                           mix(color, WHITE, 0.3f)});
    }
}

void Paddles::play(int note, int velocity, float seconds)
{
    // The same note again: its off first, so the new one is a new attack.
    for (auto gate = _gates.begin(); gate != _gates.end(); ++gate)
    {
        if (gate->note == note)
        {
            _host->sendNote(_host, _config.port, _config.channel, note, 0);
            _gates.erase(gate);
            break;
        }
    }
    _host->sendNote(_host, _config.port, _config.channel, note, velocity);
    _gates.push_back({note, seconds});
}

void Paddles::noteOffAll()
{
    for (const Gate &gate : _gates)
    {
        _host->sendNote(_host, _config.port, _config.channel, gate.note, 0);
    }
    _gates.clear();
}

// The notes end and the scores save whatever page shows.
void Paddles::tick(float dt)
{
    if (!_ready)
    {
        return;
    }
    for (Gate &gate : _gates)
    {
        gate.left -= dt;
        if (gate.left <= 0)
        {
            _host->sendNote(_host, _config.port, _config.channel, gate.note, 0);
        }
    }
    _gates.erase(std::remove_if(_gates.begin(), _gates.end(), [](const Gate &gate)
                                { return gate.left <= 0; }),
                 _gates.end());
    if (_dirty)
    {
        _saveIn -= dt;
        if (_saveIn <= 0)
        {
            save();
        }
    }
}

// Survival: the last standing first, then the later out. Endless: by hits.
std::vector<Score> Paddles::ranking() const
{
    std::vector<const Core *> players;
    for (const Core &core : _cores)
    {
        if (core.playing)
        {
            players.push_back(&core);
        }
    }
    const bool survival = _roundMode == Mode::SURVIVAL;
    std::stable_sort(players.begin(), players.end(), [survival](const Core *a, const Core *b)
                     {
                         if (survival)
                         {
                             const int outA = a->out ? a->outOrder : INT_MAX;
                             const int outB = b->out ? b->outOrder : INT_MAX;
                             if (outA != outB)
                             {
                                 return outA > outB;
                             }
                         }
                         return a->hits > b->hits; });
    std::vector<Score> scores;
    for (const Core *core : players)
    {
        scores.push_back({core->name, core->hits});
    }
    return scores;
}

std::vector<Score> &Paddles::bestOf(Mode mode)
{
    return mode == Mode::ENDLESS ? _bestEndless : _bestSurvival;
}

std::vector<std::string> Paddles::bestEntries()
{
    const Mode mode = _phase == Phase::OVER ? _roundMode : _mode;
    std::vector<std::string> list = entries("BEST " + upper(modeName(mode)), bestOf(mode), _columns.size());
    if (list.size() == 1)
    {
        list.push_back("NONE YET");
    }
    return list;
}

void Paddles::markDirty()
{
    _dirty = true;
    _saveIn = SAVE_DELAY;
}

std::string Paddles::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void Paddles::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Paddles: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    _mode = data.value("mode", std::string()) == "endless" ? Mode::ENDLESS : Mode::SURVIVAL;
    auto read = [&](const char *key, std::vector<Score> &best)
    {
        if (!data.contains(key) || !data[key].is_array())
        {
            return;
        }
        for (const auto &entry : data[key])
        {
            if (entry.is_object() && best.size() < BEST_COUNT)
            {
                best.push_back({entry.value("knob", std::string("?")), std::max(0, entry.value("hits", 0))});
            }
        }
    };
    read("survival", _bestSurvival);
    read("endless", _bestEndless);
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// scores rather than half of these.
void Paddles::save()
{
    _dirty = false;
    auto write = [](const std::vector<Score> &best)
    {
        nlohmann::json list = nlohmann::json::array();
        for (const Score &score : best)
        {
            list.push_back({{"knob", score.name}, {"hits", score.hits}});
        }
        return list;
    };
    const nlohmann::json data = {{"version", 1},
                                 {"mode", modeName(_mode)},
                                 {"survival", write(_bestSurvival)},
                                 {"endless", write(_bestEndless)}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Paddles: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Paddles: could not save " + path + ": " + error.message()).c_str());
    }
}

void Paddles::draw()
{
    _lines.clear();
    _solid.clear();
    _glow.clear();
    _sparkLines.clear();

    _lines.add(osg::Vec3(_left, _bottom, 0), WALL);
    _lines.add(osg::Vec3(_right, _bottom, 0), WALL);
    _lines.add(osg::Vec3(_right, _bottom, 0), WALL);
    _lines.add(osg::Vec3(_right, _top, 0), WALL);
    _lines.add(osg::Vec3(_right, _top, 0), WALL);
    _lines.add(osg::Vec3(_left, _top, 0), WALL);
    _lines.add(osg::Vec3(_left, _top, 0), WALL);
    _lines.add(osg::Vec3(_left, _bottom, 0), WALL);

    for (const Core &core : _cores)
    {
        const osg::Vec2 center(core.x, core.y);
        // Between rounds every knob shows its paddle, to try it.
        const bool guarding = _phase == Phase::IDLE || (core.playing && !core.out);
        if (!guarding)
        {
            circle(_lines, center, CORE_RING_INNER, faded(DIM, 0.35f));
            continue;
        }

        circle(_lines, center, PADDLE_RADIUS, faded(core.color, 0.12f));
        band(_solid, center, CORE_RING_INNER, CORE_RING_OUTER, 0, TWO_PI,
             mix(faded(core.color, 0.55f), HURT, core.coreFlash));
        if (core.coreFlash > 0)
        {
            band(_glow, center, CORE_RING_OUTER, CORE_RING_OUTER + 16 * core.coreFlash, 0, TWO_PI,
                 faded(HURT, 0.5f * core.coreFlash));
        }

        const float from = core.paddle - PADDLE_HALF_ARC, to = core.paddle + PADDLE_HALF_ARC;
        const osg::Vec4 paddle = mix(core.color, WHITE, core.paddleFlash * 0.8f);
        band(_glow, center, PADDLE_INNER - 4, PADDLE_OUTER + 4, from - 0.05f, to + 0.05f,
             faded(core.color, 0.18f + 0.3f * core.paddleFlash));
        band(_solid, center, PADDLE_INNER, PADDLE_OUTER, from, to, paddle);

        // Lives, centred above the knob.
        if (_phase != Phase::IDLE && _roundMode == Mode::SURVIVAL)
        {
            for (int i = 0; i < _config.lives; i++)
            {
                const float angle = PI / 2 + (i - (_config.lives - 1) / 2.0f) * PIP_SPACING;
                const osg::Vec4 pip = i < core.lives ? core.color : faded(DIM, 0.6f);
                glowDisc(_solid, around(center, angle, PIP_RADIUS), PIP_SIZE, pip, pip);
            }
        }
    }

    const float speed = ballSpeed();
    for (const Ball &ball : _balls)
    {
        // A short tail, thinning and fading, along the last frames.
        auto point = [&ball](size_t i)
        { return i == 0 ? ball.position : ball.trail[i - 1]; };
        for (size_t i = 0; i < ball.trail.size(); i++)
        {
            const osg::Vec2 p0 = point(i), p1 = point(i + 1);
            const osg::Vec2 segment = p1 - p0;
            if (segment.length() < 0.01f)
            {
                continue;
            }
            const osg::Vec2 side = osg::Vec2(-segment.y(), segment.x()) / segment.length();
            const float f0 = 1.0f - static_cast<float>(i) / TRAIL_POINTS;
            const float f1 = 1.0f - static_cast<float>(i + 1) / TRAIL_POINTS;
            const osg::Vec4 c0 = faded(BALL, 0.45f * f0), c1 = faded(BALL, 0.45f * f1);
            const osg::Vec3 a0 = flat(p0 + side * (BALL_RADIUS * 0.9f * f0));
            const osg::Vec3 b0 = flat(p0 - side * (BALL_RADIUS * 0.9f * f0));
            const osg::Vec3 a1 = flat(p1 + side * (BALL_RADIUS * 0.9f * f1));
            const osg::Vec3 b1 = flat(p1 - side * (BALL_RADIUS * 0.9f * f1));
            _glow.add(a0, c0);
            _glow.add(b0, c0);
            _glow.add(b1, c1);
            _glow.add(a0, c0);
            _glow.add(b1, c1);
            _glow.add(a1, c1);
        }
        // Grows in when served, and burns hotter as the round speeds up.
        const float grown = std::min(1.0f, ball.born * 3.0f);
        const float heat = (speed - BASE_SPEED) / (MAX_SPEED - BASE_SPEED);
        const osg::Vec4 color = mix(BALL, HURT, heat * 0.6f);
        glowDisc(_glow, ball.position, HALO_RADIUS * grown, faded(color, 0.35f), faded(color, 0));
        glowDisc(_glow, ball.position, BALL_RADIUS * grown, WHITE, faded(color, 0.9f));
    }

    for (const Spark &spark : _sparks)
    {
        _sparkLines.add(flat(spark.position), faded(spark.color, spark.life));
        _sparkLines.add(flat(spark.position - spark.velocity * 0.04f), faded(spark.color, 0));
    }

    _lines.commit();
    _solid.commit();
    _glow.commit();
    _sparkLines.commit();
}

void Paddles::setText(osgText::Text *text, std::string &shown, const std::string &value)
{
    if (value == shown)
    {
        return;
    }
    shown = value;
    text->setText(value, osgText::String::ENCODING_UTF8);
}

void Paddles::refreshTexts()
{
    // Between rounds a knob shows its name, in a round its hits.
    for (Core &core : _cores)
    {
        std::string label = core.name;
        if (_phase != Phase::IDLE)
        {
            label = core.playing ? std::to_string(core.hits) : "";
        }
        setText(core.label.get(), core.shownLabel, label);
        core.label->setColor(_phase != Phase::IDLE && core.out ? DIM : core.color);
    }

    _overlay->setNodeMask(_phase == Phase::PLAYING ? 0u : ~0u);
    std::string status;
    if (_phase == Phase::PLAYING)
    {
        const int seconds = static_cast<int>(_elapsed);
        const std::string clock = std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "") +
                                  std::to_string(seconds % 60);
        status = upper(modeName(_roundMode)) + "   " + std::to_string(_balls.size()) +
                 (_balls.size() == 1 ? " BALL   " : " BALLS   ") + clock;
        if (_roundMode == Mode::SURVIVAL)
        {
            status += "   " + std::to_string(alive()) + " LEFT";
        }
    }
    setText(_status.get(), _shownStatus, status);
    if (_phase == Phase::PLAYING)
    {
        return;
    }

    fillLane(_bestLane, bestEntries());
    if (_phase == Phase::IDLE)
    {
        _headline->setColor(TEXT);
        setText(_headline.get(), _shownHeadline, "PADDLES");
        setText(_subline.get(), _shownSubline, "TURN YOUR KNOB TO GUARD YOUR CORE.   PRESS START TO PLAY.");
        fillLane(_resultsLane, {});
        return;
    }
    std::string headline = "ROUND OVER";
    if (!_results.empty())
    {
        const Score &winner = _results.front();
        headline = winner.name + " WINS WITH " + std::to_string(winner.hits) + (winner.hits == 1 ? " HIT" : " HITS");
        for (const Core &core : _cores)
        {
            if (core.name == winner.name)
            {
                _headline->setColor(core.color);
            }
        }
    }
    setText(_headline.get(), _shownHeadline, headline);
    setText(_subline.get(), _shownSubline,
            _roundMode == Mode::SURVIVAL ? "LAST CORE STANDING.   NEW ROUND TO PLAY AGAIN."
                                         : "MOST HITS.   NEW ROUND TO PLAY AGAIN.");
    fillLane(_resultsLane, entries("THIS ROUND", _results, _columns.size()));
}

void Paddles::refreshKeys()
{
    const bool playing = _phase == Phase::PLAYING;
    setKeyLabel(_start, playing ? "END ROUND" : _phase == Phase::OVER ? "NEW ROUND" : "START");
    setKeyColor(_start, rgb(playing ? AMBER : GREEN));
    setKeyLabel(_more, playing ? "BALLS " + std::to_string(_balls.size()) + " +" : "BALLS +");
    setKeyColor(_more, rgb(playing && _balls.size() < MAX_BALLS ? WHITE : IDLE_KEY));
    setKeyLabel(_reset, _alt ? "CLEAR BEST" : "RESET");
    setKeyColor(_reset, rgb(_alt ? RED : IDLE_KEY));
    setKeyLabel(_modeKey, _mode == Mode::ENDLESS ? "ENDLESS" : "SURVIVAL");
    setKeyColor(_modeKey, rgb(_mode == Mode::ENDLESS ? CYAN : AMBER));
}

void Paddles::setKeyLabel(Key &key, const std::string &label)
{
    if (label == key.shownLabel)
    {
        return;
    }
    key.shownLabel = label;
    _host->setLabel(_host, key.key, label.c_str());
}

// Only on a change: a key's color is also its LED.
void Paddles::setKeyColor(Key &key, karl::sdk::Rgb color)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == key.shownColor)
    {
        return;
    }
    key.shownColor = packed;
    _host->setColor(_host, key.key, color);
}
