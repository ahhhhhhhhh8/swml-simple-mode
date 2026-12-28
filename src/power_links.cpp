// Brings back 0.10's basic-mode power and fluid wires: a power (RPS) or fluid logic link joins the two parts'
// connections into one network, as if a pipe ran between them.
// Offsets were read from stormworks64.exe 1.15.33 and are only used on that build.
#include <windows.h>
#include <cstdint>
#include <cstring>
#include "hooks.h"
#include "log.h"
#include "resolve.h"
#include "basic.h"

using namespace basic;

namespace {
constexpr uint32_t kPowerType = 2, kFluidType = 3; // node and link types
// Start of the function that builds one body's pipe networks (power and fluid) into vehicle+0x68.
constexpr char kPipeNetworks[] =
    "48 89 5c 24 18 55 56 57 41 54 41 55 41 56 41 57 48 8d ac 24 40 ff ff ff 48 81 ec c0 01 00 00 48 8b 05 1a 61";
// The game functions used to build a network the same way that one does.
constexpr uint32_t kOperatorDelete = 0x9bd58c, kGrowRing = 0x9458c0;

struct Kind {
    const char* name;
    uint32_t type;
    size_t port_count, port_get; // offsets in the part's vtable
    uint32_t list;               // the vehicle's ring of networks
    size_t size, ports;          // a network's size, and its ring of ports
    uint32_t add_port;
};
constexpr Kind kKinds[] = {
    {"power", kPowerType, 0x380, 0x388, 0x80, 0x30, 0x10, 0x353a80},
    {"fluid", kFluidType, 0x370, 0x378, 0x68, 0x80, 0x68, 0x3515a0},
};

struct Vec { int32_t x, y, z; };
bool same(const Vec& a, const Vec& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

using Pointers = Ring<uint8_t*>;

struct Link { Vec from, to; uint8_t* node_from; uint8_t* node_to; uint32_t type, pad; };
static_assert(sizeof(Link) == 0x30);

// Part-local voxel to vehicle voxel.
Vec place(uint8_t* part, Vec v)
{
    const Vec& o = field<Vec>(part, 0x18);
    const Vec& a = field<Vec>(part, 0x30);
    const Vec& b = field<Vec>(part, 0x3c);
    const Vec& c = field<Vec>(part, 0x48);
    return {o.x + a.x * v.x + b.x * v.y + c.x * v.z,
            o.y + a.y * v.x + b.y * v.y + c.y * v.z,
            o.z + a.z * v.x + b.z * v.y + c.z * v.z};
}

struct Found { uint8_t* port = nullptr; uint32_t body = 0; };

// A part's pipe connection on a given voxel. Its +0x18 is the logic node, +0x20 the network it is in.
Found find_port(const Kind& kind, uint8_t* vehicle, const Vec& at)
{
    using Count = uint32_t (*)(void*);
    using Get = uint8_t* (*)(void*, uint32_t);
    const auto& bodies = field<Pointers>(vehicle, 0);
    for (uint32_t b = 0; b < bodies.count; ++b) {
        uint8_t* body = bodies.at(b);
        const auto& parts = field<Pointers>(body, 0x3b0);
        for (uint32_t p = 0; p < parts.count; ++p) {
            uint8_t* part = parts.at(p);
            void** vtable = field<void**>(part, 0);
            const uint32_t count = reinterpret_cast<Count>(vtable[kind.port_count / 8])(part);
            for (uint32_t i = 0; i < count && i < 64; ++i) {
                uint8_t* port = reinterpret_cast<Get>(vtable[kind.port_get / 8])(part, i);
                uint8_t* node = port ? field<uint8_t*>(port, 0x18) : nullptr;
                if (node && field<uint32_t>(node, 0x34) == kind.type && same(place(part, field<Vec>(node, 0x20)), at))
                    return {port, b};
            }
        }
    }
    return {};
}

void add_port(const Kind& kind, uint8_t* network, uint8_t* port)
{
    game<void (*)(uint8_t*, uint8_t*)>(kind.add_port)(network, port);
}

// Initial values copied from the game's own construction of each kind.
uint8_t* new_network(const Kind& kind, uint8_t* vehicle)
{
    uint8_t* network = static_cast<uint8_t*>(game_new(kind.size));
    memset(network, 0, kind.size);
    if (kind.type == kPowerType) {
        field<float>(network, 4) = 1.0f;
        field<float>(network, 8) = 1.0f;
    } else {
        field<float>(network, 8) = 4.0f;
        field<float>(network, 0x44) = 20.0f;
    }
    auto& list = field<Pointers>(vehicle, kind.list);
    if (list.count == list.capacity)
        game<void (*)(Pointers*, uint32_t)>(kGrowRing)(&list, list.capacity * 2 < 32 ? 32 : list.capacity * 2);
    list.at(list.count++) = network;
    return network;
}

// Moves every port of one network into another and drops the emptied one.
void merge(const Kind& kind, uint8_t* vehicle, uint8_t* into, uint8_t* from)
{
    auto& ports = field<Pointers>(from, kind.ports);
    for (uint32_t i = 0; i < ports.count; ++i) add_port(kind, into, ports.at(i));
    if (kind.type == kFluidType) field<float>(into, 8) += field<float>(from, 8); // the network's volume
    auto& list = field<Pointers>(vehicle, kind.list);
    for (uint32_t i = 0; i < list.count; ++i) {
        if (list.at(i) != from) continue;
        for (; i + 1 < list.count; ++i) list.at(i) = list.at(i + 1);
        --list.count;
        if (ports.data) game_free(ports.data);
        game<void (*)(void*, size_t)>(kOperatorDelete)(from, kind.size);
        return;
    }
}

// Joins the two ends of each wire, once the later of their bodies has had its pipes traced.
void connect_links(uint8_t* vehicle, uint8_t* body)
{
    if (!g_simple) return; // advanced worlds use pipes
    const auto& links = field<Ring<Link>>(vehicle, 0x50);
    const auto& groups = field<Ring<int32_t>>(vehicle, 0x18); // which bodies are joined together
    const auto& bodies = field<Pointers>(vehicle, 0);
    for (uint32_t i = 0; i < links.count; ++i) {
        const Link& link = links.at(i);
        for (const Kind& kind : kKinds) {
            if (link.type != kind.type) continue;
            const Found a = find_port(kind, vehicle, link.from);
            const Found b = find_port(kind, vehicle, link.to);
            if (!a.port || !b.port || a.port == b.port) {
                swlog("%s link %u: connection not found (%d %d)", kind.name, i, a.port != nullptr, b.port != nullptr);
                continue;
            }
            const uint32_t last = a.body > b.body ? a.body : b.body;
            if (bodies.at(last) != body) continue;
            if (groups.at(a.body) != groups.at(b.body)) {
                swlog("%s link %u: the two parts are on unjoined bodies", kind.name, i);
                continue;
            }
            uint8_t* na = field<uint8_t*>(a.port, 0x20);
            uint8_t* nb = field<uint8_t*>(b.port, 0x20);
            if (na && nb) {
                if (na != nb) merge(kind, vehicle, na, nb);
            } else if (na) {
                add_port(kind, na, b.port);
            } else if (nb) {
                add_port(kind, nb, a.port);
            } else {
                uint8_t* network = new_network(kind, vehicle);
                add_port(kind, network, a.port);
                add_port(kind, network, b.port);
            }
            swlog("%s link %u: connected, network of %u", kind.name, i,
                  field<Pointers>(field<uint8_t*>(a.port, 0x20), kind.ports).count);
        }
    }
}

using PipeNetworks = uint64_t (*)(uint8_t*, uint8_t*);
PipeNetworks g_original = nullptr;

uint64_t pipe_networks(uint8_t* body, uint8_t* networks)
{
    const uint64_t result = g_original(body, networks);
    __try {
        connect_links(networks - 0x68, body);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        swlog("links: access violation, body skipped");
    }
    return result;
}

bool install()
{
    const uintptr_t target = native_find_pattern(kPipeNetworks);
    if (!target) return false;
    const Hook hooks[] = {hook_at(target, &pipe_networks, &g_original)};
    return install_hooks(hooks);
}

HookRegistrar reg{{"power and fluid links", false, &install, HookSide::client}};
} // namespace
