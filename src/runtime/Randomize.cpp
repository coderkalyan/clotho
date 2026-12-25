// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The session of one randomize() call: the objects it takes, found by walking the rand
// handles from its roots (LRM 18.5.8). The roots are the called object or, for
// std::randomize, the objects its arguments refer to (18.12). The generated code drives
// it, reads every handle and runs all user code; this keeps the sets and the order.
//
// A call first runs every pre_randomize (LRM 18.6.2), then randomizes what can be
// reached in the state the hooks left. A hook can change handles and rand_mode, so:
//
//  - before the hook of an object, each handle on the path it was reached through is
//    asked again what it leads to now;
//  - a walk in which a hook of an object other than the first one ran is followed by
//    another walk from the roots, until one runs none. The order of that last walk is
//    the set of the call.
//
// A walk is a depth-first preorder with its own stack, and visits each object once.

#include "Gc.h"
#include "RuntimeInternal.h"

using namespace rt_internal;

namespace {

constexpr uint32_t kNoLink = UINT32_MAX;

// One handle that led to an object, or a root of the call: the handle is element
// `index` of the variable `key` of the object of link `parent`.
struct Link {
    uint64_t object = 0;
    uint32_t parent = kNoLink;
    uint32_t key    = 0;
    uint64_t index  = 0;
};

struct Session {
    std::vector<Link>                         links;   // the roots, then what the walk follows
    std::vector<uint32_t> stack;   // links still to follow, the next one last
    std::vector<uint32_t> found;   // links of the object being visited, in declaration order
    std::vector<uint32_t> order;   // the link that reached each visited object first
    std::vector<bool>                         names;   // by key, the variables the arguments of the call name
    ankerl::unordered_dense::set<uint64_t>    visited; // objects in `order`
    ankerl::unordered_dense::set<uint64_t>    hooked;  // objects whose pre_randomize was called
    ankerl::unordered_dense::set<const void*> statics; // static variables not to assign or follow
    std::array<uint64_t, 4>                   own_rng{};            // the generator of a std::randomize call
    uint64_t*                                 rng        = nullptr; // the called object's, null for own_rng
    uint64_t                                  answer     = 0;       // what the handle last asked about leads to
    uint32_t                                  roots      = 0;       // links that are roots
    uint32_t                                  current    = 0;       // the link of the object being visited
    uint32_t                                  asked      = kNoLink; // the link being checked, if a path is
    bool                                      reached    = true;    // no handle of that path has changed
    bool                                      named      = false;   // the call has arguments (LRM 18.11)
    bool                                      walk_again = false;
};

// Sessions nest as calls do. Those past `g_depth` are kept for their memory.
std::vector<Session> g_sessions;
size_t               g_depth = 0;
// The arguments of a call whose session has not begun: the keys a randomize() names,
// and the objects of a std::randomize.
std::vector<uint32_t> g_names;
std::vector<uint64_t> g_roots;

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
    s.links.resize(s.roots);
    s.stack.clear();
    for (uint32_t k = s.roots; k-- > 0;) {
        s.stack.push_back(k);
    }
    s.found.clear();
    s.order.clear();
    reset(s.visited);
    s.current    = 0;
    s.asked      = kNoLink;
    s.walk_again = false;
}

// A new session, with no root yet.
Session& open_session() {
    if (g_depth == g_sessions.size()) {
        g_sessions.emplace_back();
    }
    Session& s = g_sessions[g_depth++];
    s.links.clear();
    s.names.clear();
    reset(s.hooked);
    reset(s.statics);
    s.rng   = nullptr;
    s.named = false;
    return s;
}

} // namespace

extern "C" void rt_rand_name(uint32_t key) {
    g_names.push_back(key);
}

extern "C" void rt_rand_root(uint64_t object) {
    if (object != 0) {
        g_roots.push_back(object);
    }
}

// The session of a call of randomize() on `object`, whose generator is `rng`.
extern "C" uint64_t rt_rand_begin(uint32_t named, uint64_t object, uint64_t* rng) {
    Session& s = open_session();
    s.links.push_back(Link{ .object = object });
    s.roots = 1;
    s.rng   = rng;
    s.named = named != 0;
    if (s.named) {
        for (const uint32_t key : g_names) {
            s.names.resize(std::max<size_t>(s.names.size(), size_t{ key } + 1));
            s.names[key] = true;
        }
        g_names.clear();
    }
    assert(g_names.empty() && "the arguments of a call belong to its session");
    start_walk(s);
    return g_depth;
}

// The session of a std::randomize call on the objects given by rt_rand_root. No object
// is called, so the values come from a generator seeded by the calling thread (LRM
// 18.14.2).
extern "C" uint64_t rt_rand_begin_scope(uint64_t seed) {
    Session& s = open_session();
    for (const uint64_t object : g_roots) {
        s.links.push_back(Link{ .object = object });
    }
    g_roots.clear();
    s.roots = static_cast<uint32_t>(s.links.size());
    rt_urandom_seed(s.own_rng.data(), seed);
    start_walk(s);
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

// Checking the path of the object being visited, one handle at a time from its end:
// each call gives the object to ask about the next handle (rt_rand_key,
// rt_rand_index, answered by rt_rand_answer), or 0 when there is nothing left to ask.
extern "C" uint64_t rt_rand_ask(uint64_t token) {
    Session& s = session(token);
    if (s.hooked.contains(s.links[s.current].object)) {
        return 0;
    }
    if (s.asked == kNoLink) {
        s.asked   = s.current;
        s.reached = true;
    } else if (s.answer != s.links[s.asked].object) {
        s.reached = false;
    } else {
        s.asked = s.links[s.asked].parent;
    }
    if (!s.reached || s.links[s.asked].parent == kNoLink) {
        return 0;
    }
    s.answer = 0;
    return s.links[s.links[s.asked].parent].object;
}

extern "C" uint64_t rt_rand_key(uint64_t token) {
    const Session& s = session(token);
    return s.links[s.asked].key;
}

extern "C" uint64_t rt_rand_index(uint64_t token) {
    const Session& s = session(token);
    return s.links[s.asked].index;
}

extern "C" void rt_rand_answer(uint64_t token, uint64_t object) {
    session(token).answer = object;
}

// Whether to run the pre_randomize of the object being visited: 0 it has run, 1 run it
// now, 2 a hook has taken the object out of reach, so it leaves the walk. The path has
// been checked (rt_rand_ask).
extern "C" uint64_t rt_rand_hook(uint64_t token) {
    Session&       s      = session(token);
    const uint64_t object = s.links[s.current].object;
    if (s.hooked.contains(object)) {
        return 0;
    }
    assert(s.asked != kNoLink && "the path of the object was checked");
    s.asked = kNoLink;
    if (!s.reached) {
        s.visited.erase(object);
        s.order.pop_back();
        return 2;
    }
    s.hooked.insert(object);
    // The first object's hook runs before any handle of an object is read.
    s.walk_again = s.walk_again || s.order.size() > 1;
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
    const Session& s = session(token);
    return index < s.order.size() ? s.links[s.order[index]].object : 0;
}

// A handle of the object being visited.
extern "C" void rt_rand_link(uint64_t token, uint64_t object, uint32_t key, uint64_t index) {
    assert(object != 0 && "a null handle is not followed");
    Session& s = session(token);
    s.found.push_back(static_cast<uint32_t>(s.links.size()));
    s.links.push_back(Link{ object, s.current, key, index });
}

// Whether the arguments of the call say which variables of `object` are random, as
// they do for the object it is called on (LRM 18.11).
extern "C" uint64_t rt_rand_named(uint64_t token, uint64_t object) {
    const Session& s = session(token);
    return s.named && object == s.links[0].object ? 1 : 0;
}

extern "C" uint64_t rt_rand_chosen(uint64_t token, uint32_t key) {
    const Session& s = session(token);
    return key < s.names.size() && s.names[key] ? 1 : 0;
}

// 1 the first time a call asks for a static variable, which is one variable however many
// objects share it (LRM 18.4.2, 18.8).
extern "C" uint64_t rt_rand_take(uint64_t token, const void* variable) {
    return session(token).statics.insert(variable).second ? 1 : 0;
}

extern "C" uint64_t rt_rand_taken(uint64_t token, const void* variable) {
    return session(token).statics.contains(variable) ? 1 : 0;
}

// Exchange `rng`, an object's generator, with the call's, around the draws of that
// object: every value of a call comes from one generator (LRM 18.14.3, 18.15), and
// no other object's advances.
extern "C" void rt_rand_swap(uint64_t token, uint64_t* rng) {
    Session&        s    = session(token);
    uint64_t* const from = s.rng != nullptr ? s.rng : s.own_rng.data();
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

void rand_reset() {
    g_depth = 0;
    g_names.clear();
    g_roots.clear();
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
