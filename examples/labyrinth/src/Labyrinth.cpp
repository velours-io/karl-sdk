#include "Labyrinth.h"

#include <osg/BlendFunc>
#include <osg/Geode>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <tuple>

using namespace labyrinth;
using karl::sdk::Input;
using karl::sdk::KeyState;

namespace
{
    constexpr float PI = 3.14159265358979f;
    constexpr float TWO_PI = 2 * PI;
    constexpr float TOP = PI / 2;

    // Inside the key label bars: 75 px strips left and right, 26 px top and
    // bottom (the page links). Nothing is drawn outside, so KARL's bars and
    // the page links' highlight stay as KARL draws them.
    constexpr float SIDE_MARGIN = 76.0f;
    constexpr float EDGE_MARGIN = 30.0f;
    constexpr float GLOW_HALF = 12.0f;

    struct Layout
    {
        Size size;
        const char *name;
        const char *letter;
        int columns, rows, holes;
    };
    const Layout LAYOUTS[SIZE_COUNT] = {
        {Size::SMALL, "small", "S", 10, 7, 2},
        {Size::MEDIUM, "medium", "M", 12, 8, 4},
        {Size::LARGE, "large", "L", 14, 9, 6},
    };

    const Layout &layoutOf(Size size)
    {
        return LAYOUTS[static_cast<int>(size)];
    }

    // In fractions of the smaller side of a cell.
    constexpr float BALL_SIZE = 0.14f;
    constexpr float HOLE_SIZE = 0.21f;
    // How far from a cell's centre the start, the goal and the holes may
    // move to get out from under a knob.
    constexpr float SPOT_OFFSET = 0.2f;
    constexpr float GOAL_SIZE = 0.3f;
    constexpr float WALL_HALF = 3.0f;

    // The knob covers this much: the ball can roll under it, but the start,
    // the goal and the holes stay clear of it, the goal and start mostly.
    constexpr float KNOB_RADIUS = 48.0f;
    constexpr float MOSTLY_SHOWN = 0.7f;

    // px/s² at a full vertical board, a rolling ball's 5/7 of g included.
    // About 760 px/s² at the largest tilt.
    constexpr float GRAVITY = 1800.0f;
    constexpr float MAX_TILT = 25.0f * PI / 180.0f;
    constexpr float TILT_SMOOTHING = 0.04f;
    constexpr float DAMPING = 0.5f;
    // Rolling resistance: on a board within a degree of level the ball
    // stays put rather than drifting on the knobs' jitter.
    constexpr float ROLLING_RESISTANCE = 25.0f;
    constexpr float RESTITUTION = 0.45f;
    constexpr float MAX_SPEED = 1500.0f;
    constexpr int MIN_SUBSTEPS = 2;
    constexpr int MAX_SUBSTEPS = 24;

    constexpr float HIT_THRESHOLD = 40.0f;
    constexpr float HIT_COOLDOWN = 0.07f;
    // Impact speed (px/s) to velocity: about 760 px/s is full.
    constexpr float VELOCITY_FLOOR = 20.0f;
    constexpr float VELOCITY_PER_SPEED = 0.14f;
    constexpr float NOTE_SECONDS = 0.18f;
    constexpr int OCTAVES = 3;
    constexpr int ARPEGGIO_NOTES = 8;
    constexpr float ARPEGGIO_STEP = 0.08f;

    constexpr float FALL_SECONDS = 0.6f;
    constexpr float SINK_SECONDS = 0.5f;
    constexpr int TRAIL_POINTS = 40;
    constexpr float TRAIL_SPACING = 2.0f;
    constexpr int CONFETTI = 140;

    constexpr float TEXT_SIZE = 13.0f;
    constexpr float LABEL_SIZE = 11.0f;
    constexpr float LABEL_DROP = 64.0f;
    constexpr float MESSAGE_SIZE = 28.0f;
    // The arcs around the tilt knobs show the turn three times over, so
    // 25 degrees reads.
    constexpr float ARC_GAIN = 3.0f;
    constexpr float ARC_INNER = 53.0f;
    constexpr float ARC_OUTER = 58.0f;
    constexpr float LEVEL_RADIUS = 30.0f;
    constexpr float BUBBLE_RADIUS = 7.0f;
    // Dark plates under the texts, so walls never cross them. Sized to fit
    // the gap between four knobs.
    const osg::Vec2 HUD_PLATE(52, 30);
    const osg::Vec2 MESSAGE_PLATE(66, 36);
    constexpr float MESSAGE_PLATE_DROP = 3.0f;
    constexpr float PLATE_CORNER = 8.0f;

    // Back to front.
    enum Bin
    {
        BIN_FLOOR = 1,
        BIN_MARKS,
        BIN_WALLS,
        BIN_TRAIL,
        BIN_BALL,
        BIN_SPARKS,
        BIN_INSTRUMENTS,
        BIN_PLATES,
        BIN_TEXT,
    };

    const std::map<std::string, std::vector<int>> SCALES = {
        {"minor-pentatonic", {0, 3, 5, 7, 10}},
        {"major-pentatonic", {0, 2, 4, 7, 9}},
        {"major", {0, 2, 4, 5, 7, 9, 11}},
        {"minor", {0, 2, 3, 5, 7, 8, 10}},
        {"dorian", {0, 2, 3, 5, 7, 9, 10}},
        {"chromatic", {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    };

    const osg::Vec4 WHITE(1, 1, 1, 1);
    const osg::Vec4 CLEAR(0, 0, 0, 0);
    const osg::Vec4 FLOOR_MIDDLE(0.055f, 0.065f, 0.095f, 1.0f);
    const osg::Vec4 FLOOR_EDGE(0.012f, 0.014f, 0.022f, 1.0f);
    const osg::Vec4 GRID(0.5f, 0.6f, 0.8f, 0.035f);
    const osg::Vec4 WALL(0.25f, 0.85f, 1.0f, 1.0f);
    const osg::Vec4 WALL_CORE(0.75f, 0.97f, 1.0f, 1.0f);
    const osg::Vec4 GOLD(1.0f, 0.78f, 0.3f, 1.0f);
    const osg::Vec4 HOLE_RIM(0.16f, 0.17f, 0.22f, 1.0f);
    const osg::Vec4 HOLE_WARN(1.0f, 0.35f, 0.25f, 0.35f);
    const osg::Vec4 BALL_LIGHT(0.96f, 0.97f, 1.0f, 1.0f);
    const osg::Vec4 BALL_DARK(0.28f, 0.31f, 0.38f, 1.0f);
    const osg::Vec4 TILT_X(0.3f, 0.85f, 1.0f, 1.0f);
    const osg::Vec4 TILT_Y(1.0f, 0.4f, 0.8f, 1.0f);
    const osg::Vec4 TEXT(0.85f, 0.87f, 0.92f, 1.0f);
    const osg::Vec4 DIM(0.55f, 0.57f, 0.62f, 1.0f);
    const osg::Vec4 GREEN(0.3f, 0.9f, 0.45f, 1.0f);
    const osg::Vec4 IDLE_KEY(0.56f, 0.56f, 0.58f, 1.0f);

    osg::Vec4 faded(osg::Vec4 color, float alpha)
    {
        color.a() *= alpha;
        return color;
    }

    osg::Vec4 mix(const osg::Vec4 &a, const osg::Vec4 &b, float t)
    {
        return a + (b - a) * std::clamp(t, 0.0f, 1.0f);
    }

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

    osg::Vec3 at3(const osg::Vec2 &p)
    {
        return {p.x(), p.y(), 0};
    }

    osg::Vec2 polar(float angle, float radius)
    {
        return osg::Vec2(std::cos(angle), std::sin(angle)) * radius;
    }

    osg::Vec2 closestOnSegment(const osg::Vec2 &a, const osg::Vec2 &b, const osg::Vec2 &p)
    {
        const osg::Vec2 ab = b - a;
        const float length2 = ab * ab;
        if (length2 <= 0)
        {
            return a;
        }
        return a + ab * std::clamp(((p - a) * ab) / length2, 0.0f, 1.0f);
    }

    std::string clockText(float seconds)
    {
        const int tenths = static_cast<int>(seconds * 10.0f);
        char text[32];
        std::snprintf(text, sizeof(text), "%d:%02d.%d", tenths / 600, (tenths / 10) % 60, tenths % 10);
        return text;
    }

    uint32_t seedOf(int mazeNumber, Size size)
    {
        return static_cast<uint32_t>(mazeNumber) * 2654435761u + static_cast<uint32_t>(size);
    }

    int claimed(const karl::sdk::Host *host, const char *role, int fallbackSlot, const char *label)
    {
        int key = karl::sdk::configKey(host, role);
        if (key < 0)
        {
            key = host->keyIndex(host, karl::sdk::Edge::TOP, fallbackSlot);
        }
        host->claimKey(host, key, 1);
        host->setLabel(host, key, label);
        return key;
    }

    // Drawing, all in triangles.

    void addTriangle(Mesh &mesh, const osg::Vec2 &a, const osg::Vec4 &ca, const osg::Vec2 &b, const osg::Vec4 &cb,
                     const osg::Vec2 &c, const osg::Vec4 &cc)
    {
        mesh.add(at3(a), ca);
        mesh.add(at3(b), cb);
        mesh.add(at3(c), cc);
    }

    // A disc, `inner` at `hot` (a point inside it) shading to `outer` at the
    // rim. Off centre, it reads as a lit sphere.
    void addDisc(Mesh &mesh, const osg::Vec2 &center, float radius, const osg::Vec4 &inner, const osg::Vec4 &outer,
                 const osg::Vec2 &hot, int segments = 28)
    {
        for (int i = 0; i < segments; i++)
        {
            const float a0 = TWO_PI * i / segments, a1 = TWO_PI * (i + 1) / segments;
            addTriangle(mesh, hot, inner, center + polar(a0, radius), outer, center + polar(a1, radius), outer);
        }
    }

    void addDisc(Mesh &mesh, const osg::Vec2 &center, float radius, const osg::Vec4 &inner, const osg::Vec4 &outer,
                 int segments = 28)
    {
        addDisc(mesh, center, radius, inner, outer, center, segments);
    }

    // A band between two radii, from angle a0 to a1 (radians, anticlockwise
    // from 3 o'clock).
    void addArc(Mesh &mesh, const osg::Vec2 &center, float inner, float outer, float a0, float a1,
                const osg::Vec4 &color)
    {
        const int segments = std::max(2, static_cast<int>(std::abs(a1 - a0) / (TWO_PI / 96)));
        for (int i = 0; i < segments; i++)
        {
            const float b0 = a0 + (a1 - a0) * i / segments, b1 = a0 + (a1 - a0) * (i + 1) / segments;
            const osg::Vec2 p0 = center + polar(b0, inner), p1 = center + polar(b0, outer);
            const osg::Vec2 p2 = center + polar(b1, outer), p3 = center + polar(b1, inner);
            addTriangle(mesh, p0, color, p1, color, p2, color);
            addTriangle(mesh, p0, color, p2, color, p3, color);
        }
    }

    // A line `half` wide on each side, `middle` along it fading to `side` at
    // its edges, run on past its ends by `half` so corners close.
    void addStroke(Mesh &mesh, const osg::Vec2 &a, const osg::Vec2 &b, float half, const osg::Vec4 &middle,
                   const osg::Vec4 &side)
    {
        osg::Vec2 along = b - a;
        if (along.length2() <= 0)
        {
            return;
        }
        along.normalize();
        const osg::Vec2 across(-along.y() * half, along.x() * half);
        const osg::Vec2 a0 = a - along * half, b0 = b + along * half;
        addTriangle(mesh, a0 + across, side, b0 + across, side, b0, middle);
        addTriangle(mesh, a0 + across, side, b0, middle, a0, middle);
        addTriangle(mesh, a0, middle, b0, middle, b0 - across, side);
        addTriangle(mesh, a0, middle, b0 - across, side, a0 - across, side);
    }

    void addLine(Mesh &mesh, const osg::Vec2 &a, const osg::Vec2 &b, float half, const osg::Vec4 &color)
    {
        addStroke(mesh, a, b, half, color, color);
    }

    // A rounded dark rectangle with a faint border, `half` its half size.
    void addPlate(Mesh &mesh, const osg::Vec2 &center, const osg::Vec2 &half)
    {
        const osg::Vec4 fill(0.02f, 0.025f, 0.035f, 0.94f), border(0.55f, 0.57f, 0.62f, 0.35f);
        constexpr int CORNER_SEGMENTS = 6;
        const osg::Vec2 inner = half - osg::Vec2(PLATE_CORNER, PLATE_CORNER);
        std::vector<osg::Vec2> outline;
        for (int corner = 0; corner < 4; corner++)
        {
            const osg::Vec2 sign(corner == 0 || corner == 3 ? 1 : -1, corner < 2 ? 1 : -1);
            const osg::Vec2 middle = center + osg::Vec2(sign.x() * inner.x(), sign.y() * inner.y());
            for (int i = 0; i <= CORNER_SEGMENTS; i++)
            {
                outline.push_back(middle + polar((corner + static_cast<float>(i) / CORNER_SEGMENTS) * TOP, PLATE_CORNER));
            }
        }
        for (size_t i = 0; i < outline.size(); i++)
        {
            const osg::Vec2 &a = outline[i], &b = outline[(i + 1) % outline.size()];
            addTriangle(mesh, center, fill, a, fill, b, fill);
        }
        for (size_t i = 0; i < outline.size(); i++)
        {
            addLine(mesh, outline[i], outline[(i + 1) % outline.size()], 0.5f, border);
        }
    }

    osg::Geode *layer(Mesh &mesh, int bin, bool additive)
    {
        mesh.create(GL_TRIANGLES);
        auto geode = new osg::Geode;
        geode->addDrawable(mesh.geometry);
        osg::StateSet *state = geode->getOrCreateStateSet();
        state->setRenderBinDetails(bin, "RenderBin");
        if (additive)
        {
            state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE));
        }
        return geode;
    }

    // A perfect maze (one way between any two cells) by recursive
    // backtracking, the start in the top left corner and the goal the cell
    // farthest from it along the maze. Half the holes on that way, half off
    // it, each offset towards a wall so the ball can pass beside it.
    Maze makeMaze(const Layout &layout, const Area &area, uint32_t seed, const std::vector<osg::Vec2> &knobs)
    {
        Maze maze;
        const int columns = layout.columns, rows = layout.rows, count = columns * rows;
        maze.columns = columns;
        maze.rows = rows;
        maze.origin = osg::Vec2(area.left, area.bottom);
        maze.cellWidth = area.width / columns;
        maze.cellHeight = area.height / rows;
        const float cell = std::min(maze.cellWidth, maze.cellHeight);
        maze.ballRadius = BALL_SIZE * cell;
        maze.holeRadius = HOLE_SIZE * cell;
        maze.goalRadius = GOAL_SIZE * cell;

        // Row 0 at the bottom. east[c]: a wall on cell c's right side,
        // north[c]: on its top.
        std::vector<bool> east(count, true), north(count, true), visited(count, false);
        std::mt19937 random(seed);
        std::vector<int> stack = {static_cast<int>(random() % count)};
        visited[stack.back()] = true;
        while (!stack.empty())
        {
            const int c = stack.back(), column = c % columns, row = c / columns;
            int options[4];
            int n = 0;
            if (column > 0 && !visited[c - 1])
            {
                options[n++] = c - 1;
            }
            if (column < columns - 1 && !visited[c + 1])
            {
                options[n++] = c + 1;
            }
            if (row > 0 && !visited[c - columns])
            {
                options[n++] = c - columns;
            }
            if (row < rows - 1 && !visited[c + columns])
            {
                options[n++] = c + columns;
            }
            if (n == 0)
            {
                stack.pop_back();
                continue;
            }
            const int next = options[std::uniform_int_distribution<int>(0, n - 1)(random)];
            if (next == c + 1)
            {
                east[c] = false;
            }
            else if (next == c - 1)
            {
                east[next] = false;
            }
            else if (next == c + columns)
            {
                north[c] = false;
            }
            else
            {
                north[next] = false;
            }
            visited[next] = true;
            stack.push_back(next);
        }

        auto centerOf = [&](int c)
        {
            return maze.origin + osg::Vec2((c % columns + 0.5f) * maze.cellWidth, (c / columns + 0.5f) * maze.cellHeight);
        };
        // From a point to the nearest knob's edge.
        auto clearance = [&](const osg::Vec2 &p)
        {
            float nearest = 1e9f;
            for (const osg::Vec2 &knob : knobs)
            {
                nearest = std::min(nearest, (p - knob).length() - KNOB_RADIUS);
            }
            return nearest;
        };
        // The cell's centre, or a spot towards a side or corner, whichever is
        // farthest from the knobs. With cells about half the knobs' spacing,
        // most centres sit near a knob.
        auto bestSpot = [&](int c)
        {
            osg::Vec2 best = centerOf(c);
            for (int dx = -1; dx <= 1; dx++)
            {
                for (int dy = -1; dy <= 1; dy++)
                {
                    const osg::Vec2 spot = centerOf(c) + osg::Vec2(dx, dy) * (SPOT_OFFSET * cell);
                    if (clearance(spot) > clearance(best))
                    {
                        best = spot;
                    }
                }
            }
            return best;
        };
        auto shown = [&](int c)
        {
            return clearance(bestSpot(c)) >= MOSTLY_SHOWN * maze.goalRadius;
        };
        auto neighbours = [&](int c)
        {
            std::vector<int> open;
            const int column = c % columns, row = c / columns;
            if (column > 0 && !east[c - 1])
            {
                open.push_back(c - 1);
            }
            if (column < columns - 1 && !east[c])
            {
                open.push_back(c + 1);
            }
            if (row > 0 && !north[c - columns])
            {
                open.push_back(c - columns);
            }
            if (row < rows - 1 && !north[c])
            {
                open.push_back(c + columns);
            }
            return open;
        };

        const osg::Vec2 topLeft(area.left, area.bottom + area.height);
        int start = (rows - 1) * columns;
        float nearest = 1e9f;
        for (int c = 0; c < count; c++)
        {
            const float distance = (centerOf(c) - topLeft).length();
            if (distance < nearest && shown(c))
            {
                nearest = distance;
                start = c;
            }
        }

        std::vector<int> steps(count, -1), parent(count, -1);
        std::vector<int> queue = {start};
        steps[start] = 0;
        for (size_t i = 0; i < queue.size(); i++)
        {
            for (int next : neighbours(queue[i]))
            {
                if (steps[next] < 0)
                {
                    steps[next] = steps[queue[i]] + 1;
                    parent[next] = queue[i];
                    queue.push_back(next);
                }
            }
        }
        int goal = start;
        for (int c = 0; c < count; c++)
        {
            if (steps[c] > steps[goal] && shown(c))
            {
                goal = c;
            }
        }
        if (goal == start)
        {
            goal = static_cast<int>(std::max_element(steps.begin(), steps.end()) - steps.begin());
        }
        maze.start = bestSpot(start);
        maze.goal = bestSpot(goal);

        std::vector<bool> onWay(count, false);
        for (int c = goal; c >= 0; c = parent[c])
        {
            onWay[c] = true;
        }
        std::vector<int> candidates;
        for (int c = 0; c < count; c++)
        {
            if (c != goal && steps[c] >= 3)
            {
                candidates.push_back(c);
            }
        }
        std::shuffle(candidates.begin(), candidates.end(), random);
        auto placeHoles = [&](bool wantOnWay, int target)
        {
            for (int c : candidates)
            {
                if (static_cast<int>(maze.holes.size()) >= target)
                {
                    return;
                }
                if (onWay[c] != wantOnWay)
                {
                    continue;
                }
                std::vector<osg::Vec2> walled;
                const int column = c % columns, row = c / columns;
                if (column == 0 || east[c - 1])
                {
                    walled.push_back(osg::Vec2(-1, 0));
                }
                if (column == columns - 1 || east[c])
                {
                    walled.push_back(osg::Vec2(1, 0));
                }
                if (row == 0 || north[c - columns])
                {
                    walled.push_back(osg::Vec2(0, -1));
                }
                if (row == rows - 1 || north[c])
                {
                    walled.push_back(osg::Vec2(0, 1));
                }
                osg::Vec2 at = centerOf(c);
                for (const osg::Vec2 &side : walled)
                {
                    const osg::Vec2 spot = centerOf(c) + side * (SPOT_OFFSET * cell);
                    if (at == centerOf(c) || clearance(spot) > clearance(at))
                    {
                        at = spot;
                    }
                }
                const bool apart = std::all_of(maze.holes.begin(), maze.holes.end(), [&](const osg::Vec2 &hole)
                                               { return (hole - at).length() >= 1.5f * cell; });
                if (apart && clearance(at) >= maze.holeRadius && (at - maze.goal).length() >= 1.5f * cell)
                {
                    maze.holes.push_back(at);
                }
            }
        };
        placeHoles(true, layout.holes / 2);
        placeHoles(false, layout.holes);

        // Walls as long runs: fewer segments to collide with, and no seams
        // for the ball to catch on.
        for (int j = 0; j <= rows; j++)
        {
            const float y = maze.origin.y() + j * maze.cellHeight;
            int runStart = -1;
            for (int i = 0; i <= columns; i++)
            {
                const bool wall = i < columns && (j == 0 || j == rows || north[(j - 1) * columns + i]);
                if (wall && runStart < 0)
                {
                    runStart = i;
                }
                if (!wall && runStart >= 0)
                {
                    maze.walls.push_back({osg::Vec2(maze.origin.x() + runStart * maze.cellWidth, y),
                                          osg::Vec2(maze.origin.x() + i * maze.cellWidth, y)});
                    runStart = -1;
                }
            }
        }
        for (int i = 0; i <= columns; i++)
        {
            const float x = maze.origin.x() + i * maze.cellWidth;
            int runStart = -1;
            for (int j = 0; j <= rows; j++)
            {
                const bool wall = j < rows && (i == 0 || i == columns || east[j * columns + i - 1]);
                if (wall && runStart < 0)
                {
                    runStart = j;
                }
                if (!wall && runStart >= 0)
                {
                    maze.walls.push_back({osg::Vec2(x, maze.origin.y() + runStart * maze.cellHeight),
                                          osg::Vec2(x, maze.origin.y() + j * maze.cellHeight)});
                    runStart = -1;
                }
            }
        }
        return maze;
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

Labyrinth::Labyrinth(const karl::sdk::Host *host, osg::Group *root, const Config &config)
    : _host(host), _config(config), _scene(new osg::Group)
{
    auto scale = SCALES.find(config.scale);
    if (scale == SCALES.end())
    {
        host->log(host, ("Labyrinth: unknown scale '" + config.scale + "', minor-pentatonic instead.").c_str());
        scale = SCALES.find("minor-pentatonic");
    }
    _scale = &scale->second;

    root->addChild(_scene);
    osg::StateSet *state = _scene->getOrCreateStateSet();
    state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
    state->setMode(GL_BLEND, osg::StateAttribute::ON);
    state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));

    _floor = {SIDE_MARGIN, EDGE_MARGIN, host->width - 2 * SIDE_MARGIN, host->height - 2 * EDGE_MARGIN};
    _area = {_floor.left + GLOW_HALF, _floor.bottom + GLOW_HALF, _floor.width - 2 * GLOW_HALF, _floor.height - 2 * GLOW_HALF};
    for (int encoder = 0; encoder < karl::sdk::ENCODERS; encoder++)
    {
        float x = 0, y = 0;
        if (host->encoderCenter(host, encoder, &x, &y))
        {
            _knobs.push_back(osg::Vec2(x, y));
        }
    }

    for (auto [knob, place] : {std::pair{&_tiltX, config.tiltX}, std::pair{&_tiltY, config.tiltY}})
    {
        knob->encoder = host->encoderIndex(host, place[0], place[1]);
        float x = 0, y = 0;
        if (knob->encoder < 0 || !host->encoderCenter(host, knob->encoder, &x, &y))
        {
            host->log(host, "Labyrinth: no knob at a tilt position (tiltX / tiltY, [row, col]).");
            knob->encoder = -1;
            continue;
        }
        knob->center = osg::Vec2(x, y);
        host->claimEncoder(host, knob->encoder);
    }

    _newKey = claimed(host, "new", 0, "NEW MAZE");
    _centerKey = claimed(host, "center", 1, "CENTER");
    _resetKey = claimed(host, "reset", 2, "RESET");
    _sizeKey = claimed(host, "size", 3, "");

    host->showEncoderBackground(host, false);
    buildFloor();
    _scene->addChild(layer(_marks, BIN_MARKS, false));
    _scene->addChild(layer(_walls, BIN_WALLS, true));
    _scene->addChild(layer(_trailMesh, BIN_TRAIL, true));
    _scene->addChild(layer(_ballMesh, BIN_BALL, false));
    _scene->addChild(layer(_sparks, BIN_SPARKS, true));
    _scene->addChild(layer(_instruments, BIN_INSTRUMENTS, false));
    _scene->addChild(layer(_plates, BIN_PLATES, false));
    buildTexts();

    load();
    _maze = makeMaze(layoutOf(_size), _area, seedOf(_mazeNumber, _size), _knobs);
    restart();
    draw();
    refreshTexts();
    refreshKeys();
}

Labyrinth::~Labyrinth()
{
    stopAll();
}

// The board: a dark floor, lighter in the middle, and a faint grid. It
// never changes.
void Labyrinth::buildFloor()
{
    Mesh floor;
    auto geode = layer(floor, BIN_FLOOR, false);
    const float x0 = _floor.left, y0 = _floor.bottom, x1 = x0 + _floor.width, y1 = y0 + _floor.height;
    const osg::Vec2 middle((x0 + x1) / 2, (y0 + y1) / 2);
    const osg::Vec2 rim[] = {{x0, y0}, {middle.x(), y0}, {x1, y0}, {x1, middle.y()}, {x1, y1}, {middle.x(), y1}, {x0, y1}, {x0, middle.y()}};
    for (int i = 0; i < 8; i++)
    {
        addTriangle(floor, middle, FLOOR_MIDDLE, rim[i], FLOOR_EDGE, rim[(i + 1) % 8], FLOOR_EDGE);
    }
    constexpr float GRID_STEP = 20.0f;
    for (float x = _area.left; x <= _area.left + _area.width + 0.5f; x += GRID_STEP)
    {
        addLine(floor, osg::Vec2(x, _area.bottom), osg::Vec2(x, _area.bottom + _area.height), 0.5f, GRID);
    }
    for (float y = _area.bottom; y <= _area.bottom + _area.height + 0.5f; y += GRID_STEP)
    {
        addLine(floor, osg::Vec2(_area.left, y), osg::Vec2(_area.left + _area.width, y), 0.5f, GRID);
    }
    floor.commit();
    _scene->addChild(geode);
}

// In the gaps between knobs: the clock between the top left four, the
// messages between the middle four, the tilt names under their knobs.
void Labyrinth::buildTexts()
{
    std::vector<float> xs, ys;
    for (const osg::Vec2 &knob : _knobs)
    {
        xs.push_back(knob.x());
        ys.push_back(knob.y());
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
    osg::Vec2 hudAt(_area.left + 60, _area.bottom + _area.height - 40);
    osg::Vec2 messageAt(_host->width / 2, _host->height / 2);
    if (xs.size() >= 4 && ys.size() >= 3)
    {
        const size_t n = ys.size();
        hudAt = osg::Vec2((xs[0] + xs[1]) / 2, (ys[n - 1] + ys[n - 2]) / 2);
        const size_t mx = xs.size() / 2, my = n / 2;
        messageAt = osg::Vec2((xs[mx - 1] + xs[mx]) / 2, (ys[my - 1] + ys[my]) / 2);
    }

    auto texts = new osg::Group;
    texts->getOrCreateStateSet()->setRenderBinDetails(BIN_TEXT, "RenderBin");
    auto make = [&](float size, const osg::Vec2 &at, const osg::Vec4 &color)
    {
        osg::ref_ptr<osgText::Text> text = _host->makeText(_host, "", size, karl::sdk::Font::BOLD);
        text->setAlignment(osgText::Text::CENTER_CENTER);
        text->setBackdropType(osgText::Text::OUTLINE);
        text->setBackdropColor(osg::Vec4(0, 0, 0, 1));
        text->setColor(color);
        text->setPosition(at3(at));
        texts->addChild(text);
        return text;
    };
    _hudAt = hudAt;
    _messageAt = messageAt;
    _hud = make(TEXT_SIZE, hudAt, TEXT);
    _message = make(MESSAGE_SIZE, messageAt + osg::Vec2(0, 10), GOLD);
    _detail = make(TEXT_SIZE, messageAt - osg::Vec2(0, 22), TEXT);
    for (auto [knob, name, color] : {std::tuple{&_tiltX, "TILT X", TILT_X}, std::tuple{&_tiltY, "TILT Y", TILT_Y}})
    {
        if (knob->encoder >= 0)
        {
            make(LABEL_SIZE, knob->center - osg::Vec2(0, LABEL_DROP), color)->setText(name);
        }
    }
    _scene->addChild(texts);
}

void Labyrinth::frame(const Input &input, float dt)
{
    dt = std::min(dt, 0.05f);
    _time += dt;
    handleKeys(input);
    readTilt(input, dt);
    switch (_phase)
    {
    case Phase::ROLLING:
        roll(dt);
        break;
    case Phase::FALLING:
        _phaseTime += dt;
        if (_phaseTime >= FALL_SECONDS)
        {
            _ball = _maze.start;
            _velocity = osg::Vec2();
            _trail.clear();
            _phase = Phase::ROLLING;
        }
        break;
    case Phase::SOLVED:
        _phaseTime += dt;
        break;
    }
    if (_timing && _phase != Phase::SOLVED)
    {
        _elapsed += dt;
    }
    update(dt);
    draw();
    refreshTexts();
    refreshKeys();
}

void Labyrinth::handleKeys(const Input &input)
{
    if (keyState(input, _newKey) == KeyState::PUSHED)
    {
        _mazeNumber++;
        newMaze();
    }
    if (keyState(input, _sizeKey) == KeyState::PUSHED)
    {
        _size = static_cast<Size>((static_cast<int>(_size) + 1) % SIZE_COUNT);
        _mazeNumber++;
        newMaze();
    }
    if (keyState(input, _resetKey) == KeyState::PUSHED)
    {
        restart();
    }
    if (keyState(input, _centerKey) == KeyState::PUSHED)
    {
        for (TiltKnob *knob : {&_tiltX, &_tiltY})
        {
            knob->zero = knob->knob;
        }
        _centerFlash = 1;
    }
}

void Labyrinth::readTilt(const Input &input, float dt)
{
    for (TiltKnob *knob : {&_tiltX, &_tiltY})
    {
        if (knob->encoder < 0 || input.angle[knob->encoder] < 0)
        {
            continue;
        }
        knob->knob = input.angle[knob->encoder] * TWO_PI / karl::sdk::ANGLE_RESOLUTION;
        if (std::isnan(knob->zero))
        {
            knob->zero = knob->knob;
        }
        // Clockwise is a falling angle: it tilts the board right (X) or up
        // (Y), so the ball rolls the way the knob turns.
        const float target = std::clamp(-std::remainder(knob->knob - knob->zero, TWO_PI), -MAX_TILT, MAX_TILT);
        knob->tilt += (target - knob->tilt) * std::min(1.0f, dt / TILT_SMOOTHING);
    }
}

// The maze number seeds it: maze 12 medium is always the same maze.
void Labyrinth::newMaze()
{
    _maze = makeMaze(layoutOf(_size), _area, seedOf(_mazeNumber, _size), _knobs);
    restart();
    save();
}

void Labyrinth::restart()
{
    _phase = Phase::ROLLING;
    _phaseTime = 0;
    _ball = _maze.start;
    _velocity = osg::Vec2();
    _timing = false;
    _elapsed = 0;
    _newBest = false;
    _trail.clear();
    _particles.clear();
    _queued.clear();
}

void Labyrinth::roll(float dt)
{
    const osg::Vec2 gravity = osg::Vec2(std::sin(_tiltX.tilt), std::sin(_tiltY.tilt)) * GRAVITY;
    // Small steps, so a fast ball never passes through a wall.
    const float travel = _velocity.length() * dt;
    const int steps = std::clamp(static_cast<int>(std::ceil(travel / (_maze.ballRadius * 0.3f))), MIN_SUBSTEPS, MAX_SUBSTEPS);
    const float h = dt / steps;
    for (int i = 0; i < steps; i++)
    {
        _velocity += gravity * h;
        _velocity *= std::exp(-DAMPING * h);
        const float speed = _velocity.length();
        if (speed > 0)
        {
            _velocity *= std::min(MAX_SPEED, std::max(0.0f, speed - ROLLING_RESISTANCE * h)) / speed;
        }
        _ball += _velocity * h;
        collide();
    }

    if (!_timing && (_ball - _maze.start).length() > _maze.goalRadius)
    {
        _timing = true;
    }
    if (_trail.empty() || (_trail.back() - _ball).length() >= TRAIL_SPACING)
    {
        _trail.push_back(_ball);
        if (static_cast<int>(_trail.size()) > TRAIL_POINTS)
        {
            _trail.erase(_trail.begin());
        }
    }

    if ((_ball - _maze.goal).length() < _maze.goalRadius * 0.6f)
    {
        solve();
        return;
    }
    for (const osg::Vec2 &hole : _maze.holes)
    {
        if ((_ball - hole).length() < _maze.holeRadius * 0.85f)
        {
            fall(hole);
            return;
        }
    }
}

void Labyrinth::collide()
{
    const float reach = _maze.ballRadius + WALL_HALF;
    for (Wall &wall : _maze.walls)
    {
        if (_ball.x() < std::min(wall.a.x(), wall.b.x()) - reach || _ball.x() > std::max(wall.a.x(), wall.b.x()) + reach ||
            _ball.y() < std::min(wall.a.y(), wall.b.y()) - reach || _ball.y() > std::max(wall.a.y(), wall.b.y()) + reach)
        {
            continue;
        }
        const osg::Vec2 contact = closestOnSegment(wall.a, wall.b, _ball);
        const osg::Vec2 away = _ball - contact;
        const float distance = away.length();
        if (distance >= reach || distance < 1e-4f)
        {
            continue;
        }
        const osg::Vec2 normal = away / distance;
        _ball = contact + normal * reach;
        const float into = _velocity * normal;
        if (into >= 0)
        {
            continue;
        }
        _velocity -= normal * ((1 + RESTITUTION) * into);
        hitWall(wall, contact, -into);
    }
}

void Labyrinth::hitWall(Wall &wall, const osg::Vec2 &at, float speed)
{
    if (speed < HIT_THRESHOLD)
    {
        return;
    }
    const float strength = std::min(1.0f, speed / 600.0f);
    _impacts.push_back({at, strength, 1.0f});
    if (wall.cooldown > 0)
    {
        return;
    }
    wall.cooldown = HIT_COOLDOWN;
    const int velocity = std::clamp(static_cast<int>(VELOCITY_FLOOR + speed * VELOCITY_PER_SPEED), 1, 127);
    play(noteAt(at), velocity, NOTE_SECONDS);
}

// Left to right up the scale, bottom to top up the octaves.
int Labyrinth::noteAt(const osg::Vec2 &at) const
{
    const int size = static_cast<int>(_scale->size());
    const float across = std::clamp((at.x() - _area.left) / _area.width, 0.0f, 0.999f);
    const float up = std::clamp((at.y() - _area.bottom) / _area.height, 0.0f, 0.999f);
    const int degree = static_cast<int>(across * size);
    const int octave = static_cast<int>(up * OCTAVES);
    return std::clamp(_config.root + 12 * octave + (*_scale)[degree], 0, 127);
}

void Labyrinth::solve()
{
    _phase = Phase::SOLVED;
    _phaseTime = 0;
    _sink = _maze.goal;
    float &best = _best[static_cast<int>(_size)];
    _newBest = best <= 0 || _elapsed < best;
    if (_newBest)
    {
        best = _elapsed;
        save();
    }

    std::mt19937 random(static_cast<uint32_t>(_mazeNumber));
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    for (int i = 0; i < CONFETTI; i++)
    {
        const float angle = unit(random) * TWO_PI, speed = 120.0f + unit(random) * 420.0f;
        const float span = 1.4f + unit(random) * 1.2f;
        _particles.push_back({_maze.goal, polar(angle, speed), span, span, hsv(unit(random), 0.6f, 1.0f)});
    }

    // Up the scale over two octaves, from an octave over the root.
    const int size = static_cast<int>(_scale->size());
    for (int i = 0; i < ARPEGGIO_NOTES; i++)
    {
        const int note = _config.root + 12 + 12 * (i / size) + (*_scale)[i % size];
        const bool last = i == ARPEGGIO_NOTES - 1;
        _queued.push_back({i * ARPEGGIO_STEP, std::min(note, 127), last ? 110 : 90, last ? 0.6f : 0.2f});
    }
}

void Labyrinth::fall(const osg::Vec2 &hole)
{
    _phase = Phase::FALLING;
    _phaseTime = 0;
    _sink = hole;
    _velocity = osg::Vec2();
    play(std::max(0, _config.root - 12), 100, 0.5f);
}

void Labyrinth::play(int note, int velocity, float length)
{
    // The same note again: stop it first, so its off does not cut the new one.
    for (auto it = _sounding.begin(); it != _sounding.end(); ++it)
    {
        if (it->note == note)
        {
            _host->sendNote(_host, _config.port, _config.channel, note, 0);
            _sounding.erase(it);
            break;
        }
    }
    _host->sendNote(_host, _config.port, _config.channel, note, velocity);
    _sounding.push_back({length, note, 0, length});
}

void Labyrinth::stopAll()
{
    for (const Note &note : _sounding)
    {
        _host->sendNote(_host, _config.port, _config.channel, note.note, 0);
    }
    _sounding.clear();
    _queued.clear();
}

// Notes start and stop whatever page shows, so none hangs when the page
// changes mid-arpeggio.
void Labyrinth::tick(float dt)
{
    for (Note &note : _queued)
    {
        note.in -= dt;
    }
    std::vector<Note> due;
    for (auto it = _queued.begin(); it != _queued.end();)
    {
        if (it->in <= 0)
        {
            due.push_back(*it);
            it = _queued.erase(it);
        }
        else
        {
            ++it;
        }
    }
    for (Note &note : _sounding)
    {
        note.in -= dt;
    }
    for (auto it = _sounding.begin(); it != _sounding.end();)
    {
        if (it->in <= 0)
        {
            _host->sendNote(_host, _config.port, _config.channel, it->note, 0);
            it = _sounding.erase(it);
        }
        else
        {
            ++it;
        }
    }
    for (const Note &note : due)
    {
        play(note.note, note.velocity, note.length);
    }
}

void Labyrinth::update(float dt)
{
    for (Wall &wall : _maze.walls)
    {
        wall.cooldown = std::max(0.0f, wall.cooldown - dt);
    }
    for (Impact &impact : _impacts)
    {
        impact.life -= dt * 3.0f;
    }
    _impacts.erase(std::remove_if(_impacts.begin(), _impacts.end(), [](const Impact &impact)
                                  { return impact.life <= 0; }),
                   _impacts.end());
    // Confetti falls the way the board tilts.
    const osg::Vec2 gravity = osg::Vec2(std::sin(_tiltX.tilt), std::sin(_tiltY.tilt)) * GRAVITY * 0.5f;
    for (Particle &particle : _particles)
    {
        particle.velocity += gravity * dt;
        particle.velocity *= std::exp(-1.5f * dt);
        particle.at += particle.velocity * dt;
        particle.life -= dt;
    }
    _particles.erase(std::remove_if(_particles.begin(), _particles.end(), [&](const Particle &particle)
                                    { return particle.life <= 0 || roomAround(particle.at) < 5.0f; }),
                     _particles.end());
    _centerFlash = std::max(0.0f, _centerFlash - dt * 3.0f);
}

void Labyrinth::draw()
{
    drawWalls();
    drawMarks();
    drawBall();
    drawSparks();
    drawInstruments();
    drawPlates();
}

// A soft glow and a bright core, added up so walls that meet light their
// corner. The walls run under the flex's copper lines here and there: that
// is fine, a wall is bold enough to read through a thin dark line.
void Labyrinth::drawWalls()
{
    _walls.clear();
    for (const Wall &wall : _maze.walls)
    {
        addStroke(_walls, wall.a, wall.b, GLOW_HALF, faded(WALL, 0.28f), faded(WALL, 0.0f));
        addStroke(_walls, wall.a, wall.b, WALL_HALF, faded(WALL_CORE, 0.95f), faded(WALL, 0.5f));
    }
    for (const Impact &impact : _impacts)
    {
        const float radius = std::min(10.0f + 30.0f * impact.strength, roomAround(impact.at));
        addDisc(_walls, impact.at, radius, faded(WALL_CORE, impact.life * (0.4f + 0.6f * impact.strength)), faded(WALL, 0.0f), 20);
    }
    _walls.commit();
}

// The start, the goal and the holes.
void Labyrinth::drawMarks()
{
    _marks.clear();
    const float goal = _maze.goalRadius;
    addArc(_marks, _maze.start, goal * 0.75f, goal * 0.85f, 0, TWO_PI, faded(DIM, 0.5f));

    const float pulse = 0.5f + 0.5f * std::sin(_time * 3.0f);
    const float solvedGlow = _phase == Phase::SOLVED ? 1.0f : 0.0f;
    addDisc(_marks, _maze.goal, std::min(goal * (1.6f + 0.2f * pulse + solvedGlow), roomAround(_maze.goal)), faded(GOLD, 0.25f + 0.15f * pulse + 0.3f * solvedGlow), faded(GOLD, 0));
    addDisc(_marks, _maze.goal, goal * 0.8f, osg::Vec4(0.15f, 0.1f, 0.02f, 1), osg::Vec4(0.35f, 0.25f, 0.06f, 1));
    addArc(_marks, _maze.goal, goal * 0.8f, goal * 0.95f, 0, TWO_PI, GOLD);

    const float hole = _maze.holeRadius;
    for (const osg::Vec2 &at : _maze.holes)
    {
        addDisc(_marks, at, hole * 1.35f, faded(HOLE_WARN, 0.6f), faded(HOLE_WARN, 0));
        addDisc(_marks, at + osg::Vec2(hole * 0.15f, -hole * 0.15f), hole, osg::Vec4(0, 0, 0, 1), HOLE_RIM,
                at + osg::Vec2(hole * 0.25f, -hole * 0.25f));
    }
    _marks.commit();
}

// A steel ball lit from the top left: its shadow, the shaded body, a
// highlight, and the walls' cyan caught on its lower right.
void Labyrinth::drawBall()
{
    _ballMesh.clear();
    _trailMesh.clear();

    float scale = 1, alpha = 1;
    osg::Vec2 at = _ball;
    if (_phase != Phase::ROLLING)
    {
        const float t = std::min(1.0f, _phaseTime / (_phase == Phase::FALLING ? FALL_SECONDS * 0.7f : SINK_SECONDS));
        at = _ball + (_sink - _ball) * t;
        scale = 1 - 0.7f * t;
        alpha = 1 - t;
    }
    const float r = _maze.ballRadius * scale;

    const size_t n = _trail.size();
    for (size_t i = 1; i < n; i++)
    {
        const float t = static_cast<float>(i) / n;
        addStroke(_trailMesh, _trail[i - 1], _trail[i], _maze.ballRadius * 0.6f * t, faded(WALL_CORE, 0.3f * t * t * alpha), faded(WALL, 0));
    }
    _trailMesh.commit();

    if (alpha > 0)
    {
        addDisc(_ballMesh, at + osg::Vec2(r * 0.35f, -r * 0.45f), r * 1.15f, osg::Vec4(0, 0, 0, 0.5f * alpha), CLEAR);
        addDisc(_ballMesh, at, r, faded(BALL_LIGHT, alpha), faded(BALL_DARK, alpha), at + osg::Vec2(-r * 0.35f, r * 0.35f));
        addArc(_ballMesh, at, r * 0.72f, r * 0.95f, -PI * 0.45f, -PI * 0.05f, faded(WALL, 0.35f * alpha));
        addDisc(_ballMesh, at + osg::Vec2(-r * 0.38f, r * 0.4f), r * 0.3f, faded(WHITE, 0.9f * alpha), faded(WHITE, 0), 16);
    }
    _ballMesh.commit();
}

// Confetti, and a mark on the rim of a knob the ball is hidden under,
// pointing at it.
void Labyrinth::drawSparks()
{
    _sparks.clear();
    for (const Particle &particle : _particles)
    {
        const float life = particle.life / particle.span;
        addDisc(_sparks, particle.at, 2.0f + 2.5f * life, faded(particle.color, life), faded(particle.color, 0), 6);
    }
    if (_phase == Phase::ROLLING)
    {
        for (const osg::Vec2 &knob : _knobs)
        {
            const osg::Vec2 toward = _ball - knob;
            if (toward.length() >= KNOB_RADIUS + _maze.ballRadius * 0.3f)
            {
                continue;
            }
            const float angle = std::atan2(toward.y(), toward.x());
            addArc(_sparks, knob, KNOB_RADIUS + 2, KNOB_RADIUS + 8, angle - 0.35f, angle + 0.35f, faded(WALL_CORE, 0.9f));
        }
    }
    _sparks.commit();
}

// Around each tilt knob an arc from 12 o'clock showing its tilt, and a
// spirit level between them: the bubble rises to the high side.
void Labyrinth::drawInstruments()
{
    _instruments.clear();
    const float reach = MAX_TILT * ARC_GAIN;
    for (auto [knob, color] : {std::pair{&_tiltX, TILT_X}, std::pair{&_tiltY, TILT_Y}})
    {
        if (knob->encoder < 0)
        {
            continue;
        }
        addArc(_instruments, knob->center, ARC_INNER, ARC_OUTER, TOP - reach, TOP + reach, osg::Vec4(0, 0, 0, 0.6f));
        addArc(_instruments, knob->center, ARC_INNER + 1.5f, ARC_OUTER - 1.5f, TOP - reach, TOP + reach, faded(color, 0.2f));
        const float shown = knob->tilt * ARC_GAIN;
        addArc(_instruments, knob->center, ARC_INNER, ARC_OUTER, std::min(TOP, TOP - shown), std::max(TOP, TOP - shown), color);
        addArc(_instruments, knob->center, ARC_INNER - 3, ARC_OUTER + 3, TOP - 0.02f, TOP + 0.02f, mix(color, WHITE, 0.6f));
    }
    if (_tiltX.encoder >= 0 && _tiltY.encoder >= 0)
    {
        const osg::Vec2 at = (_tiltX.center + _tiltY.center) * 0.5f;
        // See-through: the maze runs on under it.
        addDisc(_instruments, at, LEVEL_RADIUS, osg::Vec4(0.05f, 0.08f, 0.06f, 0.45f), osg::Vec4(0.02f, 0.03f, 0.03f, 0.45f));
        addArc(_instruments, at, LEVEL_RADIUS - 1.5f, LEVEL_RADIUS, 0, TWO_PI, faded(DIM, 0.8f));
        addArc(_instruments, at, BUBBLE_RADIUS + 1, BUBBLE_RADIUS + 2.5f, 0, TWO_PI, faded(DIM, 0.6f));
        addLine(_instruments, at - osg::Vec2(LEVEL_RADIUS - 4, 0), at + osg::Vec2(LEVEL_RADIUS - 4, 0), 0.5f, faded(DIM, 0.5f));
        addLine(_instruments, at - osg::Vec2(0, LEVEL_RADIUS - 4), at + osg::Vec2(0, LEVEL_RADIUS - 4), 0.5f, faded(DIM, 0.5f));
        const osg::Vec2 tilt(_tiltX.tilt / MAX_TILT, _tiltY.tilt / MAX_TILT);
        const osg::Vec2 bubble = at - tilt * (LEVEL_RADIUS - BUBBLE_RADIUS - 3);
        const osg::Vec4 level = tilt.length() < 0.04f ? GREEN : osg::Vec4(0.75f, 0.95f, 0.4f, 1.0f);
        addDisc(_instruments, bubble, BUBBLE_RADIUS, mix(level, WHITE, 0.5f), faded(level, 0.7f), bubble + osg::Vec2(-2, 2), 20);
    }
    _instruments.commit();
}

void Labyrinth::drawPlates()
{
    _plates.clear();
    addPlate(_plates, _hudAt, HUD_PLATE);
    if (_phase == Phase::SOLVED)
    {
        addPlate(_plates, _messageAt - osg::Vec2(0, MESSAGE_PLATE_DROP), MESSAGE_PLATE);
    }
    _plates.commit();
}

void Labyrinth::refreshTexts()
{
    const Layout &layout = layoutOf(_size);
    const float best = _best[static_cast<int>(_size)];
    const std::string hud = "MAZE " + std::to_string(_mazeNumber) + "  " + layout.letter + "\n" + clockText(_elapsed) +
                            "\nBEST " + (best > 0 ? clockText(best) : std::string("-"));
    if (hud != _shownHud)
    {
        _shownHud = hud;
        _hud->setText(hud);
    }

    std::string message, detail;
    if (_phase == Phase::SOLVED)
    {
        message = clockText(_elapsed);
        detail = _newBest ? "NEW BEST" : "SOLVED";
    }
    if (message != _shownMessage)
    {
        _shownMessage = message;
        _message->setText(message);
    }
    if (detail != _shownDetail)
    {
        _shownDetail = detail;
        _detail->setText(detail);
    }
}

void Labyrinth::refreshKeys()
{
    const std::string sizeLabel = std::string("SIZE ") + layoutOf(_size).letter;
    if (sizeLabel != _shownSizeLabel)
    {
        _shownSizeLabel = sizeLabel;
        _host->setLabel(_host, _sizeKey, sizeLabel.c_str());
    }
    // Solved: NEW MAZE blinks for the next one.
    const bool blink = _phase == Phase::SOLVED && std::fmod(_time, 0.6f) < 0.3f;
    setKeyColor(_newKey, rgb(blink ? GREEN : _phase == Phase::SOLVED ? WHITE : IDLE_KEY), _newColor);
    setKeyColor(_centerKey, rgb(_centerFlash > 0 ? TILT_X : IDLE_KEY), _centerColor);
    setKeyColor(_resetKey, rgb(IDLE_KEY), _resetColor);
    setKeyColor(_sizeKey, rgb(IDLE_KEY), _sizeColor);
}

void Labyrinth::setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown)
{
    const uint32_t packed = (color.r << 16) | (color.g << 8) | color.b;
    if (packed == shown)
    {
        return;
    }
    shown = packed;
    _host->setColor(_host, key, color);
}

// How far a point is from the floor's edge: glows stay within it.
float Labyrinth::roomAround(const osg::Vec2 &at) const
{
    return std::min({at.x() - _floor.left, _floor.left + _floor.width - at.x(), at.y() - _floor.bottom,
                     _floor.bottom + _floor.height - at.y()});
}

std::string Labyrinth::storagePath() const
{
    return std::string(_host->dataDir(_host)) + _config.id + ".json";
}

void Labyrinth::load()
{
    std::ifstream file(storagePath());
    if (!file)
    {
        return;
    }
    const nlohmann::json data = nlohmann::json::parse(file, nullptr, false);
    if (!data.is_object())
    {
        _host->log(_host, ("Labyrinth: unreadable " + storagePath() + ", starting fresh").c_str());
        return;
    }
    const std::string size = data.value("size", std::string());
    for (const Layout &layout : LAYOUTS)
    {
        if (size == layout.name)
        {
            _size = layout.size;
        }
    }
    _mazeNumber = std::max(1, data.value("maze", _mazeNumber));
    if (data.contains("best") && data["best"].is_object())
    {
        for (const Layout &layout : LAYOUTS)
        {
            _best[static_cast<int>(layout.size)] = std::max(0.0f, data["best"].value(layout.name, 0.0f));
        }
    }
}

// Written beside and renamed over, so a power cut mid-write leaves the last
// state rather than half of this one.
void Labyrinth::save()
{
    nlohmann::json best = nlohmann::json::object();
    for (const Layout &layout : LAYOUTS)
    {
        if (_best[static_cast<int>(layout.size)] > 0)
        {
            best[layout.name] = _best[static_cast<int>(layout.size)];
        }
    }
    const nlohmann::json data = {{"version", 1}, {"size", layoutOf(_size).name}, {"maze", _mazeNumber}, {"best", best}};

    const std::string path = storagePath();
    const std::string temporary = path + ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        if (!file || !(file << data.dump(2)))
        {
            _host->log(_host, ("Labyrinth: could not write " + temporary).c_str());
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        _host->log(_host, ("Labyrinth: could not save " + path + ": " + error.message()).c_str());
    }
}
