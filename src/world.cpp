// The "Advanced Mode" checkbox on the new game screen, and the world's advanced_vehicles setting.
//
// 1.15.33 no longer reads or writes advanced_vehicles, so this does, in scene.xml's <difficulty_settings>
// where 0.10.38 kept it. A world without it is an advanced world.
#include "basic.h"
#include "hooks.h"
#include "log.h"

using namespace basic;

namespace {
// The game keeps one settings block; difficulty settings are part of it.
uint8_t* settings() { return game<uint8_t* (*)()>(0x2f88a0)(); }
constexpr size_t kDifficulty = 0x48;

// Reads and writes <difficulty_settings> attributes.
using Difficulty = void (*)(uint8_t*, void*, uint8_t*, void*);
Difficulty g_difficulty = nullptr;

void difficulty(uint8_t* object, void* unused, uint8_t* archive, void* node)
{
    g_difficulty(object, unused, archive, node);
    if (object != settings() + kDifficulty || field<int>(archive, 0x20) != 0) return; // 0 = XML
    void* document = field<void*>(archive, 0x18);
    const bool writing = field<uint8_t>(document, 0x498) != 0;
    uint8_t advanced = writing ? !g_simple : 1;
    using Bool = void (*)(void*, void*, const char*, uint8_t*, uint8_t);
    game<Bool>(0x19b1d0)(document, node, "advanced_vehicles", &advanced, 1);
    if (!writing) {
        g_simple = !advanced;
        swlog("world loaded in %s mode", g_simple ? "simple" : "advanced");
    }
}

// New game screen.
void* g_row = nullptr;      // our checkbox with its label
void* g_checkbox = nullptr; // the box itself: +0x58 its button, +0x70 ticked
void* g_button = nullptr;
bool g_new_advanced = true; // what the box says; kept here because the screen may be gone when the world starts

// The game builds this screen at startup, before mods load, so the checkbox is added on the screen's first update.
void* g_page = nullptr;

void add_checkbox(void* page, void* context)
{
    void* column = field<void*>(page, 0x98);
    if (!column) return;
    g_page = page;
    String label = make_string("Advanced Mode");
    // x, y, width, height relative to the page: right of the world seed.
    using Row = void* (*)(void*, float, float, float, float, int, String*);
    void* row = game<Row>(0x2bf050)(game_new(0x78), 1.35f, field<float>(column, 0x0c) - 0.095f, 1.0f, 0.07f, 0, &label);
    game_free(label.data);
    g_row = game<void* (*)(void*, void*, void*)>(0x95df80)(page, context, row);
    g_checkbox = field<void*>(g_row, 0x58);
    field<uint8_t>(g_checkbox, 0x70) = 1;
    g_button = field<void*>(g_checkbox, 0x58);
    g_new_advanced = true;
    using Fade = void (*)(void*, void*, uint8_t);
    reinterpret_cast<Fade>(field<void**>(g_row, 0)[0xf0 / 8])(g_row, context, field<uint8_t>(page, 0x80));
    swlog("added the Advanced Mode checkbox to the new game screen");
}

using Update = void (*)(void*, void*, void*, void*);
Update g_update = nullptr;

void update_new_game(void* page, void* a, void* context, void* b)
{
    if (page != g_page) add_checkbox(page, context);
    g_update(page, a, context, b);
}

// The game destroys its menus and builds new ones, so our pointers are dropped with the row.
using Destroy = void* (*)(void*, uint32_t);
Destroy g_destroy = nullptr;

void* destroy_row(void* row, uint32_t flags)
{
    if (row == g_row) g_page = g_row = g_checkbox = g_button = nullptr;
    return g_destroy(row, flags);
}

// The page fades each of its widgets by name, so ours has to be added.
using PageFade = void (*)(void*, void*, uint8_t);
PageFade g_fade = nullptr;

void fade_new_game(void* page, void* context, uint8_t alpha)
{
    g_fade(page, context, alpha);
    if (g_row && field<void*>(g_row, 0x20) == page) {
        using Fade = void (*)(void*, void*, uint8_t);
        reinterpret_cast<Fade>(field<void**>(g_row, 0)[0xf0 / 8])(g_row, context, alpha);
    }
}

using Click = void (*)(void*, void*, void*, void*);
Click g_click = nullptr;

// The button's release handler: it counts as a click only while the mouse is over the button (+0x1d).
void click(void* button, void* a, void* b, void* c)
{
    const bool ours = button == g_button && g_checkbox && field<uint8_t>(button, 0x90) && field<uint8_t>(button, 0x1d);
    const uint8_t was = ours ? field<uint8_t>(g_checkbox, 0x70) : 0;
    g_click(button, a, b, c);
    if (ours && g_checkbox) {
        field<uint8_t>(g_checkbox, 0x70) = !was;
        g_new_advanced = !was;
    }
}

// The block menu's category lists. They are rebuilt from every part definition; a definition's flags are at +0x2b8.
constexpr uint64_t kAdvancedOnly = 0x4000; // pipes, batteries, motors, modular engines, jets, steam...
constexpr size_t kCategories = 16;

// Basic mode did not list advanced-only parts. Those already on a vehicle are untouched.
void hide_advanced_parts(uint8_t* menu)
{
    for (size_t i = 0; i < kCategories; ++i) {
        auto& list = field<Ring<uint8_t*>>(menu, 0x110 + 0x18 * i);
        uint32_t kept = 0;
        for (uint32_t n = 0; n < list.count; ++n) {
            uint8_t* part = list.at(n);
            if (field<uint64_t>(part, 0x2b8) & kAdvancedOnly) continue;
            list.at(kept++) = part;
        }
        list.count = kept;
    }
}

using Menu = void (*)(uint8_t*);
Menu g_menu = nullptr;

void build_menu(uint8_t* menu)
{
    g_menu(menu);
    if (g_simple) hide_advanced_parts(menu);
}

// Starts a world, new or saved. params+0x220 is the length of the save's name.
using Start = uint64_t (*)(uint8_t**, uint64_t, uint64_t, uint8_t*, uint64_t, uint64_t, uint64_t, uint64_t);
Start g_start = nullptr;

uint64_t start_world(uint8_t** a, uint64_t b, uint64_t c, uint8_t* params, uint64_t e, uint64_t f, uint64_t g, uint64_t h)
{
    const bool is_new = field<uint32_t>(params, 0x220) == 0;
    const bool new_simple = is_new && !g_new_advanced;
    if (is_new) g_simple = new_simple; // a saved world's mode comes from its scene.xml, which may already be read
    const uint64_t result = g_start(a, b, c, params, e, f, g, h);
    if (is_new) {
        g_simple = new_simple;
        if (g_simple) {
            uint8_t* s = settings();
            s[0x33] = 1;            // infinite electric
            s[0x34] = 1;            // infinite fuel
            s[0x35] = 0;            // engine overheating
            s[0x37] = 1;            // infinite ammo
            s[kDifficulty + 2] = 0; // vehicle damage
        }
    }
    // Built again in either mode: the menu may have been built before the mode was known, with the last world's.
    if (*a) build_menu(*a + 0xbb888);
    swlog("%s world started in %s mode", is_new ? "new" : "saved", g_simple ? "simple" : "advanced");
    return result;
}

bool install_world()
{
    const Hook hooks[] = {
        hook(0x2f6590, &difficulty, &g_difficulty),
        hook(0x74f520, &update_new_game, &g_update),
        hook(0x74f5f0, &fade_new_game, &g_fade),
        hook(0x2ad8f0, &click, &g_click),
        hook(0x2bf320, &destroy_row, &g_destroy),
        hook(0x7a4860, &start_world, &g_start),
        hook(0x4d3db0, &build_menu, &g_menu),
    };
    return install_hooks(hooks);
}

HookRegistrar world_reg{{"advanced mode setting", false, &install_world, HookSide::client}};
} // namespace
