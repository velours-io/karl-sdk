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

        bool empty() const { return lines.empty() && boxes.empty(); }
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
    };

    class SideMenu
    {
    public:
        struct Options
        {
            // LEFT, RIGHT, TOP or BOTTOM: where it comes from.
            Edge edge = Edge::LEFT;
            // The key that opens and closes it, a slot of that edge, and its
            // name ("NEW\nTRACK": on two lines), closed and open.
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
        };

        // KARL writes nothing on the key and keeps its LED in the key's color.
        // With an empty label the LED is off.
        static constexpr const char *BLANK = " ";

        // `root` covers the whole display.
        SideMenu(const Host *host, osg::Group *root, Options options)
            : _host(host), _options(std::move(options))
        {
            _options.size = std::clamp(_options.size, 1, (vertical() ? COLUMNS : ROWS) + 1);
            _openerLayer = addLayer(root, _options.bin);
            _openerLayer->addChild(_openerShapes.geometry);
            _name = makeText(_openerLayer);

            _sheet = new osg::PositionAttitudeTransform;
            root->addChild(_sheet);
            addLayer(_sheet, _options.bin + 1)->addChild(_sheetShapes.geometry);
            _content = addLayer(_sheet, _options.bin + 2);
            _content->addChild(_itemShapes.geometry);
            for (const Edge edge : {Edge::LEFT, Edge::RIGHT, Edge::TOP, Edge::BOTTOM})
            {
                for (int slot = 0; slot < slotsOn(edge); ++slot)
                {
                    if (reaches(edge, slot) && !isOpener(edge, slot))
                    {
                        _keys.push_back({edge, slot, {}, makeText(_content)});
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

        void setOpen(bool open)
        {
            _open = open;
            _movedAt = Clock::now();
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
            const int deep = _options.size - 1;
            switch (_options.edge)
            {
            case Edge::LEFT:
                return _open && column < deep;
            case Edge::RIGHT:
                return _open && column >= COLUMNS - deep;
            case Edge::TOP:
                return _open && row < deep;
            default:
                return _open && row >= ROWS - deep;
            }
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

        // KARL's panel: 4 rows of 6 knobs, eight keys down each side (two a
        // row), twelve over and under (two a column). The keys over and under
        // reach a little into the knobs' cells.
        static constexpr int ROWS = 4;
        static constexpr int COLUMNS = 6;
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

        static osg::Vec4 ink() { return {0.9f, 0.91f, 0.94f, 1}; }
        static osg::Vec4 grey() { return {0.45f, 0.46f, 0.5f, 1}; }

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

        // In `room`, smaller when it has to be. Returns its width.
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
            return width * smaller / size;
        }

        static bool onSide(Edge edge) { return edge == Edge::LEFT || edge == Edge::RIGHT; }
        static int slotsOn(Edge edge) { return onSide(edge) ? SIDE_KEYS : LONG_KEYS; }
        bool vertical() const { return onSide(_options.edge); }
        bool isOpener(Edge edge, int slot) const { return edge == _options.edge && slot == _options.opener; }

        // Open, the menu is over this key: its own edge's, and those at both
        // ends of the knobs it takes, two a column or a row.
        bool reaches(Edge edge, int slot) const
        {
            if (edge == _options.edge)
            {
                return slot >= 0 && slot < slotsOn(edge);
            }
            if (onSide(edge) == vertical())
            {
                return false;
            }
            const int deep = 2 * (_options.size - 1);
            const bool fromFirst = _options.edge == Edge::LEFT || _options.edge == Edge::TOP;
            return fromFirst ? slot >= 0 && slot < deep : slot >= slotsOn(edge) - deep && slot < slotsOn(edge);
        }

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

        static void drawIcon(Shapes &shapes, const MenuIcon &icon, const osg::Vec2 &middle, float size,
                             const osg::Vec4 &color)
        {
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
                const Box box = keyBox(key.edge, key.slot);
                if (onSide(key.edge))
                {
                    drawOnSide(key, box);
                }
                else
                {
                    drawOnLong(key, box);
                }
                if (key.item.line)
                {
                    drawLine(key.edge, box, *key.item.line);
                }
            }
            _itemShapes.commit();
        }

        const std::string &labelOf(const MenuItem &item) const
        {
            return _alt && !item.altLabel.empty() ? item.altLabel : item.label;
        }

        // The icon over the label.
        void drawOnSide(Key &key, const Box &box)
        {
            const osg::Vec4 color = key.item.enabled ? ink() : grey();
            const osg::Vec2 middle = box.middle();
            const bool icon = !key.item.icon.empty();
            if (icon)
            {
                drawIcon(_itemShapes, key.item.icon, middle + osg::Vec2(0, ICON_UP), SIDE_ICON, color);
            }
            key.label->setPosition(osg::Vec3(middle.x(), icon ? middle.y() - LABEL_DOWN : middle.y(), 0));
            write(*key.label, labelOf(key.item), SIDE_LABEL, box.width - 2 * MARGIN, color);
        }

        // The icon beside the label, the two in the middle.
        void drawOnLong(Key &key, const Box &box)
        {
            const osg::Vec4 color = key.item.enabled ? ink() : grey();
            const osg::Vec2 middle = longMiddle(key.edge, box);
            const float beside = key.item.icon.empty() ? 0 : LONG_ICON + ICON_GAP;
            const float width = write(*key.label, labelOf(key.item), LONG_LABEL, box.width - 2 * MARGIN - beside, color);
            key.label->setPosition(osg::Vec3(middle.x() + beside / 2, middle.y(), 0));
            if (beside > 0)
            {
                drawIcon(_itemShapes, key.item.icon, middle - osg::Vec2((width + ICON_GAP) / 2, 0), LONG_ICON, color);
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

        // Its icon, or the burger, its outer bars turning into a cross as the
        // menu comes.
        void drawOpener(float shown)
        {
            const osg::Vec4 color = _openerEnabled ? ink() : grey();
            const Box box = keyBox(_options.edge, _options.opener);
            const std::string &name = _open ? _options.openName : _options.name;
            const bool side = vertical();
            const bool icon = !_options.icon.empty();
            const float bar = side ? SIDE_BAR : icon ? LONG_ICON : LONG_BAR;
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
                const float width = write(*_name, name, LONG_LABEL, box.width - 2 * MARGIN - beside, color);
                const osg::Vec2 middle = longMiddle(_options.edge, box);
                burger = middle - osg::Vec2((width + ICON_GAP) / 2, 0);
                label = middle + osg::Vec2(beside / 2, 0);
            }
            _name->setPosition(osg::Vec3(label.x(), label.y(), 0));

            _openerShapes.clear();
            if (icon)
            {
                drawIcon(_openerShapes, _options.icon, burger, side ? SIDE_ICON : LONG_ICON, color);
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
        osg::ref_ptr<osg::Group> _content;
        osg::ref_ptr<osg::Group> _openerLayer;
        osg::ref_ptr<osgText::Text> _name;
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
