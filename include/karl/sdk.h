// KARL plugin SDK: the whole contract between KARL and a plugin.
//
// A plugin is a shared library (.so on the unit) that exports karl_plugin().
// It draws with OpenSceneGraph under the root it is given and talks to KARL
// only through the tables below. Only plain data, const char * and osg types
// cross the boundary, so the plugin's own STL or json library never matters.
//
// The tables are append-only: KARL adds functions at the end and sets `size`,
// so a plugin built against an older header keeps working. KARL_SDK_ABI only
// changes when the compiler or the OSG version of the OS image does.
//
// Everything runs on KARL's UI thread. Strings passed in either direction are
// only valid for the duration of the call.
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace osg
{
    class Group;
}
namespace osgText
{
    class Text;
}

#define KARL_SDK_ABI 1
// This header's release. The minor number grows with what the tables gain
// (1.1: Surface::tick and Surface::clock, Live transport events; 1.2:
// Host::configKey, Plugin::manifest, surfaces placed by knob; 1.3: KARL's
// own controls in a surface, OSC and SysEx in, edge scrolling,
// Plugin::pages; 1.4: Live's object model through liveCall and liveWatch,
// track meters through liveMeter; 1.5: Host::setKeyStyle, setKeySlide; 1.6:
// Host::setPlainCorner);
// a KARL older than a field leaves it unused, which the size checks make
// safe.
#define KARL_SDK_VERSION "1.6.0"

#if defined(_WIN32)
#define KARL_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define KARL_PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace karl::sdk
{
    constexpr int ENCODERS = 24;
    constexpr int KEYS = 44;
    // The display, in KARL's units: x right, y up, (0, 0) bottom left.
    constexpr float DISPLAY_WIDTH = 1280.0f;
    constexpr float DISPLAY_HEIGHT = 800.0f;
    // A full turn of a knob, in Input::angle units.
    constexpr int ANGLE_RESOLUTION = 16384;

    // Where a key sits: edge and slot, as BUTTON_LEFT etc. in controls.json.
    // The corners are ALT (slot 0 or 1); a plugin can still claim them.
    enum class Edge : uint8_t
    {
        LEFT,
        RIGHT,
        TOP,
        BOTTOM,
        CORNER_TOP,
        CORNER_BOTTOM,
    };

    enum class KeyState : uint8_t
    {
        IDLE,
        PUSHED,       // the frame it went down
        PRESSED,      // held
        RELEASED,     // the frame it came up
        LONG_PUSHED,  // the frame a hold reached 400 ms
        LONG_PRESSED, // held past that
    };

    // How a claimed key wears its color (Host::setKeyStyle).
    enum class KeyStyle : uint8_t
    {
        LINE,   // a line along its inner edge, as KARL's own keys: it can be on or off
        FILLED, // the whole key in its color: on, and meant to be seen from afar
        PLAIN,  // no line: it acts and is never on, as BACK
        MUTED,  // no line, its label grey: nothing to do now
    };

    enum class Font : uint8_t
    {
        REGULAR,
        BOLD,
    };

    struct Rgb
    {
        uint8_t r, g, b;
    };

    // One frame of hardware, every key and knob, claimed or not.
    struct Input
    {
        // Absolute knob angle, 0..ANGLE_RESOLUTION-1, -1 = no reading yet.
        // The sensor's own reading: an untouched knob flickers by a tick.
        int32_t angle[ENCODERS];
        // Steps since the last frame.
        int32_t delta[ENCODERS];
        // By key index (Host::keyIndex).
        KeyState key[KEYS];
        // A corner key is held.
        bool alt;
    };

    enum class MidiType : uint8_t
    {
        CC,
        NOTE, // value = velocity, 0 = off
        PROGRAM_CHANGE,
    };

    struct MidiMessage
    {
        uint8_t port;
        MidiType type;
        uint8_t channel; // 1..16
        uint8_t number;  // CC, note or program
        uint8_t value;
    };

    // What KARL offers one surface. Every function takes this table first.
    // Valid from Surface::create until Surface::destroy.
    struct Host
    {
        uint32_t size;
        // KARL's own. Don't touch.
        void *context;

        // The surface's size: the knobs its control covers in controls.json
        // ("link": top left knob, "span": [columns, rows]), or "x" / "y" /
        // "width" / "height" in pixels, or the whole display by default. The
        // root draws in 0..width, 0..height and nothing outside it shows.
        float width;
        float height;

        // Layout. Indices are fixed by the hardware; ask, don't hard-code.
        // -1 when there is no such key or knob.
        int (*keyIndex)(const Host *host, Edge edge, int slot);
        int (*encoderIndex)(const Host *host, int row, int col); // row 0 = top
        // The middle of a knob, where KARL draws its own rings, in the
        // surface's coordinates.
        bool (*encoderCenter)(const Host *host, int encoder, float *x, float *y);

        // Keys. A claimed key is the plugin's: KARL's own control on it, if
        // the page has one, goes quiet and hidden until it is released, and
        // the key shows the plugin's label and color. `span` 2 makes a big
        // key over this slot and the next (start it on an even slot).
        // Claims end with the surface. A big key reports what either of its
        // slots does on `key` in Input.
        void (*claimKey)(const Host *host, int key, int span);
        void (*releaseKey)(const Host *host, int key);
        // On a claimed key only. The color is also the key's LED.
        void (*setLabel)(const Host *host, int key, const char *text);
        void (*setColor)(const Host *host, int key, Rgb color);

        // Knobs. A claimed knob no longer moves KARL's own control on it.
        void (*claimEncoder)(const Host *host, int encoder);
        void (*releaseEncoder)(const Host *host, int encoder);
        // The empty squares KARL draws under every knob. Shown again when the
        // surface goes.
        void (*showEncoderBackground)(const Host *host, bool show);

        // Text. makeText gives an osgText::Text in KARL's look, ready to add
        // under the root; hold it in an osg::ref_ptr. fontPath is for
        // styling text yourself with osgText.
        osgText::Text *(*makeText)(const Host *host, const char *text, float size, Font font);
        const char *(*fontPath)(const Host *host, Font font);

        // MIDI out. Ports as in controls.json, channel 1..16.
        void (*sendCC)(const Host *host, int port, int channel, int cc, int value);
        void (*sendNote)(const Host *host, int port, int channel, int note, int velocity);
        void (*sendMidi)(const Host *host, int port, const uint8_t *bytes, int length);
        // OSC out, through the configurator, to a target as in controls.json.
        void (*sendOsc)(const Host *host, const char *target, const char *address, float value);

        // KARL's events. A subscribed event comes in through Surface::event.
        void (*subscribe)(const Host *host, const char *event);
        void (*publish)(const Host *host, const char *event, const char *json);
        void (*goToPage)(const Host *host, const char *pageId);

        void (*log)(const Host *host, const char *message);
        // A folder that is the plugin's alone and survives restarts.
        const char *(*dataDir)(const Host *host);

        // Added in 1.2 (KARL 0.1.79): call through karl::sdk::configKey below,
        // which checks the field is there.
        // The key a role names in the control's "keys" object, as the
        // configurator writes it: "keys": {"play": ["BUTTON_BOTTOM", 0]}.
        // -1 when the role is not there or names no key.
        int (*configKey)(const Host *host, const char *role);

        // Added in 1.3 (KARL 0.1.83). Check with KARL_HAS(host, field).

        // KARL's own controls, drawn and played exactly like the ones in
        // controls.json: `json` is one control as written there, an Encoder
        // on a knob or a Button on a key ("link"), with its "name", "color",
        // "min", "max", "step", "valueItems", "centered", "alt" or a
        // MultipleEncoder's "encoders". Its "id" and those of the controls
        // inside it are the plugin's own: every function below takes them,
        // and Surface::controlChanged reports them. They only have to be
        // unique within the surface. The page's own control on that knob or
        // key goes quiet, as with a claim. False when it makes no control.
        bool (*addControl)(const Host *host, const char *json);
        // With the controls inside it.
        void (*removeControl)(const Host *host, const char *id);
        float (*controlValue)(const Host *host, const char *id);
        // Moves it without reporting it back through controlChanged.
        void (*setControlValue)(const Host *host, const char *id, float value);
        void (*setControlName)(const Host *host, const char *id, const char *name);
        void (*setControlColor)(const Host *host, const char *id, Rgb color);
        // The value as the control shows it, in place of its own readout.
        // Empty gives the readout back to the control.
        void (*setControlText)(const Host *host, const char *id, const char *text);
        // A MultipleEncoder's selected entry, 0 for the first.
        void (*selectEntry)(const Host *host, const char *id, int index);
        int (*selectedEntry)(const Host *host, const char *id);

        // OSC in, from a target as in controls.json: what arrives on
        // `address`, or on every address it starts with when it ends with
        // '*', comes in through Surface::oscIn. What the target already
        // said there comes in too, on the next frame.
        void (*watchOsc)(const Host *host, const char *target, const char *address);
        void (*unwatchOsc)(const Host *host, const char *target, const char *address);
        // The configurator link is up, so OSC can reach the target. The
        // "osc:reconnected" and "osc:disconnected" events say when it changes.
        bool (*oscConnected)(const Host *host);

        // Added in 1.4 (KARL 0.1.85). Check with KARL_HAS(host, liveCall).
        // Live's object model, through the "ableton" plugin and KARL's remote
        // script: namespaces, verbs and object ids as in the KARL
        // repository's docs/ableton-integration.md. Needs the "ableton"
        // plugin active.

        // Calls `name` ("get_prop", "set_prop", a handler of the script or
        // any Live API method) on object `nsid` of namespace `ns` ("song" and
        // "song-view" take ""), with `args` a JSON object or array. The
        // answer comes through Surface::liveReply under `request`, a number
        // of the plugin's choosing.
        void (*liveCall)(const Host *host, const char *ns, const char *nsid, const char *name, const char *args,
                         int request);
        // Surface::liveChanged gets the property's value each time it
        // changes (not its current value: read that with get_prop). Returns
        // the watch, > 0, or 0 when Live is not there. Every watch ends with
        // the link to Live (Surface::liveConnection) and with the surface.
        int (*liveWatch)(const Host *host, const char *ns, const char *nsid, const char *prop);
        void (*liveUnwatch)(const Host *host, int watch);
        bool (*liveConnected)(const Host *host);
        // A track's output level, 0..1, through Surface::liveChanged under
        // the returned watch, as a JSON number, each time it moves. Ended by
        // liveUnwatch, like a watch. Check with KARL_HAS(host, liveMeter).
        int (*liveMeter)(const Host *host, const char *trackId);

        // Added in 1.5 (KARL 0.1.86). Check with KARL_HAS(host, setKeyStyle).
        // How a claimed key wears its color, KeyStyle::LINE until set.
        void (*setKeyStyle)(const Host *host, int key, KeyStyle style);
        // Moves a claimed key's label sideways by `x` pixels, 0 its place: a
        // label sliding in from the screen's edge, a frame at a time.
        void (*setKeySlide)(const Host *host, int key, float x);

        // Added in 1.6 (KARL 0.1.87). Check with KARL_HAS(host, setPlainCorner).
        // The corner keys are ALT, and two of them held open KARL's config
        // page. With `plain` a claimed corner is a key like the others while
        // its page shows. Leave the user at least two that are ALT.
        void (*setPlainCorner)(const Host *host, int key, bool plain);
    };

    // A Host field the running KARL has: it is inside the table KARL filled.
#define KARL_HAS(table, field)                                                              \
    ((table)->size >= offsetof(std::remove_pointer_t<decltype(table)>, field) + sizeof((table)->field) && \
     (table)->field != nullptr)

    // One control type. KARL makes one instance per control of that type in
    // controls.json, and keeps it while its page exists.
    struct Surface
    {
        uint32_t size;
        // `config` is the control's object from controls.json, as JSON.
        // Return the instance, or null when it cannot start.
        void *(*create)(const Host *host, osg::Group *root, const char *config);
        // Once per frame while its page shows. `dt` in seconds.
        void (*frame)(void *self, const Input *input, float dt);
        // Every incoming message, page showing or not. May be null.
        void (*midiIn)(void *self, const MidiMessage *message);
        // A subscribed event. `json` is its data. May be null.
        void (*event)(void *self, const char *name, const char *json);
        void (*destroy)(void *self);
        // Once per frame whatever page shows (after `frame` when its page
        // does): for work driven by time alone, like a sequencer's clock.
        // May be null. Added after ABI 1 shipped: KARL checks `size`.
        void (*tick)(void *self, float dt);
        // MIDI clock, incoming or KARL's own Clock control, page showing or
        // not: 0 = Start, -1 = Stop, otherwise the 24 ppqn tick count since
        // the Start (Continue resumes the count). Ticks can arrive several to
        // a frame and only the last is passed, so derive the position from
        // the count rather than counting calls. May be null.
        void (*clock)(void *self, int tick);

        // Added in 1.3 (KARL 0.1.83), each may be null.
        // The user moved one of the surface's KARL controls (Host::addControl):
        // `id` is the plugin's own, for an "alt" or MultipleEncoder entry too.
        void (*controlChanged)(void *self, const char *id, float value);
        // A whole SysEx message from a device, F0 to F7, page showing or not.
        void (*sysexIn)(void *self, int port, const uint8_t *bytes, int length);
        // What a watched OSC address got (Host::watchOsc): its number, or 0,
        // and its text, or empty, as the target sent it.
        void (*oscIn)(void *self, const char *target, const char *address, float value, const char *text);
        // The arrows of an edge (BOTTOM: left and right, LEFT and RIGHT: up
        // and down) scroll what the surface shows instead of the page:
        // `direction` -1 back, 1 forward. Return true when it can go that
        // way; move only when `apply` is true.
        bool (*scrollEdge)(void *self, Edge edge, int direction, bool apply);

        // Added in 1.4 (KARL 0.1.85), each may be null.
        // The answer to Host::liveCall: Live's result as JSON, or when `ok`
        // is false the error as a JSON string.
        void (*liveReply)(void *self, int request, bool ok, const char *json);
        // A watched property changed (Host::liveWatch): its value as JSON.
        void (*liveChanged)(void *self, int watch, const char *json);
        // Live came or went. Every watch has ended either way: watch again on
        // `connected`.
        void (*liveConnection)(void *self, bool connected);
    };

    // Live's transport, for a surface that subscribes to it (the "ableton"
    // plugin must be active):
    //   subscribe(host, "live:transport") -> event "live:transport",
    //     {"connected": bool, "playing": bool, "tempo": float, "beats": float}
    //     on connect, start, stop and tempo change. "beats" is the song
    //     position when it started.
    //   publish(host, "live:transport:get", "{}") asks for the current state.
    //   publish(host, "live:transport:set", "{\"playing\": true}") starts or
    //     stops Live.
    constexpr const char *LIVE_TRANSPORT = "live:transport";
    constexpr const char *LIVE_TRANSPORT_GET = "live:transport:get";
    constexpr const char *LIVE_TRANSPORT_SET = "live:transport:set";

    struct Plugin
    {
        uint32_t size;
        // KARL_SDK_ABI as built. KARL refuses any other.
        uint32_t abi;
        // Matches controls.json's "plugins".
        const char *name;
        const char *version;
        // Control type names, null-terminated.
        const char *const *types;
        const Surface *(*surface)(const char *type);
        // Added in 1.2 (KARL 0.1.79), may be null: what the configurator needs
        // to offer the plugin's controls and place them on the grid, as JSON.
        // See README, Manifest. Without one, controls are written by hand.
        const char *manifest;
        // Added in 1.3 (KARL 0.1.83), may be null: pages KARL adds while the
        // plugin is on, as a JSON array of page objects in controls.json's
        // shape, each carrying the plugin's controls. They are reached like
        // any page (Go to page, PageLinks).
        const char *pages;
    };

    // Host::configKey on a KARL that has it, else -1.
    inline int configKey(const Host *host, const char *role)
    {
        if (host->size < offsetof(Host, configKey) + sizeof(host->configKey) || !host->configKey)
        {
            return -1;
        }
        return host->configKey(host, role);
    }
}

// The one symbol KARL looks up. Its return value must stay valid forever.
KARL_PLUGIN_EXPORT const karl::sdk::Plugin *karl_plugin();
