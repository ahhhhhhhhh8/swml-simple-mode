// The old basic mode's Power and Fluid buttons, and the editor changes that let their nodes be seen.
// In a simple world they work and Electric is greyed out; in an advanced world it is the other way round.
// Addresses and offsets were read from stormworks64.exe 1.15.33 and are only used on that build.
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include "hooks.h"
#include "log.h"
#include "native_patch.h"
#include "resolve.h"
#include "basic.h"

using namespace basic;

namespace {
// Start of the function that fills the logic tool's button column.
constexpr char kButtonColumn[] =
    "48 8b c4 48 89 58 10 55 56 57 41 54 41 55 41 56 41 57 48 8d 68 a1 48 81 ec d0 00 00 00 0f 29 70 b8 0f 29 78 a8 44 0f 29 40 98 44 0f 29 48 88 4c";
// Start of the function that turns the selected logic buttons into a mask of node types to show (1 << type).
constexpr char kShownTypes[] =
    "48 89 5c 24 08 57 48 83 ec 20 c7 02 00 00 00 00 48 8b f9 48 8b 81 a8 08 00 00 48 8b da 4c 8b 80";

// Makes a button's definition.
using Make = void* (*)(void*, float, float, int, String*, int, int, void*);

struct Button {
    const char* icon;  // region name in the game's atlas_gameicons
    const char* title; // tooltip heading
    const char* text;  // tooltip body
    float y;
    uint32_t colour;   // offset of the node type's colour in the theme
    uint32_t type;     // node type it shows
    void* widget;
};
// Buttons are 0.14 apart, going down from 0: data, composite, these two, then the game's other four.
Button g_buttons[] = {
    {"power", "Power", "Edit power transfer nodes.", -0.28f, 0x18, 2, nullptr},
    {"fluid", "Fluid", "Edit fluid transfer nodes.", -0.42f, 0x1c, 3, nullptr},
};
constexpr float kColumnHeight = 8 * 0.14f;
void* g_column = nullptr;
void* g_context = nullptr;
int g_tooltip_mode = -1; // the mode the tooltips were made for

// A tooltip's content fades only its own title, line and text, so the notes added to it are faded here.
void* g_notes[8] = {}; // the latest ones; only compared with a content's children
unsigned g_next_note = 0;

using ContentFade = void (*)(void*, void*, uint8_t);
ContentFade g_content_fade = nullptr;

void fade_widget(void* widget, void* context, uint8_t alpha)
{
    reinterpret_cast<ContentFade>(field<void**>(widget, 0)[0xf0 / 8])(widget, context, alpha);
}

void fade_content(void* content, void* context, uint8_t alpha)
{
    g_content_fade(content, context, alpha);
    const auto& children = field<Ring<void*>>(content, 0x30);
    for (uint32_t i = 0; i < children.count; ++i) {
        void* child = children.at(i);
        for (void* note : g_notes)
            if (child == note) {
                fade_widget(child, context, alpha);
                break;
            }
    }
}

// Replaces a button's tooltip, with the calls the game makes for its own. A note is added under the text in red.
void set_tooltip(void* widget, void* context, const char* name, const char* description, const char* note)
{
    using Rect = void* (*)(void*, float, float, float, float, uint32_t, int);
    void* box = game<Rect>(0x2aa170)(game_new(0xa8), 0.119f, -0.07f, 0.0f, 0.0f, 0xff27292a, 3);
    void* tooltip = game<void* (*)(void*, void*, void*)>(0x2ac880)(widget, context, box);
    String title = make_string(name), text = make_string(description); // taken by the content
    using Content = void* (*)(void*, String*, String*, float);
    void* content = game<Content>(0x676d80)(game_new(0xa0), &title, &text, 0.56f);
    game<void (*)(void*, void*, void*)>(0x2aaa60)(tooltip, context, content);
    if (!note) return;

    // A text label like the content's own: x, y, width, size, ..., colour (ABGR), ...
    using Label = void* (*)(void*, float, float, float, float, int, String*, int, uint32_t, float, float, bool);
    String line = make_string(note); // taken by the label
    void* label = game<Label>(0x2a8c70)(game_new(0xc8), field<float>(content, 0x90), field<float>(content, 0x94),
                                        field<float>(content, 0x98), 0.075f, 0, &line, 0, 0xff0000dc, 0.0005f, 0.8f, true);
    label = game<void* (*)(void*, void*, void*)>(0x95df80)(content, context, label);
    fade_widget(label, context, 0); // hidden until the tooltip fades in
    g_notes[g_next_note++ % 8] = label;
    field<float>(content, 0x14) += field<float>(label, 0x14) + 0.0425f;
    game<void (*)(void*, void*)>(0x2aaad0)(tooltip, context); // size the box again
}

// The same calls the game makes for each of its own buttons.
void add_button(void* column, void* context, Button& b)
{
    String icon = make_string(b.icon);
    void* widget = game<Make>(0x2c5c30)(nullptr, 0.0f, b.y, 0, &icon, 0x67, 2, static_cast<uint8_t*>(column) + 0x90);
    widget = game<void* (*)(void*, void*, void*)>(0x95df80)(column, context, widget);
    b.widget = widget;

    void* theme = *game<void** (*)()>(0x2dba50)();
    const uint32_t colour = field<uint32_t>(theme, b.colour);
    using Tint = void (*)(void*, void*, uint32_t);
    if (void* part = field<void*>(widget, 0x108)) game<Tint>(0x2a5f00)(part, context, colour);
    if (void* part = field<void*>(widget, 0x110)) game<Tint>(0x2a67f0)(part, context, colour);
}

// Rebuilds the game's Electric tooltip around the strings it already has, which follow the chosen language.
void set_electric_note(void* widget, void* context, const char* note)
{
    void* tooltip = field<void*>(widget, 0x88);
    void* content = tooltip ? field<void*>(tooltip, 0x68) : nullptr;
    if (!content || field<void*>(content, 0) != game<void*>(0xc77a08)) return; // not the usual title and text
    // Copied first: replacing the tooltip frees them.
    const std::string title = field<String>(content, 0x70).data;
    const std::string text = field<String>(content, 0x80).data;
    set_tooltip(widget, context, title.c_str(), text.c_str(), note);
}

// The widgets of the game's own buttons start at column+0xb0: data, composite, electric.
void apply_mode(void* column, void* context)
{
    for (const Button& b : g_buttons) set_enabled(b.widget, context, g_simple);
    void* electric = field<void*>(column, 0xc0);
    set_enabled(electric, context, !g_simple);

    if (g_tooltip_mode == static_cast<int>(g_simple)) return;
    g_tooltip_mode = g_simple;
    for (const Button& b : g_buttons)
        set_tooltip(b.widget, context, b.title, b.text,
                    g_simple ? nullptr : "(Use pipes with Advanced Vehicle difficulty)");
    set_electric_note(electric, context, g_simple ? "(Available with Advanced Vehicle difficulty)" : nullptr);
}

// While the game fills the column, its buttons from electric down move two places to make room.
Make g_make = nullptr;
bool g_filling = false;

void* make_button(void* unused, float x, float y, int flags, String* icon, int set, int style, void* group)
{
    if (g_filling && y < -0.2f) y -= 0.28f;
    return g_make(unused, x, y, flags, icon, set, style, group);
}

using ButtonColumn = void (*)(void*, void*);
ButtonColumn g_build = nullptr;

void button_column(void* column, void* context)
{
    g_filling = true;
    g_build(column, context);
    g_filling = false;
    for (Button& b : g_buttons) add_button(column, context, b);
    g_column = column;
    g_context = context;
    g_tooltip_mode = -1;
    apply_mode(column, context);
    // Stretch the column and its background to fit.
    field<float>(column, 0x14) = kColumnHeight;
    void* background = field<void*>(column, 0x88);
    using Resize = void (*)(void*, void*, float, float);
    reinterpret_cast<Resize>(field<void**>(background, 0)[0x110 / 8])(background, context,
                                                                      2 * field<float>(column, 0x10),
                                                                      kColumnHeight + 0.05f);
}

using ShownTypes = void (*)(void*, uint32_t*);
ShownTypes g_shown = nullptr;

void shown_types(void* editor, uint32_t* mask)
{
    g_shown(editor, mask);
    void* column = field<void*>(field<void*>(field<void*>(editor, 0x8a8), 0x88), 0x58);
    if (column != g_column) return;
    apply_mode(column, g_context);
    for (const Button& b : g_buttons) {
        if (!g_simple) break;
        void* state = static_cast<uint8_t*>(b.widget) + 0x100; // vtable[1] says whether it is selected
        using Selected = bool (*)(void*);
        if (reinterpret_cast<Selected>(field<void**>(state, 0)[1])(state)) *mask |= 1u << b.type;
    }
}

// The editor also drops node types 2 and 3 wherever it draws or picks nodes and wires:
//   lea eax,[type-2] ; cmp eax,1     (shown if above, so not 2 or 3)
// becomes
//   lea eax,[type-100] ; cmp eax,0   (shown if above, so everything that exists)
struct Filter { uint32_t rva; uint8_t disp_at; uint8_t bytes[7]; uint8_t size; };
constexpr Filter kFilters[] = {
    {0x84b00d, 3, {0x41, 0x8d, 0x46, 0xfe, 0x83, 0xf8, 0x01}, 7}, // wires
    {0x84b2e8, 2, {0x8d, 0x41, 0xfe, 0x83, 0xf8, 0x01}, 6},
    {0x84f9ce, 2, {0x8d, 0x41, 0xfe, 0x83, 0xf8, 0x01}, 6},
    {0x856c52, 3, {0x41, 0x8d, 0x43, 0xfe, 0x83, 0xf8, 0x01}, 7}, // nodes
};

uint8_t* code(const Filter& f) { return game<uint8_t*>(f.rva); }

bool filters_as_expected()
{
    for (const Filter& f : kFilters)
        if (memcmp(code(f), f.bytes, f.size) != 0) {
            swlog("Editor code at +%x is not as expected (another mod?)", f.rva);
            return false;
        }
    return true;
}

// Changes every filter or none.
bool show_power_and_fluid()
{
    for (size_t i = 0; i < std::size(kFilters); ++i) {
        const Filter& f = kFilters[i];
        uint8_t bytes[sizeof(f.bytes)];
        memcpy(bytes, f.bytes, f.size);
        bytes[f.disp_at] = 0x9c; // -100
        bytes[f.size - 1] = 0x00;
        if (swml4::patch::write_code(code(f), bytes, f.size)) continue;
        swlog("Editor code at +%x could not be changed", f.rva);
        while (i-- > 0) swml4::patch::write_code(code(kFilters[i]), kFilters[i].bytes, kFilters[i].size);
        return false;
    }
    return true;
}

bool install_editor()
{
    const uintptr_t column = native_find_pattern(kButtonColumn);
    const uintptr_t shown = native_find_pattern(kShownTypes);
    if (!column || !shown || !filters_as_expected()) return false;
    const Hook hooks[] = {
        hook(0x2bef60, &fade_content, &g_content_fade),
        hook(0x2c5c30, &make_button, &g_make),
        hook_at(column, &button_column, &g_build),
        hook_at(shown, &shown_types, &g_shown),
    };
    if (!install_hooks(hooks)) return false;
    if (show_power_and_fluid()) return true; // last, so a failed hook leaves the game's code alone
    remove_hooks(hooks);
    return false;
}

HookRegistrar editor_reg{{"Power and Fluid buttons", false, &install_editor, HookSide::client}};
} // namespace
