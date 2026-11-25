#pragma once

#include <karl/sdk.h>

#include <osg/Geometry>
#include <osg/Group>
#include <osgText/Text>

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace morph
{
    constexpr int PARAMS = 7;
    constexpr int SLOTS = 8;

    struct Config
    {
        // Names the saved state, so two Morphs keep their own.
        std::string id = "morph";
        // Parameter knob i sends CC ccBase + i.
        int ccBase = 30;
        int port = 0;
        int channel = 1;
        // How long a recall takes to reach its snapshot, 0 = a jump.
        float glideMs = 0;
    };

    struct Param
    {
        int encoder = -1;
        float x = 0, y = 0;
        // The knob, in radians, as last read. NAN until the first reading.
        float knob = NAN;
        // Turn gathered toward the next step, in radians.
        float gathered = 0;
        // The live value, 0..127. Fractional while morphing or gliding.
        float value = 64;
        // What went out last, so only a change is sent.
        int sent = -1;

        osg::ref_ptr<osgText::Text> label;
        std::string shownLabel;
        bool shownDirty = false;
    };

    struct Snapshot
    {
        bool stored = false;
        std::array<int, PARAMS> values{};
    };

    // A snapshot key: tap recalls, ALT + tap stores, ALT + hold clears.
    struct SnapKey
    {
        int key = -1;
        // ALT was down when the key went down: the release stores, unless a
        // hold already cleared.
        bool altPush = false;
        bool cleared = false;
        float flash = 0;
        std::string shownLabel;
        uint32_t shownColor = 0xffffffff;
    };

    // A few vertices rebuilt every frame: one geometry, one primitive.
    struct Mesh
    {
        osg::ref_ptr<osg::Geometry> geometry;
        osg::ref_ptr<osg::Vec3Array> vertices;
        osg::ref_ptr<osg::Vec4Array> colors;

        void create(GLenum mode);
        void clear();
        void add(const osg::Vec3 &vertex, const osg::Vec4 &color);
        void commit();
    };

    // Where the morph knob sits: between two neighbouring stored snapshots
    // (indices into the stored ones, in slot order), `mix` of the way.
    struct Blend
    {
        int count = 0;
        int a = 0, b = 0;
        float mix = 0;
    };

    /**
     * Seven parameter knobs, each a CC, and an eighth that morphs between up
     * to eight snapshots of them (A..H on the snapshot keys). The morph runs
     * through the stored snapshots in order, blending every parameter
     * linearly between neighbours; a parameter turned meanwhile keeps its
     * live value, shown as edited until stored or morphed again.
     *
     * Around each parameter: its value ring, and a tick for every stored
     * snapshot's value. Around MORPH: the slots and where it is. Between the
     * knobs, the snapshots as points over the two parameters touched last.
     */
    class Morph
    {
    public:
        Morph(const karl::sdk::Host *host, osg::Group *root, const Config &config);
        ~Morph();

        void frame(const karl::sdk::Input &input, float dt);
        void tick(float dt);

    private:
        void buildPanel();
        void handleKeys(const karl::sdk::Input &input);
        void handleKnobs(const karl::sdk::Input &input);
        void turnParam(int index, float turned);
        void turnMorph(float turned);
        void recall(int slot);
        void store(int slot);
        void clear(int slot);
        void applyBlend();
        std::vector<int> storedSlots() const;
        Blend blend() const;
        // Every parameter at the morph's position, or the live values when
        // nothing is stored.
        std::array<float, PARAMS> blendedValues() const;
        bool isDirty(int index, const std::array<float, PARAMS> &blended) const;
        // Where the morph would be standing on `slot` once it is stored.
        float positionOf(int slot) const;
        int nearestSlot() const;
        osg::Vec4 blendColor() const;
        void output();
        void markDirty();
        std::string storagePath() const;
        void load();
        void seed();
        void save();
        void draw();
        void drawConstellation(const std::array<float, PARAMS> &blended);
        void refreshTexts();
        void refreshKeys(bool alt);
        void setKeyColor(int key, karl::sdk::Rgb color, uint32_t &shown);

        const karl::sdk::Host *_host;
        Config _config;
        osg::ref_ptr<osg::Group> _scene;
        bool _ready = false;

        std::vector<Param> _params;
        std::array<Snapshot, SLOTS> _snapshots{};
        std::array<SnapKey, SLOTS> _keys{};

        // The morph knob.
        int _morphEncoder = -1;
        float _morphX = 0, _morphY = 0;
        float _morphKnob = NAN;
        float _morphGathered = 0;
        // 0..1 across the stored snapshots, first to last.
        float _position = 0;

        // A recall gliding from `_glideFrom` to `_glideTo`.
        float _glideLeft = 0;
        std::array<float, PARAMS> _glideFrom{};
        std::array<float, PARAMS> _glideTo{};

        // The constellation's axes: the two parameters touched last.
        int _axisX = 0;
        int _axisY = 1;
        bool _hasGap = false;
        osg::Vec3 _gap;

        bool _dirty = false;
        float _saveIn = 0;

        Mesh _lines;
        Mesh _ticks;
        Mesh _bodies;
        osg::ref_ptr<osgText::Text> _title;
        osg::ref_ptr<osgText::Text> _status;
        osg::ref_ptr<osgText::Text> _morphLabel;
        osg::ref_ptr<osgText::Text> _axisXLabel;
        osg::ref_ptr<osgText::Text> _axisYLabel;
        std::array<osg::ref_ptr<osgText::Text>, SLOTS> _slotLetters;
        std::string _shownStatus;
        std::string _shownMorph;
        std::string _shownAxes;
    };
}
