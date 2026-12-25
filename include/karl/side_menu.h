// A menu that slides in from an edge of the screen, as an app's drawer: one
// background, a name a key, with an icon or without. The key that opens it
// shows a burger, which turns into a cross.
//
// It covers its edge's keys, and with a bigger size the knobs beside them, a
// column (LEFT, RIGHT) or a row (TOP, BOTTOM) at a time, with the keys at both
// ends of those.
//
// Drawing only, all inside the plugin: it needs nothing of KARL beyond sdk.h.
// The plugin claims the keys and knobs and reads them as usual; covers() says
// which are the menu's now. Under an item, give the key the label
// SideMenu::BLANK and KeyStyle::PLAIN; under the rest of the menu, "".
//
//   SideMenu::Options options;
//   options.name = "CLIP";
//   _menu = std::make_unique<SideMenu>(host, root, options);
//   _menu->setItem(2, {"CREATE", "", icons::plus()});
//   _menu->setOpen(!_menu->isOpen()); // the opener's press
//   _menu->acted();                   // a key of it did its job: it closes
//   _menu->frame();                   // every Surface::frame
#pragma once

#include <karl/sdk.h>

#include <osg/BlendFunc>
#include <osg/Geometry>
#include <osg/PositionAttitudeTransform>
#include <osgText/Text>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace karl::sdk
{
    // A line drawing on a 24 x 24 grid, y down, as an SVG icon.
    struct MenuIcon
    {
        // Lines through points.
        std::vector<std::vector<osg::Vec2>> lines;
        // Filled boxes: left, top, width, height.
        std::vector<osg::Vec4> boxes;
        // Or a character of an icon font, its 24 units from the baseline to
        // the height of a capital (KARL's own icons, fonts/KarlIcons.ttf).
        std::string glyph;
        osg::ref_ptr<osgText::Font> font;

        bool empty() const { return lines.empty() && boxes.empty() && glyph.empty(); }
    };

    namespace icons
    {
        inline MenuIcon plus()
        {
            return {{{{12, 5}, {12, 19}}, {{5, 12}, {19, 12}}}, {}};
        }

        // Two sheets, one behind the other.
        inline MenuIcon duplicate()
        {
            return {{{{9, 9}, {20, 9}, {20, 20}, {9, 20}, {9, 9}}, {{5, 15}, {4, 15}, {4, 4}, {15, 4}, {15, 5}}}, {}};
        }

        inline MenuIcon crop()
        {
            return {{{{7, 2}, {7, 17}, {22, 17}}, {{2, 7}, {17, 7}, {17, 22}}}, {}};
        }

        // Notes pulled to the grid.
        inline MenuIcon magnet()
        {
            constexpr int STEPS = 12;
            std::vector<osg::Vec2> outline = {{5, 4}, {9, 4}};
            for (int i = 0; i <= STEPS; ++i)
            {
                const float a = static_cast<float>(osg::PI) * i / STEPS;
                outline.push_back({12 - 3 * std::cos(a), 12 + 3 * std::sin(a)});
            }
            outline.push_back({15, 4});
            outline.push_back({19, 4});
            for (int i = 0; i <= STEPS; ++i)
            {
                const float a = static_cast<float>(osg::PI) * i / STEPS;
                outline.push_back({12 + 7 * std::cos(a), 12 + 7 * std::sin(a)});
            }
            outline.push_back({5, 4});
            return {{outline, {{5, 8}, {9, 8}}, {{15, 8}, {19, 8}}}, {}};
        }

        // A block and the same again.
        inline MenuIcon twice()
        {
            return {{{{3, 7}, {11, 7}, {11, 17}, {3, 17}, {3, 7}}, {{13, 7}, {21, 7}, {21, 17}, {13, 17}, {13, 7}}},
                    {{3, 7, 8, 10}}};
        }

        inline MenuIcon trash()
        {
            return {{{{4, 7}, {20, 7}},
                     {{9, 7}, {9, 4}, {15, 4}, {15, 7}},
                     {{6, 7}, {7, 20}, {17, 20}, {18, 7}},
                     {{10, 11}, {10, 16}},
                     {{14, 11}, {14, 16}}},
                    {}};
        }
    }

    struct MenuItem
    {
        // On a LEFT or RIGHT key it may have a second line ("GRID\n1/16").
        std::string label;
        // The key's second job, none when empty: in the label's place while
        // ALT is held.
        std::string altLabel;
        // None: the label alone.
        MenuIcon icon;
        // Grey when false.
        bool enabled = true;
        // For a key with a state, on or off: its colour now, along the key's
        // inner edge as on KARL's own keys.
        std::optional<osg::Vec4> line;
        // A list: a dot per entry in the line's place and colour, all but the
        // current one grey.
        int steps = 0;
        int step = 0;
        // Slots it takes: this one, or this one and the next.
        int span = 1;
        // At both ends of a key of two: one goes back, the other on.
        bool arrows = false;
    };

    class SideMenu
    {
    public:
        struct Options
        {
            // LEFT, RIGHT, TOP or BOTTOM: where it comes from.
            Edge edge = Edge::LEFT;
            // The key that opens and closes it, a slot of that edge, and its
            // name ("NEW\nTRACK": on two lines), closed and open. -1: none, the
            // plugin opens and closes it its own way.
            int opener = 0;
            std::string name = "MENU";
            std::string openName = "CLOSE";
            // In the burger's place, open too. None: the burger, then the cross.
            MenuIcon icon;
            // 1: the edge's keys. Each one more: the next column of knobs, or
            // row for TOP and BOTTOM.
            int size = 1;
            osg::Vec4 background{0.176f, 0.18f, 0.204f, 1};
            // Its render bins: this one and the three after, over the rest.
            // The menus of a page share them.
            int bin = 20;
            // Whether acted() closes it. False for a menu of settings.
            bool closeOnAction = true;
        };

        // KARL's panel: 4 rows of 6 knobs, eight keys down each side (two a
        // row), twelve over and under (two a column).
        static constexpr int ROWS = 4;
        static constexpr int COLUMNS = 6;

        static int slotsOn(Edge edge) { return onSide(edge) ? SIDE_KEYS : LONG_KEYS; }

        // The biggest size: the edge's keys and every knob.
        static int maxSize(Edge edge) { return (onSide(edge) ? COLUMNS : ROWS) + 1; }

        // Whether a menu from `edge` is over a key: its own edge's, those at
        // both ends of the knobs it takes, two a column or a row, and the
        // corner keys at the ends of its edge (KARL's ALT, which still works).
        static bool reachesKey(Edge edge, int size, Edge key, int slot)
        {
            if (key == Edge::CORNER_TOP || key == Edge::CORNER_BOTTOM)
            {
                return onSide(edge) ? slot == (edge == Edge::LEFT ? 0 : 1)
                                    : (key == Edge::CORNER_TOP) == (edge == Edge::TOP) && (slot == 0 || slot == 1);
            }
            if (slot < 0 || slot >= slotsOn(key))
            {
                return false;
            }
            if (key == edge)
            {
                return true;
            }
            if (onSide(key) == onSide(edge))
            {
                return false;
            }
            const int deep = 2 * (size - 1);
            const bool fromFirst = edge == Edge::LEFT || edge == Edge::TOP;
            return fromFirst ? slot < deep : slot >= slotsOn(key) - deep;
        }

        // Whether it is over a knob. Row 0 is the top one.
        static bool reachesKnob(Edge edge, int size, int row, int column)
        {
            const int deep = size - 1;
            switch (edge)
            {
            case Edge::LEFT:
                return column < deep;
            case Edge::RIGHT:
                return column >= COLUMNS - deep;
            case Edge::TOP:
                return row < deep;
            case Edge::BOTTOM:
                return row >= ROWS - deep;
            default:
                return false;
            }
        }

        // KARL writes nothing on the key and keeps its LED in the key's color.
        // With an empty label the LED is off.
        static constexpr const char *BLANK = " ";

        // `root` covers the whole display.
        SideMenu(const Host *host, osg::Group *root, Options options)
            : _host(host), _options(std::move(options))
        {
            _options.size = std::clamp(_options.size, 1, maxSize(_options.edge));
            _openerLayer = addLayer(root, _options.bin);
            _openerLayer->addChild(_openerShapes.geometry);
            _name = makeText(_openerLayer);

            _sheet = new osg::PositionAttitudeTransform;
            root->addChild(_sheet);
            _sheetLayer = addLayer(_sheet, _options.bin + 1);
            _sheetLayer->addChild(_sheetShapes.geometry);
            _content = addLayer(_sheet, _options.bin + 2);
            _content->addChild(_itemShapes.geometry);
            for (const Edge edge : {Edge::LEFT, Edge::RIGHT, Edge::TOP, Edge::BOTTOM})
            {
                for (int slot = 0; slot < slotsOn(edge); ++slot)
                {
                    if (reaches(edge, slot) && !isOpener(edge, slot))
                    {
                        _keys.push_back({edge, slot, {}, makeText(_content), nullptr});
                    }
                }
            }
            const Box sheet = sheetBox();
            _sheetShapes.box(sheet.x, sheet.y, sheet.width, sheet.height, _options.background);
            _sheetShapes.commit();
            frame();
        }

        SideMenu(const SideMenu &) = delete;
        SideMenu &operator=(const SideMenu &) = delete;

        // On a key of the menu's own edge.
        void setItem(int slot, MenuItem item) { setItem(_options.edge, slot, std::move(item)); }

        // On any key it covers.
        void setItem(Edge edge, int slot, MenuItem item)
        {
            for (Key &key : _keys)
            {
                if (key.edge == edge && key.slot == slot)
                {
                    key.item = std::move(item);
                    _dirty = true;
                    return;
                }
            }
        }

        // What the plugin adds here moves with the menu, over its background:
        // the names, values and rings of the knobs it covers, in the
        // surface's coordinates.
        osg::Group *content() const { return _content; }

        // `slide`: false puts it there at once.
        void setOpen(bool open, bool slide = true)
        {
            _open = open;
            _movedAt = Clock::now();
            _dirty = true;
            if (!slide)
            {
                _travel = open ? 1.0f : 0.0f;
            }
        }

        // A key of it did its job: call it after the job. Not for a knob, a
        // grey key, or one that asks CONFIRM? first. True when that closed the
        // menu: its keys have their own jobs back, so keep what is left of the
        // press, its release, from them.
        bool acted()
        {
            if (!_open || !_options.closeOnAction)
            {
                return false;
            }
            setOpen(false);
            return true;
        }

        // Other bins than Options::bin, for a menu that opens over one still
        // sliding out.
        void setBin(int bin)
        {
            if (bin == _options.bin)
            {
                return;
            }
            _options.bin = bin;
            setBin(_sheetLayer, bin + 1);
            setBin(_content, bin + 2);
            _dirty = true;
        }

        // Closed as soon as setOpen says so: the keys have their own jobs back
        // while the menu slides out over them.
        bool isOpen() const { return _open; }

        // This key is the menu's now. Never its opener.
        bool covers(Edge edge, int slot) const { return _open && reaches(edge, slot) && !isOpener(edge, slot); }

        // This knob is the menu's now. Row 0 is the top one.
        bool coversKnob(int row, int column) const
        {
            return _open && reachesKnob(_options.edge, _options.size, row, column);
        }

        void setName(const std::string &name)
        {
            _dirty = _dirty || name != _options.name;
            _options.name = name;
        }

        void setOpenerEnabled(bool enabled)
        {
            _dirty = _dirty || enabled != _openerEnabled;
            _openerEnabled = enabled;
        }

        // ALT is held.
        void setAlt(bool alt)
        {
            _dirty = _dirty || alt != _alt;
            _alt = alt;
        }

        void frame()
        {
            const float target = _open ? 1.0f : 0.0f;
            if (!_dirty && _travel == target)
            {
                return;
            }
            const Clock::time_point now = Clock::now();
            const float step = std::chrono::duration<float, std::milli>(now - _movedAt).count() / SLIDE_MS;
            _movedAt = now;
            _travel = _open ? std::min(_travel + step, 1.0f) : std::max(_travel - step, 0.0f);
            // In: fast, then settling. Out: the same backwards.
            const float shown = 1 - std::pow(1 - _travel, 3.0f);
            placeSheet(1 - shown);
            _sheet->setNodeMask(_travel > 0 ? ~0u : 0u);
            // Over its own sheet while it is out, under another menu's when
            // it is not.
            setBin(_openerLayer, _travel > 0 ? _options.bin + 3 : _options.bin);
            if (_dirty)
            {
                _dirty = false;
                drawItems();
            }
            drawOpener(shown);
        }

    private:
        using Clock = std::chrono::steady_clock;

        // The keys over and under reach a little into the knobs' cells.
        static constexpr int SIDE_KEYS = 2 * ROWS;
        static constexpr int LONG_KEYS = 2 * COLUMNS;
        static constexpr float CELL_WIDTH = 188.25f;
        static constexpr float CELL_HEIGHT = 189;
        static constexpr float CELLS_X = 75.25f;
        static constexpr float CELLS_Y = 22;
        static constexpr float LEFT_KEY = 71.25f;
        static constexpr float RIGHT_KEY = 75.25f;
        static constexpr float LONG_KEY_HEIGHT = 28;

        static constexpr float SLIDE_MS = 200;

        static constexpr float SIDE_LABEL = 12;
        static constexpr float LONG_LABEL = 13;
        static constexpr float MIN_LABEL = 8;
        static constexpr float MARGIN = 5;
        // On a side key, an icon over its label: their middles from the key's.
        static constexpr float SIDE_ICON = 22;
        static constexpr float ICON_UP = 11;
        static constexpr float LABEL_DOWN = 15;
        // Over a label of two lines, both a little higher.
        static constexpr float ICON_UP_TWO = 20;
        static constexpr float LABEL_DOWN_TWO = 13;
        // On a key over or under, beside it.
        static constexpr float LONG_ICON = 16;
        static constexpr float ICON_GAP = 5;
        // Those keys' labels sit this far from the middle, off the line.
        static constexpr float OFF_LINE = 1.5f;
        // The burger: three bars, how far apart, and its middle and its
        // name's from a side key's.
        static constexpr float SIDE_BAR = 20;
        static constexpr float SIDE_BAR_GAP = 6;
        static constexpr float LONG_BAR = 14;
        static constexpr float LONG_BAR_GAP = 4.5f;
        static constexpr float BAR_THICK = 2;
        static constexpr float OPENER_UP = 12;
        // A state's line, as KARL's keys have it.
        static constexpr float LINE = 3;
        static constexpr float LINE_EDGE = 2;
        static constexpr float LINE_END = 5;
        // A label beside it.
        static constexpr float LINE_GAP = 2;
        // A list's dots and a wide key's arrows, as KARL's keys have them.
        static constexpr float DOT = 1.6f;
        static constexpr float DOTS_END = 8;
        static constexpr float ARROW = 8;
        static constexpr float ARROW_END = 11;

        // The icon font's capitals, of its size.
        static constexpr float GLYPH_HEIGHT = 0.727f;
        inline static const std::string ELLIPSIS = "\xE2\x80\xA6";

        // On a dark background, and on the opener's own key.
        inline static const osg::Vec4 INK{0.9f, 0.91f, 0.94f, 1};
        inline static const osg::Vec4 GREY{0.45f, 0.46f, 0.5f, 1};

        // Light on a dark background, dark on a light one.
        osg::Vec4 ink() const { return onLight() ? osg::Vec4(0.05f, 0.05f, 0.06f, 1) : INK; }
        osg::Vec4 grey() const { return onLight() ? osg::Vec4(0.4f, 0.41f, 0.44f, 1) : GREY; }
        bool onLight() const
        {
            const osg::Vec4 &back = _options.background;
            return 0.299f * back.r() + 0.587f * back.g() + 0.114f * back.b() > 0.55f;
        }

        struct Box
        {
            float x, y, width, height;
            osg::Vec2 middle() const { return {x + width / 2, y + height / 2}; }
        };

        struct Key
        {
            Edge edge;
            int slot;
            MenuItem item;
            osg::ref_ptr<osgText::Text> label;
            // For an icon that is a character.
            osg::ref_ptr<osgText::Text> glyph;
        };

        // Triangles with a colour a corner.
        struct Shapes
        {
            osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
            osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
            osg::ref_ptr<osg::Vec4Array> colors = new osg::Vec4Array;

            Shapes()
            {
                geometry->setDataVariance(osg::Object::DYNAMIC);
                geometry->setUseDisplayList(false);
                geometry->setUseVertexBufferObjects(true);
                geometry->setVertexArray(vertices);
                geometry->setColorArray(colors, osg::Array::BIND_PER_VERTEX);
                geometry->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLES, 0, 0));
                osg::StateSet *state = geometry->getOrCreateStateSet();
                state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
                state->setMode(GL_BLEND, osg::StateAttribute::ON);
                state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));
            }

            void clear()
            {
                vertices->clear();
                colors->clear();
            }

            void commit()
            {
                auto *draw = static_cast<osg::DrawArrays *>(geometry->getPrimitiveSet(0));
                draw->setCount(static_cast<GLsizei>(vertices->size()));
                draw->dirty();
                vertices->dirty();
                colors->dirty();
                geometry->dirtyBound();
            }

            void triangle(const osg::Vec2 &a, const osg::Vec2 &b, const osg::Vec2 &c, const osg::Vec4 &color)
            {
                for (const osg::Vec2 &corner : {a, b, c})
                {
                    vertices->push_back({corner.x(), corner.y(), 0});
                    colors->push_back(color);
                }
            }

            void box(float x, float y, float w, float h, const osg::Vec4 &color)
            {
                triangle({x, y}, {x + w, y}, {x + w, y + h}, color);
                triangle({x, y}, {x + w, y + h}, {x, y + h}, color);
            }

            void disc(const osg::Vec2 &at, float radius, const osg::Vec4 &color)
            {
                constexpr int STEPS = 10;
                auto on = [&](int i)
                {
                    const double a = 2 * osg::PI * i / STEPS;
                    return at + osg::Vec2(std::cos(a), std::sin(a)) * radius;
                };
                for (int i = 0; i < STEPS; ++i)
                {
                    triangle(at, on(i), on(i + 1), color);
                }
            }

            // With round ends.
            void line(const osg::Vec2 &a, const osg::Vec2 &b, float thick, const osg::Vec4 &color)
            {
                disc(a, thick / 2, color);
                disc(b, thick / 2, color);
                osg::Vec2 along = b - a;
                if (along.normalize() <= 0)
                {
                    return;
                }
                const osg::Vec2 side = osg::Vec2(-along.y(), along.x()) * (thick / 2);
                triangle(a - side, a + side, b + side, color);
                triangle(a - side, b + side, b - side, color);
            }
        };

        // Texts of one font share their state with KARL's own, so the bin and
        // the depth are set on a group above them. KARL's key plates write
        // depth: with the test on, they hide what is drawn over them.
        static osg::ref_ptr<osg::Group> addLayer(osg::Group *parent, int bin)
        {
            osg::ref_ptr<osg::Group> layer = new osg::Group;
            layer->getOrCreateStateSet()->setMode(GL_DEPTH_TEST,
                                                  osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);
            setBin(layer, bin);
            parent->addChild(layer);
            return layer;
        }

        static void setBin(osg::Group *layer, int bin)
        {
            layer->getOrCreateStateSet()->setRenderBinDetails(bin, "RenderBin",
                                                              osg::StateSet::OVERRIDE_RENDERBIN_DETAILS);
        }

        osg::ref_ptr<osgText::Text> makeText(osg::Group *layer)
        {
            osg::ref_ptr<osgText::Text> text = _host->makeText(_host, "", SIDE_LABEL, Font::REGULAR);
            text->setAlignment(osgText::Text::CENTER_CENTER);
            layer->addChild(text);
            return text;
        }

        static float widthOf(osgText::Text &text)
        {
            text.update();
            const osg::BoundingBox box = text.computeBoundingBox();
            return box.valid() ? box.xMax() - box.xMin() : 0.0f;
        }

        // In `room`: smaller when it has to be, then cut. Returns its width.
        static float write(osgText::Text &text, const std::string &words, float size, float room, const osg::Vec4 &color)
        {
            text.setCharacterSize(size);
            text.setText(words, osgText::String::ENCODING_UTF8);
            text.setColor(color);
            const float width = widthOf(text);
            if (width <= room)
            {
                return width;
            }
            const float smaller = std::max(size * room / width, MIN_LABEL);
            text.setCharacterSize(smaller);
            float left = width * smaller / size;
            std::string shorter = words;
            while (left > room && shorter.size() > ELLIPSIS.size())
            {
                shorter = cutLongestLine(shorter);
                text.setText(shorter, osgText::String::ENCODING_UTF8);
                left = widthOf(text);
            }
            return left;
        }

        // Its last character gone, "…" there instead.
        static std::string cutLongestLine(const std::string &words)
        {
            size_t start = 0;
            size_t length = 0;
            for (size_t from = 0; from <= words.size();)
            {
                const size_t to = std::min(words.find('\n', from), words.size());
                if (to - from > length)
                {
                    start = from;
                    length = to - from;
                }
                from = to + 1;
            }
            std::string line = words.substr(start, length);
            if (line.size() >= ELLIPSIS.size() && line.compare(line.size() - ELLIPSIS.size(), ELLIPSIS.size(), ELLIPSIS) == 0)
            {
                line.resize(line.size() - ELLIPSIS.size());
            }
            // All the bytes of a UTF-8 character.
            while (!line.empty() && (line.back() & 0xC0) == 0x80)
            {
                line.pop_back();
            }
            if (!line.empty())
            {
                line.pop_back();
            }
            return words.substr(0, start) + line + ELLIPSIS + words.substr(start + length);
        }

        static bool onSide(Edge edge) { return edge == Edge::LEFT || edge == Edge::RIGHT; }
        bool vertical() const { return onSide(_options.edge); }
        bool isOpener(Edge edge, int slot) const { return edge == _options.edge && slot == _options.opener; }

        bool reaches(Edge edge, int slot) const { return reachesKey(_options.edge, _options.size, edge, slot); }

        // Whole across the screen, corners included.
        Box sheetBox() const
        {
            const int deep = _options.size - 1;
            const float wide = _host->width;
            const float high = _host->height;
            const float across = CELLS_X + deep * CELL_WIDTH;
            const float down = CELLS_Y + deep * CELL_HEIGHT;
            switch (_options.edge)
            {
            case Edge::LEFT:
                return {0, 0, deep > 0 ? across : LEFT_KEY, high};
            case Edge::RIGHT:
                return {wide - across, 0, across, high};
            case Edge::TOP:
                return {0, high - (deep > 0 ? down : LONG_KEY_HEIGHT), wide, deep > 0 ? down : LONG_KEY_HEIGHT};
            default:
                return {0, 0, wide, deep > 0 ? down : LONG_KEY_HEIGHT};
            }
        }

        Box keyBox(Edge edge, int slot) const
        {
            if (onSide(edge))
            {
                const float height = CELL_HEIGHT / 2;
                const float width = edge == Edge::LEFT ? LEFT_KEY : RIGHT_KEY;
                return {edge == Edge::LEFT ? 0 : _host->width - width, CELLS_Y + (SIDE_KEYS - 1 - slot) * height, width,
                        height};
            }
            const float width = CELL_WIDTH / 2;
            return {CELLS_X + slot * width, edge == Edge::TOP ? _host->height - LONG_KEY_HEIGHT : 0, width,
                    LONG_KEY_HEIGHT};
        }

        // With the next key's when it spans two.
        Box itemBox(const Key &key) const
        {
            Box box = keyBox(key.edge, key.slot);
            const int span = std::clamp(key.item.span, 1, slotsOn(key.edge) - key.slot);
            if (onSide(key.edge))
            {
                box.y -= (span - 1) * box.height;
                box.height *= span;
                return box;
            }
            box.width *= span;
            return box;
        }

        // Off the line along the key's inner edge.
        static osg::Vec2 longMiddle(Edge edge, const Box &box)
        {
            return box.middle() + osg::Vec2(0, edge == Edge::TOP ? OFF_LINE : -OFF_LINE);
        }

        // `away`: 0 in its place, 1 out of the screen.
        void placeSheet(float away)
        {
            const Box sheet = sheetBox();
            switch (_options.edge)
            {
            case Edge::LEFT:
                return _sheet->setPosition(osg::Vec3(-away * sheet.width, 0, 0));
            case Edge::RIGHT:
                return _sheet->setPosition(osg::Vec3(away * sheet.width, 0, 0));
            case Edge::TOP:
                return _sheet->setPosition(osg::Vec3(0, away * sheet.height, 0));
            default:
                return _sheet->setPosition(osg::Vec3(0, -away * sheet.height, 0));
            }
        }

        // How wide the icon is: a character of a font as wide as it is, and
        // written in `glyph`, made in `layer` the first time; a drawing square.
        float setGlyph(osg::ref_ptr<osgText::Text> &glyph, osg::Group *layer, const MenuIcon &icon, float size,
                       const osg::Vec4 &color)
        {
            if (icon.glyph.empty())
            {
                return icon.empty() ? 0 : size;
            }
            if (!glyph.valid())
            {
                glyph = makeText(layer);
                glyph->setAlignment(osgText::Text::CENTER_BASE_LINE);
            }
            glyph->setFont(icon.font);
            return write(*glyph, icon.glyph, size / GLYPH_HEIGHT, 2 * size, color);
        }

        static void drawIcon(Shapes &shapes, osgText::Text *glyph, const MenuIcon &icon, const osg::Vec2 &middle,
                             float size, const osg::Vec4 &color)
        {
            if (!icon.glyph.empty())
            {
                glyph->setPosition(osg::Vec3(middle.x(), middle.y() - size / 2, 0));
                return;
            }
            const float unit = size / 24;
            auto at = [&](const osg::Vec2 &p)
            { return middle + osg::Vec2(p.x() - 12, 12 - p.y()) * unit; };
            for (const std::vector<osg::Vec2> &points : icon.lines)
            {
                for (size_t i = 1; i < points.size(); ++i)
                {
                    shapes.line(at(points[i - 1]), at(points[i]), 2 * unit, color);
                }
            }
            for (const osg::Vec4 &box : icon.boxes)
            {
                const osg::Vec2 corner = at({box.x(), box.y() + box.w()});
                shapes.box(corner.x(), corner.y(), box.z() * unit, box.w() * unit, color);
            }
        }

        void drawItems()
        {
            _itemShapes.clear();
            for (Key &key : _keys)
            {
                const Box box = itemBox(key);
                if (key.glyph.valid())
                {
                    key.glyph->setText("");
                }
                if (onSide(key.edge))
                {
                    drawOnSide(key, box);
                }
                else
                {
                    drawOnLong(key, box);
                }
                if (key.item.steps > 0)
                {
                    drawDots(key, box);
                }
                else if (key.item.line)
                {
                    drawLine(key.edge, box, *key.item.line);
                }
                if (key.item.arrows)
                {
                    drawArrows(key, box);
                }
            }
            _itemShapes.commit();
        }

        const std::string &labelOf(const MenuItem &item) const
        {
            return _alt && !item.altLabel.empty() ? item.altLabel : item.label;
        }

        // These keys are too low for two.
        static std::string oneLine(std::string words)
        {
            std::replace(words.begin(), words.end(), '\n', ' ');
            return words;
        }

        // The icon over the label.
        void drawOnSide(Key &key, const Box &box)
        {
            const osg::Vec4 color = key.item.enabled ? ink() : grey();
            const osg::Vec2 middle = box.middle();
            const bool icon = setGlyph(key.glyph, _content, key.item.icon, SIDE_ICON, color) > 0;
            const std::string &label = labelOf(key.item);
            const bool twoLines = label.find('\n') != std::string::npos;
            if (icon)
            {
                const float up = label.empty() ? 0 : twoLines ? ICON_UP_TWO : ICON_UP;
                drawIcon(_itemShapes, key.glyph, key.item.icon, middle + osg::Vec2(0, up), SIDE_ICON, color);
            }
            const float down = !icon ? 0 : twoLines ? LABEL_DOWN_TWO : LABEL_DOWN;
            key.label->setPosition(osg::Vec3(middle.x(), middle.y() - down, 0));
            const float margin = key.item.line ? LINE_EDGE + LINE + LINE_GAP : MARGIN;
            write(*key.label, label, SIDE_LABEL, box.width - 2 * margin, color);
        }

        // The icon beside the label, the two in the middle.
        void drawOnLong(Key &key, const Box &box)
        {
            const osg::Vec4 color = key.item.enabled ? ink() : grey();
            const osg::Vec2 middle = longMiddle(key.edge, box);
            const float icon = setGlyph(key.glyph, _content, key.item.icon, LONG_ICON, color);
            const float beside = icon > 0 ? icon + ICON_GAP : 0;
            const float arrows = key.item.arrows ? 2 * ARROW_END : 0;
            const float width = write(*key.label, oneLine(labelOf(key.item)), LONG_LABEL,
                                      box.width - 2 * MARGIN - beside - arrows, color);
            // An icon alone is in the middle.
            const bool alone = width <= 0;
            key.label->setPosition(osg::Vec3(middle.x() + beside / 2, middle.y(), 0));
            if (icon > 0)
            {
                drawIcon(_itemShapes, key.glyph, key.item.icon,
                         middle - osg::Vec2(alone ? 0 : (width + ICON_GAP) / 2, 0), LONG_ICON, color);
            }
        }

        void drawLine(Edge edge, const Box &box, const osg::Vec4 &color)
        {
            if (onSide(edge))
            {
                const float x = edge == Edge::LEFT ? box.x + box.width - LINE_EDGE - LINE : box.x + LINE_EDGE;
                _itemShapes.box(x, box.y + LINE_END, LINE, box.height - 2 * LINE_END, color);
                return;
            }
            const float y = edge == Edge::TOP ? box.y + LINE_EDGE : box.y + box.height - LINE_EDGE - LINE;
            _itemShapes.box(box.x + LINE_END, y, box.width - 2 * LINE_END, LINE, color);
        }

        // Along the line's place: up a side key, left to right on the others.
        void drawDots(const Key &key, const Box &box)
        {
            const osg::Vec4 color = key.item.line.value_or(ink());
            const int last = std::max(1, key.item.steps - 1);
            for (int i = 0; i < key.item.steps; ++i)
            {
                const float at = static_cast<float>(i) / last;
                osg::Vec2 middle;
                if (onSide(key.edge))
                {
                    middle.x() = key.edge == Edge::LEFT ? box.x + box.width - LINE_EDGE - LINE / 2
                                                        : box.x + LINE_EDGE + LINE / 2;
                    middle.y() = box.y + DOTS_END + at * (box.height - 2 * DOTS_END);
                }
                else
                {
                    middle.x() = box.x + DOTS_END + at * (box.width - 2 * DOTS_END);
                    middle.y() = key.edge == Edge::TOP ? box.y + LINE_EDGE + LINE / 2
                                                       : box.y + box.height - LINE_EDGE - LINE / 2;
                }
                _itemShapes.disc(middle, DOT, i == key.item.step ? color : grey());
            }
        }

        void drawArrows(const Key &key, const Box &box)
        {
            const osg::Vec4 color = key.item.enabled ? key.item.line.value_or(ink()) : grey();
            const osg::Vec2 middle = onSide(key.edge) ? box.middle() : longMiddle(key.edge, box);
            for (const float way : {-1.0f, 1.0f})
            {
                const osg::Vec2 ahead = onSide(key.edge) ? osg::Vec2(0, way) : osg::Vec2(way, 0);
                const osg::Vec2 across(-ahead.y(), ahead.x());
                const float half = (onSide(key.edge) ? box.height : box.width) / 2;
                const osg::Vec2 at = middle + ahead * (half - ARROW_END);
                _itemShapes.triangle(at - ahead * (ARROW / 4) - across * (ARROW / 2),
                                     at - ahead * (ARROW / 4) + across * (ARROW / 2), at + ahead * (ARROW * 0.66f), color);
            }
        }

        // Its icon, or the burger, its outer bars turning into a cross as the
        // menu comes.
        void drawOpener(float shown)
        {
            if (_options.opener < 0)
            {
                return;
            }
            const osg::Vec4 on = _travel > 0 ? ink() : INK;
            const osg::Vec4 off = _travel > 0 ? grey() : GREY;
            const osg::Vec4 color = _openerEnabled ? on : off;
            const Box box = keyBox(_options.edge, _options.opener);
            const std::string &name = _open ? _options.openName : _options.name;
            const bool side = vertical();
            const float size = side ? SIDE_ICON : LONG_ICON;
            const float wide = setGlyph(_openerGlyph, _openerLayer, _options.icon, size, color);
            const bool icon = wide > 0;
            const float bar = side ? SIDE_BAR : icon ? wide : LONG_BAR;
            const float gap = side ? SIDE_BAR_GAP : LONG_BAR_GAP;
            osg::Vec2 burger;
            osg::Vec2 label;
            if (side)
            {
                write(*_name, name, SIDE_LABEL, box.width - 2 * MARGIN, color);
                // A second line goes under the first: the burger stays put.
                const auto breaks = std::count(name.begin(), name.end(), '\n');
                burger = box.middle() + osg::Vec2(0, icon ? ICON_UP : OPENER_UP);
                label = box.middle() - osg::Vec2(0, (icon ? LABEL_DOWN : OPENER_UP) + breaks * SIDE_LABEL / 2);
            }
            else
            {
                const float beside = bar + ICON_GAP;
                const float width = write(*_name, oneLine(name), LONG_LABEL, box.width - 2 * MARGIN - beside, color);
                const osg::Vec2 middle = longMiddle(_options.edge, box);
                burger = middle - osg::Vec2((width + ICON_GAP) / 2, 0);
                label = middle + osg::Vec2(beside / 2, 0);
            }
            _name->setPosition(osg::Vec3(label.x(), label.y(), 0));

            _openerShapes.clear();
            if (icon)
            {
                drawIcon(_openerShapes, _openerGlyph, _options.icon, burger, size, color);
                _openerShapes.commit();
                return;
            }
            const float turn = -shown * static_cast<float>(osg::PI_4);
            for (int which : {1, 0, -1})
            {
                const float half = (bar - BAR_THICK) / 2 * (which == 0 ? 1 - shown : 1);
                if (half <= 0)
                {
                    continue;
                }
                const osg::Vec2 centre = burger + osg::Vec2(0, which * gap * (1 - shown));
                const osg::Vec2 along = osg::Vec2(std::cos(turn * which), std::sin(turn * which)) * half;
                _openerShapes.line(centre - along, centre + along, BAR_THICK, color);
            }
            _openerShapes.commit();
        }

        const Host *_host;
        Options _options;

        Shapes _sheetShapes;
        Shapes _itemShapes;
        Shapes _openerShapes;
        osg::ref_ptr<osg::PositionAttitudeTransform> _sheet;
        osg::ref_ptr<osg::Group> _sheetLayer;
        osg::ref_ptr<osg::Group> _content;
        osg::ref_ptr<osg::Group> _openerLayer;
        osg::ref_ptr<osgText::Text> _name;
        osg::ref_ptr<osgText::Text> _openerGlyph;
        std::vector<Key> _keys;

        bool _open = false;
        bool _alt = false;
        bool _openerEnabled = true;
        bool _dirty = true;
        // 0 closed, 1 open.
        float _travel = 0;
        Clock::time_point _movedAt = Clock::now();
    };
}
