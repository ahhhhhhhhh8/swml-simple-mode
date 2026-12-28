// Shared between the mod's files. Addresses and offsets are from stormworks64.exe 1.15.33.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <span>
#include "game.h"
#include "hooks.h"
#include "log.h"

namespace basic {
constexpr uint32_t kBuild = 0x6b21ad68; // 1.15.33

// Whether the current world is in simple mode. Set when a world is loaded or created.
inline bool g_simple = false;

template <typename T> T& field(void* p, size_t offset) { return *reinterpret_cast<T*>(static_cast<uint8_t*>(p) + offset); }

template <typename F> F game(uint32_t rva)
{
    return reinterpret_cast<F>(reinterpret_cast<uint8_t*>(game_base()) + rva);
}

inline void* game_new(size_t size) { return game<void* (*)(size_t)>(0x9bd998)(size); }
inline void game_free(void* p) { game<void (*)(void*)>(0xa679c8)(p); }

// The game's ring buffer.
template <typename T> struct Ring {
    T* data;
    uint32_t capacity, head, count;
    T& at(uint32_t i) const { return data[(head + i) % capacity]; }
};

// The game's string.
struct String { char* data; uint32_t size, capacity; };

inline String make_string(const char* text)
{
    String s{};
    const uint32_t size = static_cast<uint32_t>(strlen(text));
    game<void (*)(String*, uint32_t)>(0x184cc0)(&s, size + 1);
    memcpy(s.data, text, size + 1);
    s.size = size;
    return s;
}

struct Hook { uintptr_t target; void* detour; void** original; };

template <typename F> Hook hook_at(uintptr_t target, F* detour, F** original)
{
    return {target, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original)};
}

template <typename F> Hook hook(uint32_t rva, F* detour, F** original)
{
    return hook_at(reinterpret_cast<uintptr_t>(game<void*>(rva)), detour, original);
}

inline void remove_hooks(std::span<const Hook> hooks)
{
    for (size_t i = hooks.size(); i-- > 0;)
        if (!unhook_address(hooks[i].target)) swlog("this loader cannot take hooks off again: some stay on");
}

// Installs every hook or none, so a part never runs with only some of them.
inline bool install_hooks(std::span<const Hook> hooks)
{
    for (size_t i = 0; i < hooks.size(); ++i)
        if (!hook_address(hooks[i].target, hooks[i].detour, hooks[i].original)) {
            remove_hooks(hooks.first(i));
            return false;
        }
    return true;
}

// Widgets draw faded and ignore the mouse while disabled.
inline void set_enabled(void* widget, void* context, bool enabled)
{
    using Fn = void (*)(void*, void*, bool);
    reinterpret_cast<Fn>(field<void**>(widget, 0)[0x128 / 8])(widget, context, enabled);
}
} // namespace basic
