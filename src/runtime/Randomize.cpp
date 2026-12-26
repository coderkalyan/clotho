// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// The session of one randomize() call: the objects it takes, found by walking the rand
// handles from its roots (LRM 18.5.8). The roots are the called object or, for
// std::randomize, the objects its arguments refer to (18.12). The generated code drives
// it, reads every handle and runs all user code; this keeps the sets and the order.
// The code that begins a session ends it, on every way out of its body.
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
    uint32_t path   = 0; // its first entry of Session::paths, if the handle has any
};

struct Session {
    std::vector<Link>                         links;     // the roots, then what the walk follows
    std::vector<uint32_t>                     stack;     // links still to follow, the next one last
    std::vector<uint32_t>                     found;     // links of the object being visited, in declaration order
    std::vector<uint32_t>                     order;     // the link that reached each visited object first
    std::vector<uint64_t>                     paths;     // the indices to the handles of the links
    uint32_t                                  linked     = 0;       // entries of `paths` that have their link
    ankerl::unordered_dense::set<uint64_t>    visited;   // objects in `order`
    ankerl::unordered_dense::set<uint64_t>    hooked;    // objects whose pre_randomize was called
    ankerl::unordered_dense::set<const void*> left_out;  // static variables no argument names
    ankerl::unordered_dense::set<const void*> assigned;  // static variables already assigned
    std::array<uint64_t, 4>                   own_rng{}; // the generator of a std::randomize call
    std::optional<uint64_t*>                  rng;       // the called object's
    std::optional<const uint64_t*>            names;     // what the call's arguments name
    uint64_t                                  answer     = 0;       // what the handle last asked about leads to
    uint32_t                                  roots      = 0;       // links that are roots
    uint32_t                                  next_root  = 0;       // the first root the walk has not followed
    uint32_t                                  current    = 0;       // the link of the object being visited
    uint32_t                                  at         = 0;       // the last index rt_rand_at was asked for
    bool                                      has_inline = false;   // inline constraints are stashed
    // Static variables that a constraint solve gives a value.
    ankerl::unordered_dense::set<const void*> claimed;
    uint32_t                                  asked      = kNoLink; // the link being checked, if a path is
    bool                                      reached    = true;    // no handle of that path has changed
    bool                                      walk_again = false;
};

// Buffers of rand_soft_order, kept for their memory.
struct SoftOrder {
    // The links of each visited object are one run of `links`: [first, end) by its own.
    ankerl::unordered_dense::map<uint32_t, std::pair<uint32_t, uint32_t>> handles;
    ankerl::unordered_dense::map<uint64_t, uint32_t>                      reached_by; // a link, by object
    ankerl::unordered_dense::set<uint64_t>                                placed;
    std::vector<uint32_t>                                                 stack;
};
SoftOrder g_order;

// Sessions nest as calls do. Those past `g_depth` are kept for their memory.
std::vector<Session> g_sessions;
size_t               g_depth = 0;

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
    s.found.clear();
    s.order.clear();
    s.paths.clear();
    s.linked = 0;
    reset(s.visited);
    s.next_root  = 0;
    s.current    = 0;
    s.asked      = kNoLink;
    s.walk_again = false;
}

void add_root(Session& s, uint64_t object) {
    assert(s.links.size() == s.roots && "the roots are given before the walk");
    s.links.push_back(Link{ .object = object });
    ++s.roots;
}

// A new session, with no root yet.
Session& open_session() {
    if (g_depth == g_sessions.size()) {
        g_sessions.emplace_back();
    }
    Session& s = g_sessions[g_depth++];
    s.links.clear();
    s.roots = 0;
    start_walk(s);
    s.at         = 0;
    s.has_inline = false;
    reset(s.claimed);
    reset(s.hooked);
    reset(s.left_out);
    reset(s.assigned);
    s.rng   = std::nullopt;
    s.names = std::nullopt;
    return s;
}

} // namespace

// The session of a call of randomize() on `object`, whose generator is `rng`. `names`
// is what its arguments name (LRM 18.11), or null when it has none: the number of
// words for object variables, the number for static ones, then those words, with bit
// `ordinal % 64` of word `ordinal / 64` set for a variable they name.
extern "C" uint64_t rt_rand_begin(const uint64_t* names, uint64_t object, uint64_t* rng) {
    Session& s = open_session();
    add_root(s, object);
    s.rng   = rng;
    if (names != nullptr) {
        s.names = names;
    }
    return g_depth;
}

// The session of a std::randomize call, on the objects then given by rt_rand_root. No
// object is called, so the values come from a generator seeded by the calling thread
// (LRM 18.14.2).
extern "C" uint64_t rt_rand_begin_scope(uint64_t seed) {
    Session& s = open_session();
    rt_urandom_seed(s.own_rng.data(), seed);
    return g_depth;
}

extern "C" void rt_rand_set_names(uint64_t token, const uint64_t* names) {
    session(token).names = names;
}

extern "C" void rt_rand_bind(uint64_t token, uint64_t* rng) {
    session(token).rng = rng;
}

extern "C" void rt_rand_root(uint64_t token, uint64_t object) {
    if (object != 0) {
        add_root(session(token), object);
    }
}

// The next object of the walk, or 0 when it is complete.
extern "C" uint64_t rt_rand_next(uint64_t token) {
    Session& s = session(token);
    s.stack.insert(s.stack.end(), s.found.rbegin(), s.found.rend());
    s.found.clear();
    while (!s.stack.empty() || s.next_root < s.roots) {
        uint32_t k = 0;
        if (s.stack.empty()) {
            k = s.next_root++;
        } else {
            k = s.stack.back();
            s.stack.pop_back();
        }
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
    if (s.asked == kNoLink) {
        if (s.hooked.contains(s.links[s.current].object)) {
            return 0;
        }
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

// One of the indices to the handle that the next rt_rand_link records.
extern "C" void rt_rand_step(uint64_t token, uint64_t index) {
    session(token).paths.push_back(index);
}

extern "C" uint64_t rt_rand_path(uint64_t token, uint64_t k) {
    const Session& s = session(token);
    return s.paths[s.links[s.asked].path + k];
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
    Session& s = session(token);
    s.at       = static_cast<uint32_t>(index);
    return index < s.order.size() ? s.links[s.order[index]].object : 0;
}

// A handle of the object being visited.
extern "C" void rt_rand_link(uint64_t token, uint64_t object, uint32_t key, uint64_t index) {
    assert(object != 0 && "a null handle is not followed");
    Session& s = session(token);
    s.found.push_back(static_cast<uint32_t>(s.links.size()));
    s.links.push_back(Link{ object, s.current, key, index, s.linked });
    s.linked = static_cast<uint32_t>(s.paths.size());
}

// Whether the arguments of the call say which variables of `object` are random, as
// they do for the object it is called on (LRM 18.11).
extern "C" uint64_t rt_rand_named(uint64_t token, uint64_t object) {
    const Session& s = session(token);
    return s.names && object == s.links[0].object ? 1 : 0;
}

// Word `index` of what the arguments name, among object or static variables.
extern "C" uint64_t rt_rand_names(uint64_t token, uint32_t shared, uint32_t index) {
    const Session& s = session(token);
    assert(s.names && "a call with arguments");
    const uint64_t* const names = *s.names;
    if (index >= names[shared]) {
        return 0;
    }
    return names[2 + (shared != 0 ? names[0] : 0) + index];
}

// A static variable the arguments leave out is random for no object of the call: its
// rand_mode is one for all of them (LRM 18.8, 18.11).
extern "C" void rt_rand_leave_out(uint64_t token, const void* variable) {
    session(token).left_out.insert(variable);
}

extern "C" uint64_t rt_rand_left_out(uint64_t token, const void* variable) {
    return session(token).left_out.contains(variable) ? 1 : 0;
}

// 1 the first time a call assigns a static variable, which is one variable however many
// objects share it (LRM 18.4.2, 18.8).
extern "C" uint64_t rt_rand_take(uint64_t token, const void* variable) {
    return session(token).assigned.insert(variable).second ? 1 : 0;
}

// Exchange `rng`, an object's generator, with the call's, around the draws of that
// object: every value of a call comes from one generator (LRM 18.14.3, 18.15), and
// no other object's advances.
extern "C" void rt_rand_swap(uint64_t token, uint64_t* rng) {
    Session&        s    = session(token);
    uint64_t* const from = s.rng.value_or(s.own_rng.data());
    if (from != rng) {
        std::swap_ranges(rng, rng + 4, from);
    }
}

// Ends the session `token`, if any, and any begun inside it that was left open.
extern "C" void rt_rand_end(uint64_t token) {
    if (token != 0) {
        g_depth = std::min(g_depth, static_cast<size_t>(token - 1));
    }
}

namespace rt_internal {

void rand_soft_order(uint64_t token, std::vector<uint64_t>& objects) {
    const Session& s = session(token);
    auto& [handles, reached_by, placed, stack] = g_order;
    handles.clear();
    reached_by.clear();
    placed.clear();
    for (uint32_t k = s.roots; k < s.links.size(); ++k) {
        const auto [it, fresh] = handles.try_emplace(s.links[k].parent, k, k);
        it->second.second      = k + 1;
    }
    for (const uint32_t k : s.order) {
        reached_by.emplace(s.links[k].object, k);
    }
    // Highest first: an object, then what its handles lead to from the last to the
    // first. An object has the place where it is first seen, which is its highest.
    objects.clear();
    stack.clear();
    for (uint32_t k = 0; k < s.roots; ++k) {
        stack.push_back(k);
    }
    while (!stack.empty()) {
        const uint64_t object = s.links[stack.back()].object;
        stack.pop_back();
        const auto visit = reached_by.find(object);
        if (visit == reached_by.end() || !placed.insert(object).second) {
            continue;
        }
        objects.push_back(object);
        if (const auto it = handles.find(visit->second); it != handles.end()) {
            for (uint32_t k = it->second.first; k < it->second.second; ++k) {
                stack.push_back(k);
            }
        }
    }
    std::ranges::reverse(objects);
}

bool rand_in_call(uint64_t token, uint64_t object) {
    return session(token).visited.contains(object);
}

uint32_t rand_object_index(uint64_t token) {
    return session(token).at;
}

bool rand_claim(uint64_t token, const void* variable) {
    Session& s = session(token);
    if (s.claimed.contains(variable)) {
        return true;
    }
    // Assigned already: an argument of std::randomize.
    if (!s.assigned.insert(variable).second) {
        return false;
    }
    s.claimed.insert(variable);
    return true;
}

uint64_t* rand_rng(uint64_t token) {
    Session& s = session(token);
    return s.rng.value_or(s.own_rng.data());
}

bool& rand_has_inline(uint64_t token) {
    return session(token).has_inline;
}

void rand_reset() {
    g_depth = 0;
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
