// A menu that slides over the left or right keys, as an app's side drawer:
// one background for the whole column, a name a key, with an icon or without.
// The key that opens it shows a burger, which turns into a cross.
//
// Drawing only, all inside the plugin: it needs nothing of KARL beyond sdk.h.
// The plugin claims the keys and reads their presses as usual. Under what the
// menu draws, give a key the label SideMenu::BLANK and KeyStyle::PLAIN.
//
//   _menu = std::make_unique<karl::sdk::SideMenu>(host, root, options);
//   _menu->setItem(2, {"CREATE", "", karl::sdk::icons::plus()});
//   _menu->setOpen(!_menu->isOpen()); // the opener's press
//   _menu->frame();                   // every Surface::frame
#pragma once

#include <karl/sdk.h>

#include <osg/BlendFunc>
#include <osg/Geometry>
#include <osg/PositionAttitudeTransform>
#include <osgText/Text>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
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
        // The key's second job, none when empty. It takes the label's place
        // while ALT is held; on a wide menu it always shows, under the label.
        std::string altLabel;
        // None: the label alone.
        MenuIcon icon;
        // Grey when false.
        bool enabled = true;
    };

    class SideMenu
    {
    public:
        struct Options
        {
            // LEFT or RIGHT. The menu covers its eight keys.
            Edge edge = Edge::LEFT;
            // The slot of the key that opens and closes it, and its name.
            int opener = 0;
            std::string name = "MENU";
            // Out to the first knobs, icons beside the labels. Off: as wide as
            // the keys, icons over the labels.
            bool wide = false;
            osg::Vec4 background{0.176f, 0.18f, 0.204f, 1};
            // Its render bins: this one and the two after, over the rest.
            int bin = 20;
        };

        // KARL writes nothing on the key and keeps its LED in the key's color.
        // With an empty label the LED is off.
        static constexpr const char *BLANK = " ";

        // `root` covers the whole display.
        SideMenu(const Host *host, osg::Group *root, Options options)
            : _host(host), _options(std::move(options)), _sheetShapes(_options.bin), _itemShapes(_options.bin + 1),
              _openerShapes(_options.bin + 2)
        {
            const bool left = _options.edge == Edge::LEFT;
            _keyWidth = left ? LEFT_KEY : RIGHT_KEY;
            _keyX = left ? 0 : _host->width - RIGHT_KEY;
            _width = _options.wide ? WIDE : _keyWidth;
            _x = left ? 0 : _host->width - _width;

            _sheet = new osg::PositionAttitudeTransform;
            _sheet->addChild(_sheetShapes.geometry);
            _sheet->addChild(_itemShapes.geometry);
            osg::Group *labels = addTextLayer(_sheet, _options.bin + 1);
            for (Row &row : _rows)
            {
                row.label = makeText(labels);
                row.alt = makeText(labels);
            }
            root->addChild(_sheet);
            root->addChild(_openerShapes.geometry);
            _name = makeText(addTextLayer(root, _options.bin + 2));
            drawSheet();
            frame();
        }

        SideMenu(const SideMenu &) = delete;
        SideMenu &operator=(const SideMenu &) = delete;

        void setItem(int slot, MenuItem item)
        {
            if (slot < 0 || slot >= KEYS)
            {
                return;
            }
            _rows[slot].item = std::move(item);
            _dirty = true;
        }

        void setOpen(bool open)
        {
            _open = open;
            _movedAt = Clock::now();
            _dirty = true;
        }

        // Closed as soon as setOpen says so: the keys have their own jobs back
        // while the menu slides out over them.
        bool isOpen() const { return _open; }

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
            const float away = (1 - shown) * (_width + (_options.wide ? SHADOW : 0));
            _sheet->setPosition(osg::Vec3(_options.edge == Edge::LEFT ? -away : away, 0, 0));
            _sheet->setNodeMask(_travel > 0 ? ~0u : 0u);
            if (_dirty)
            {
                _dirty = false;
                drawItems();
            }
            drawOpener(shown);
        }

    private:
        using Clock = std::chrono::steady_clock;

        // KARL's side keys: eight an edge, between the rows of top and bottom
        // keys.
        static constexpr int KEYS = 8;
        static constexpr float LEFT_KEY = 71.25f;
        static constexpr float RIGHT_KEY = 75.25f;
        static constexpr float KEY_HEIGHT = 94.5f;
        static constexpr float EDGE_HEIGHT = 22;
        static constexpr float GAP = 2;

        // Short of the first knobs, which hide what is under them.
        static constexpr float WIDE = 116;
        static constexpr float SHADOW = 22;
        static constexpr float RADIUS = 6;
        static constexpr float SLIDE_MS = 200;

        static constexpr float LABEL_SIZE = 12;
        static constexpr float ALT_SIZE = 11;
        static constexpr float MIN_SIZE = 8;
        static constexpr float MARGIN = 5;
        static constexpr float ICON = 22;
        // An icon over its label: their middles from the key's.
        static constexpr float ICON_UP = 11;
        static constexpr float LABEL_DOWN = 15;
        // An icon beside its label, on a wide menu.
        static constexpr float WIDE_ICON = 18;
        static constexpr float WIDE_ICON_X = 20;
        static constexpr float WIDE_LABEL_X = 38;
        static constexpr float WIDE_LINE = 7;
        // The burger: three bars, and how far apart.
        static constexpr float BAR = 20;
        static constexpr float BAR_GAP = 6;
        static constexpr float BAR_THICK = 2;
        static constexpr float OPENER_UP = 12;

        static osg::Vec4 ink() { return {0.9f, 0.91f, 0.94f, 1}; }
        static osg::Vec4 grey() { return {0.45f, 0.46f, 0.5f, 1}; }
        static osg::Vec4 amber() { return {1.0f, 0.7f, 0.1f, 1}; }

        struct Row
        {
            MenuItem item;
            osg::ref_ptr<osgText::Text> label;
            osg::ref_ptr<osgText::Text> alt;
        };

        // Triangles with a colour a corner, in one render bin.
        struct Shapes
        {
            osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
            osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
            osg::ref_ptr<osg::Vec4Array> colors = new osg::Vec4Array;

            explicit Shapes(int bin)
            {
                geometry->setDataVariance(osg::Object::DYNAMIC);
                geometry->setUseDisplayList(false);
                geometry->setUseVertexBufferObjects(true);
                geometry->setVertexArray(vertices);
                geometry->setColorArray(colors, osg::Array::BIND_PER_VERTEX);
                geometry->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLES, 0, 0));
                osg::StateSet *state = geometry->getOrCreateStateSet();
                state->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
                state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF);
                state->setMode(GL_BLEND, osg::StateAttribute::ON);
                state->setAttributeAndModes(new osg::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA));
                state->setRenderBinDetails(bin, "RenderBin");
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

            void corner(const osg::Vec2 &at, const osg::Vec4 &color)
            {
                vertices->push_back({at.x(), at.y(), 0});
                colors->push_back(color);
            }

            void triangle(const osg::Vec2 &a, const osg::Vec2 &b, const osg::Vec2 &c, const osg::Vec4 &color)
            {
                corner(a, color);
                corner(b, color);
                corner(c, color);
            }

            // From one colour at its left to another at its right.
            void box(float x, float y, float w, float h, const osg::Vec4 &from, const osg::Vec4 &to)
            {
                corner({x, y}, from);
                corner({x + w, y}, to);
                corner({x + w, y + h}, to);
                corner({x, y}, from);
                corner({x + w, y + h}, to);
                corner({x, y + h}, from);
            }

            void box(float x, float y, float w, float h, const osg::Vec4 &color) { box(x, y, w, h, color, color); }

            // A part of a disc, from one angle to another.
            void slice(const osg::Vec2 &at, float radius, double from, double to, const osg::Vec4 &color)
            {
                constexpr int STEPS = 10;
                auto on = [&](int i)
                {
                    const double a = from + (to - from) * i / STEPS;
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
                slice(a, thick / 2, 0, 2 * osg::PI, color);
                slice(b, thick / 2, 0, 2 * osg::PI, color);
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
        static osg::Group *addTextLayer(osg::Group *parent, int bin)
        {
            osg::ref_ptr<osg::Group> layer = new osg::Group;
            osg::StateSet *state = layer->getOrCreateStateSet();
            state->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);
            state->setRenderBinDetails(bin, "RenderBin", osg::StateSet::OVERRIDE_RENDERBIN_DETAILS);
            parent->addChild(layer);
            return layer;
        }

        osg::ref_ptr<osgText::Text> makeText(osg::Group *layer)
        {
            osg::ref_ptr<osgText::Text> text = _host->makeText(_host, "", LABEL_SIZE, Font::REGULAR);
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
            const float smaller = std::max(size * room / width, MIN_SIZE);
            text.setCharacterSize(smaller);
            return width * smaller / size;
        }

        static float mix(float a, float b, float t) { return a + (b - a) * t; }

        float middleOf(int slot) const { return _host->height - EDGE_HEIGHT - KEY_HEIGHT * (slot + 0.5f); }

        // One plate for the column, its corners round towards the knobs.
        void drawSheet()
        {
            const bool left = _options.edge == Edge::LEFT;
            const osg::Vec4 &color = _options.background;
            const float bottom = EDGE_HEIGHT + GAP;
            const float height = KEYS * KEY_HEIGHT - 2 * GAP;
            const float inner = left ? _x + _width - RADIUS : _x;
            const float turn = left ? _x + _width - RADIUS : _x + RADIUS;
            _sheetShapes.box(left ? _x : _x + RADIUS, bottom, _width - RADIUS, height, color);
            _sheetShapes.box(inner, bottom + RADIUS, RADIUS, height - 2 * RADIUS, color);
            const double top = left ? 0 : osg::PI_2;
            const double under = left ? -osg::PI_2 : osg::PI;
            _sheetShapes.slice({turn, bottom + height - RADIUS}, RADIUS, top, top + osg::PI_2, color);
            _sheetShapes.slice({turn, bottom + RADIUS}, RADIUS, under, under + osg::PI_2, color);
            if (_options.wide)
            {
                const osg::Vec4 dark(0, 0, 0, 0.5f), none(0, 0, 0, 0);
                _sheetShapes.box(left ? _x + _width : _x - SHADOW, bottom, SHADOW, height, left ? dark : none,
                                 left ? none : dark);
            }
            _sheetShapes.commit();
        }

        void drawIcon(const MenuIcon &icon, const osg::Vec2 &middle, float size, const osg::Vec4 &color)
        {
            const float unit = size / 24;
            auto at = [&](const osg::Vec2 &p)
            { return middle + osg::Vec2(p.x() - 12, 12 - p.y()) * unit; };
            for (const std::vector<osg::Vec2> &points : icon.lines)
            {
                for (size_t i = 1; i < points.size(); ++i)
                {
                    _itemShapes.line(at(points[i - 1]), at(points[i]), 2 * unit, color);
                }
            }
            for (const osg::Vec4 &box : icon.boxes)
            {
                const osg::Vec2 corner = at({box.x(), box.y() + box.w()});
                _itemShapes.box(corner.x(), corner.y(), box.z() * unit, box.w() * unit, color);
            }
        }

        void drawItems()
        {
            _itemShapes.clear();
            for (int slot = 0; slot < KEYS; ++slot)
            {
                if (_options.wide)
                {
                    drawWide(_rows[slot], middleOf(slot));
                }
                else
                {
                    drawNarrow(_rows[slot], middleOf(slot));
                }
            }
            _itemShapes.commit();
        }

        void drawNarrow(Row &row, float y)
        {
            const MenuItem &item = row.item;
            const osg::Vec4 color = item.enabled ? ink() : grey();
            const float x = _keyX + _keyWidth / 2;
            const bool icon = !item.icon.empty();
            if (icon)
            {
                drawIcon(item.icon, {x, y + ICON_UP}, ICON, color);
            }
            row.label->setAlignment(osgText::Text::CENTER_CENTER);
            row.label->setPosition(osg::Vec3(x, icon ? y - LABEL_DOWN : y, 0));
            write(*row.label, _alt && !item.altLabel.empty() ? item.altLabel : item.label, LABEL_SIZE,
                  _keyWidth - 2 * MARGIN, color);
        }

        void drawWide(Row &row, float y)
        {
            const MenuItem &item = row.item;
            const bool icon = !item.icon.empty();
            const bool second = !item.altLabel.empty();
            const osg::Vec4 on = item.enabled ? ink() : grey();
            if (icon)
            {
                drawIcon(item.icon, {_x + WIDE_ICON_X, y}, WIDE_ICON, on);
            }
            const float x = _x + (icon ? WIDE_LABEL_X : WIDE_ICON_X - WIDE_ICON / 2);
            const float room = _x + _width - MARGIN - x;
            // ALT held: the second job is the one the key does.
            row.label->setAlignment(osgText::Text::LEFT_CENTER);
            row.label->setPosition(osg::Vec3(x, second ? y + WIDE_LINE : y, 0));
            write(*row.label, item.label, LABEL_SIZE, room, second && _alt ? grey() : on);
            row.alt->setAlignment(osgText::Text::LEFT_CENTER);
            row.alt->setPosition(osg::Vec3(x, y - WIDE_LINE, 0));
            write(*row.alt, item.altLabel, ALT_SIZE, room, _alt ? on : amber());
        }

        // The burger, its outer bars turning into a cross as the menu comes.
        void drawOpener(float shown)
        {
            const osg::Vec4 color = _openerEnabled ? ink() : grey();
            const float middle = _keyX + _keyWidth / 2;
            const float y = middleOf(_options.opener);
            _name->setAlignment(osgText::Text::CENTER_CENTER);
            const float width = write(*_name, _open ? "CLOSE" : _options.name, LABEL_SIZE, _keyWidth - 2 * MARGIN, color);
            // On a wide menu they go from one over the other to side by side.
            const float aside = _options.wide ? shown : 0;
            const osg::Vec2 icon(mix(middle, _x + WIDE_ICON_X, aside), mix(y + OPENER_UP, y, aside));
            const osg::Vec2 name(mix(middle, _x + WIDE_LABEL_X + width / 2, aside), mix(y - OPENER_UP, y, aside));
            _name->setPosition(osg::Vec3(name.x(), name.y(), 0));

            _openerShapes.clear();
            const float turn = -shown * static_cast<float>(osg::PI_4);
            for (int bar : {1, 0, -1})
            {
                const float half = (BAR - BAR_THICK) / 2 * (bar == 0 ? 1 - shown : 1);
                if (half <= 0)
                {
                    continue;
                }
                const osg::Vec2 centre = icon + osg::Vec2(0, bar * BAR_GAP * (1 - shown));
                const osg::Vec2 along = osg::Vec2(std::cos(turn * bar), std::sin(turn * bar)) * half;
                _openerShapes.line(centre - along, centre + along, BAR_THICK, color);
            }
            _openerShapes.commit();
        }

        const Host *_host;
        Options _options;
        float _keyX = 0;
        float _keyWidth = 0;
        float _x = 0;
        float _width = 0;

        Shapes _sheetShapes;
        Shapes _itemShapes;
        Shapes _openerShapes;
        osg::ref_ptr<osg::PositionAttitudeTransform> _sheet;
        osg::ref_ptr<osgText::Text> _name;
        std::array<Row, KEYS> _rows;

        bool _open = false;
        bool _alt = false;
        bool _openerEnabled = true;
        bool _dirty = true;
        // 0 closed, 1 open.
        float _travel = 0;
        Clock::time_point _movedAt = Clock::now();
    };
}
