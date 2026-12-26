// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The session of one randomize() call: the objects it takes, found by walking the rand
// handles from the called object (LRM 18.5.8). The generated code drives it and runs
// all user code; this keeps the sets and the order.
//
// A call first runs every pre_randomize (LRM 18.6.2), then randomizes what can be
// reached in the state the hooks left. A hook can change handles and rand_mode, so:
//
//  - before the hook of an object, each handle on the path it was reached through is
//    checked to be still active and to refer to the same object;
//  - a walk in which a hook of an object other than the first one ran is followed by
//    another walk from the start, until one runs none. The order of that last walk is
//    the set of the call.
//
// A walk is a depth-first preorder with its own stack, and visits each object once.

#include "Gc.h"
#include "RuntimeInternal.h"

using namespace rt_internal;

namespace {

constexpr uint32_t kNoLink = UINT32_MAX;

// One handle that led to an object, or the called object itself (link 0).
struct Link {
    uint64_t object = 0;
    // The link that led to the object holding this handle.
    uint32_t parent = kNoLink;
    // Where the handle and its rand_mode are stored; `mode` is null when nothing can
    // turn the handle off.
    const uint64_t* slot = nullptr;
    const uint8_t*  mode = nullptr;
    uint32_t        bit  = 0;
};

struct Session {
    std::vector<Link>     links;
    std::vector<uint32_t> stack;   // links still to follow, the next one last
    std::vector<uint32_t> found;   // links of the object being visited, in declaration order
    std::vector<uint32_t> order;   // the link that reached each visited object first
    std::vector<uint32_t> names;   // the variables the arguments of the call name
    ankerl::unordered_dense::set<uint64_t>    visited; // objects in `order`
    ankerl::unordered_dense::set<uint64_t>    hooked;  // objects whose pre_randomize was called
    ankerl::unordered_dense::set<const void*> statics; // static variables not to assign or follow
    uint64_t* rng        = nullptr; // the called object's generator
    uint32_t  current    = 0;       // the link of the object being visited
    uint32_t  at         = 0;       // the last index rt_rand_at was asked for
    bool      named      = false;   // the call has arguments (LRM 18.11)
    bool      walk_again = false;
};

// Sessions nest as calls do. Those past `g_depth` are kept for their memory.
std::vector<Session> g_sessions;
size_t               g_depth = 0;
std::vector<uint32_t> g_names; // arguments of a call whose session has not begun

Session& session(uint64_t token) {
    assert(token >= 1 && token <= g_depth && "a live randomize session");
    return g_sessions[token - 1];
}

// Empty a set, keeping its memory unless clearing it would cost far more than its use did.
template<class Set>
void reset(Set& set) {
    if (set.bucket_count() > 8 * (set.size() + 16)) {
        set = Set{};
    } else {
        set.clear();
    }
}

void start_walk(Session& s) {
    s.links.resize(1);
    s.stack.assign(1, 0);
    s.found.clear();
    s.order.clear();
    reset(s.visited);
    s.current    = 0;
    s.walk_again = false;
}

bool is_off(const uint8_t* mode, uint32_t bit) {
    return mode != nullptr && ((mode[bit / 8] >> (bit % 8)) & 1u) != 0;
}

// Whether the object of link `k` can still be reached the way it was.
bool still_reached(const Session& s, uint32_t k) {
    while (k != 0) {
        const Link& l = s.links[k];
        if (*l.slot != l.object || is_off(l.mode, l.bit)) {
            return false;
        }
        k = l.parent;
    }
    return true;
}

// `slot` is read again after user code has run (still_reached), so it has to stay where
// it is as long as the object holding it: a member of the object, an element of a
// fixed-size member array, or a static variable. The storage of a queue or dynamic array
// can move or be freed by a hook, so a handle in one cannot be recorded this way.
void add_link(Session& s, uint64_t object, const uint64_t* slot, const uint8_t* mode, uint32_t bit) {
    assert(object != 0 && "a null handle is not followed");
    assert(*slot == object && "the slot holds the handle");
    // What arguments name stays random whatever its rand_mode says (LRM 18.11).
    const bool forced = s.named && s.current == 0;
    s.found.push_back(static_cast<uint32_t>(s.links.size()));
    s.links.push_back(Link{ object, s.current, slot, forced ? nullptr : mode, bit });
}

} // namespace

extern "C" void rt_rand_name(uint32_t key) {
    g_names.push_back(key);
}

extern "C" uint64_t rt_rand_begin(uint32_t named, uint64_t object, uint64_t* rng) {
    if (g_depth == g_sessions.size()) {
        g_sessions.emplace_back();
    }
    Session& s = g_sessions[g_depth++];
    s.links.assign(1, Link{ .object = object });
    start_walk(s);
    s.at = 0;
    reset(s.hooked);
    reset(s.statics);
    s.rng   = rng;
    s.named = named != 0;
    s.names.clear();
    if (s.named) {
        s.names.swap(g_names);
    }
    assert(g_names.empty() && "the arguments of a call belong to its session");
    return g_depth;
}

// The next object of the walk, or 0 when it is complete.
extern "C" uint64_t rt_rand_next(uint64_t token) {
    Session& s = session(token);
    s.stack.insert(s.stack.end(), s.found.rbegin(), s.found.rend());
    s.found.clear();
    while (!s.stack.empty()) {
        const uint32_t k = s.stack.back();
        s.stack.pop_back();
        if (s.visited.insert(s.links[k].object).second) {
            s.current = k;
            s.order.push_back(k);
            return s.links[k].object;
        }
    }
    return 0;
}

// Whether to run the pre_randomize of the object being visited: 0 it has run, 1 run it
// now, 2 a hook has taken the object out of reach, so it leaves the walk.
extern "C" uint64_t rt_rand_hook(uint64_t token) {
    Session&       s      = session(token);
    const uint64_t object = s.links[s.current].object;
    if (s.hooked.contains(object)) {
        return 0;
    }
    if (!still_reached(s, s.current)) {
        s.visited.erase(object);
        s.order.pop_back();
        return 2;
    }
    s.hooked.insert(object);
    // The first object's hook runs before any handle is read.
    s.walk_again = s.walk_again || s.current != 0;
    return 1;
}

extern "C" uint64_t rt_rand_rewalk(uint64_t token) {
    Session& s = session(token);
    if (!s.walk_again) {
        return 0;
    }
    start_walk(s);
    return 1;
}

extern "C" uint64_t rt_rand_at(uint64_t token, uint64_t index) {
    Session& s = session(token);
    s.at       = static_cast<uint32_t>(index);
    return index < s.order.size() ? s.links[s.order[index]].object : 0;
}

// A handle held by a member of the object being visited.
extern "C" void rt_rand_link(uint64_t token, uint64_t object, const uint64_t* slot, const uint8_t* mode, uint32_t bit) {
    Session& s = session(token);
    assert(rt_gc_find_object(slot) == reinterpret_cast<void*>(s.links[s.current].object) &&
           "a handle of an object lies in that object");
    add_link(s, object, slot, mode, bit);
}

// A handle held by a static variable, which the arguments of the call can leave out.
extern "C" void rt_rand_link_static(uint64_t token, uint64_t object, const uint64_t* slot, const uint8_t* mode,
                                    uint32_t bit) {
    Session& s = session(token);
    if (!s.statics.contains(slot)) {
        add_link(s, object, slot, mode, bit);
    }
}

// The rand_mode `mode` of the variable `key` of `object`, which for the object of a call
// with arguments is whether they name it (LRM 18.11).
extern "C" uint64_t rt_rand_active(uint64_t token, uint64_t object, uint32_t key, uint64_t mode) {
    const Session& s = session(token);
    if (!s.named || object != s.links[0].object) {
        return mode;
    }
    return std::find(s.names.begin(), s.names.end(), key) != s.names.end() ? 1 : 0;
}

// 1 the first time a call asks for a static variable, which is one variable however many
// objects share it (LRM 18.4.2, 18.8).
extern "C" uint64_t rt_rand_take(uint64_t token, const void* variable) {
    return session(token).statics.insert(variable).second ? 1 : 0;
}

// Exchange `rng`, an object's generator, with the called object's, around the draws of
// that object: every value of a call comes from the generator of the called object
// (LRM 18.14.3, 18.15), and no other generator advances.
extern "C" void rt_rand_swap(uint64_t token, uint64_t* rng) {
    uint64_t* const from = session(token).rng;
    assert(from != nullptr && "an object that reaches others has a generator");
    if (from != rng) {
        std::swap_ranges(rng, rng + 4, from);
    }
}

// Ends the session `token` and any begun inside it that a $finish, kill or disable left
// open.
extern "C" void rt_rand_end(uint64_t token) {
    assert(token >= 1 && "a session token");
    g_depth = std::min(g_depth, static_cast<size_t>(token - 1));
}

namespace rt_internal {

uint32_t rand_object_index(uint64_t token) {
    return session(token).at;
}

bool rand_claim(uint64_t token, const void* variable) {
    return session(token).statics.insert(variable).second;
}

void rand_reset() {
    g_depth = 0;
    g_names.clear();
}

void rand_gc_roots(void (*visit)(void* handle)) {
    for (size_t d = 0; d < g_depth; ++d) {
        const Session& s = g_sessions[d];
        for (const Link& l : s.links) {
            visit(reinterpret_cast<void*>(l.object));
        }
        for (const uint64_t object : s.hooked) {
            visit(reinterpret_cast<void*>(object));
        }
    }
}

} // namespace rt_internal
