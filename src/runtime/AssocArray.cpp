// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// Associative arrays (LRM 7.8/7.9).

#include "Element.h"
#include "GcBuffers.h"
#include "Runtime.h"
#include "RuntimeInternal.h"

#include <ankerl/unordered_dense.h>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace rt_internal;

namespace {

// -- Associative arrays (LRM 7.8/7.9) --
//
// The map is keyed by order-preserving key bytes (docs/design/containers.md), so
// hashing / equality / ordering are the same for every key type. The value is the
// element slot bytes (which may carry managed sub-handles, serviced through the
// rt_elem_ops descriptor).

// Unsigned lexicographic order (shorter-is-less on a prefix) — the order the
// backend's normalization is built to make equal to each key kind's LRM order.
struct AssocKeyLess {
    static bool less(std::string_view a, std::string_view b) {
        const size_t n = a.size() < b.size() ? a.size() : b.size();
        const int    c = std::memcmp(a.data(), b.data(), n);
        if (c != 0) {
            return c < 0;
        }
        return a.size() < b.size();
    }
};

// The alloc site of the associative-array operation currently in flight. A
// std::vector reaches its allocator with no room for an extra argument, so the
// slot allocator below reads the site from here rather than carrying it. Single
// writer -- the simulation thread -- which is the assumption g_diag_wheel makes
// too.
const rt_alloc_site* g_assoc_site = nullptr;

// Scoped set/restore of g_assoc_site. Restoring rather than clearing is what
// keeps the innermost site reporting when an element copy recurses into a
// nested associative array.
struct AssocSiteScope {
    const rt_alloc_site* prev;

    explicit AssocSiteScope(const rt_alloc_site* s) : prev(g_assoc_site) { g_assoc_site = s; }
    ~AssocSiteScope() { g_assoc_site = prev; }
    AssocSiteScope(const AssocSiteScope&)            = delete;
    AssocSiteScope& operator=(const AssocSiteScope&) = delete;
};

// std::vector allocator that routes an element-slot buffer through the runtime's
// checked allocator, so an associative array's element heap fails the way every
// other container's does -- a located fatal naming the statement -- instead of
// raising std::bad_alloc inside an entry point reached across a C ABI that has
// no unwind tables to carry it out. Stateless (the site comes from
// g_assoc_site), so slot vectors stay swappable and the map may relocate them.
template <class T>
struct CheckedAlloc {
    using value_type = T;

    CheckedAlloc() = default;
    template <class U>
    constexpr CheckedAlloc(const CheckedAlloc<U>& /*other*/) noexcept {}

    T* allocate(std::size_t n) {
        return static_cast<T*>(rt_alloc_elems_checked(n, sizeof(T), g_assoc_site, rt_diag_now()));
    }
    void deallocate(T* p, std::size_t n) noexcept { buffer_free(p, n * sizeof(T)); }

    template <class U>
    bool operator==(const CheckedAlloc<U>& /*other*/) const noexcept {
        return true;
    }
};

// One element's slot bytes: `stride` of them, owning whatever managed handles
// the element descriptor places inside.
using SlotVec = std::vector<uint8_t, CheckedAlloc<uint8_t>>;

// An entry's key: the normalized key bytes, held in a string whose buffer comes from the
// checked allocator like every other allocation the array owns.
using Key = std::basic_string<char, std::char_traits<char>, CheckedAlloc<char>>;

// Hash and equality over the key bytes, so a lookup compares a span against a Key without
// building one.
struct KeyHash {
    using is_transparent = void;
    using is_avalanching = void;
    uint64_t operator()(std::string_view k) const noexcept {
        return ankerl::unordered_dense::hash<std::string_view>{}(k);
    }
};
struct KeyEqual {
    using is_transparent = void;
    bool operator()(std::string_view a, std::string_view b) const noexcept { return a == b; }
};

using EntryMap = ankerl::unordered_dense::map<Key, SlotVec, KeyHash, KeyEqual,
                                              CheckedAlloc<std::pair<Key, SlotVec>>>;

struct AssocMap {
    EntryMap entries;
    // Traversal index (docs/design/containers.md): while `order_valid`, `order[head..]` holds the
    // position in `entries` of every key, in ascending key order. Positions, not key addresses:
    // growth relocates every Key, and an erase moves only the last entry, into the hole.
    std::vector<uint32_t, CheckedAlloc<uint32_t>> order;
    size_t                                        head        = 0;
    bool                                          order_valid = false;
#ifdef CLOTHO_EXTRA_ASSERTS
    size_t ops_since_check = 0;
#endif
    // The `'{default: v}` value (LRM 7.9.11), returned by a read of an absent
    // key. Per-array state rather than an entry, so it is invisible to
    // num/exists/first/next and survives a.delete(). A new entry starts from it (LRM 7.8.7),
    // but only if a literal gave it: the slot also holds the event that reads of absent keys
    // share, and each entry has an event of its own (Table 6-7).
    SlotVec default_slot;
    bool    has_default   = false;
    bool    default_given = false;

    const Key& key_at(uint32_t pos) const {
        return entries.values()[pos].first;
    }

    void drop_order() {
        order.clear();
        head        = 0;
        order_valid = false;
    }

    void ensure_order() {
        if (order_valid) {
            return;
        }
        assert(entries.size() < UINT32_MAX && "entry positions are 32-bit");
        const auto n = static_cast<uint32_t>(entries.size());
        order.resize(n);
        for (uint32_t i = 0; i < n; ++i) {
            order[i] = i;
        }
        std::sort(order.begin(), order.end(), [this](uint32_t a, uint32_t b) {
            return AssocKeyLess::less(key_at(a), key_at(b));
        });
        head        = 0;
        order_valid = true;
        check_order(true);
    }

    size_t lower_bound(std::string_view k) const {
        const auto first = order.begin() + static_cast<ptrdiff_t>(head);
        return static_cast<size_t>(
          std::partition_point(first, order.end(), [&](uint32_t p) { return AssocKeyLess::less(key_at(p), k); }) -
          order.begin());
    }
    size_t upper_bound(std::string_view k) const {
        const auto first = order.begin() + static_cast<ptrdiff_t>(head);
        return static_cast<size_t>(
          std::partition_point(first, order.end(), [&](uint32_t p) { return !AssocKeyLess::less(k, key_at(p)); }) -
          order.begin());
    }
    size_t order_end() const {
        return order.size();
    }
    const Key* key_in_order(size_t i) const {
        return &key_at(order[i]);
    }

    // The entry at dense position `pos` was just appended.
    void order_insert(uint32_t pos) {
        if (!order_valid) {
            return;
        }
        const size_t at = lower_bound(key_at(pos));
        if (at == head && head > 0) {
            order[--head] = pos;
        } else {
            order.insert(order.begin() + static_cast<ptrdiff_t>(at), pos);
        }
        check_order(false);
    }

    // Call before `entries.erase` of the entry at dense position `pos`: the erase moves the
    // last entry into `pos`, and this repairs the index for both. The index is consistent
    // again only after the erase, so the check is the caller's, after it.
    void order_erase(uint32_t pos) {
        if (!order_valid) {
            return;
        }
        const size_t at = lower_bound(key_at(pos));
        assert(at < order.size() && order[at] == pos && "the erased entry is in the index");
        if (at == head) {
            ++head;
        } else {
            order.erase(order.begin() + static_cast<ptrdiff_t>(at));
        }
        const auto last = static_cast<uint32_t>(entries.size() - 1);
        if (last != pos) {
            const size_t moved = lower_bound(key_at(last));
            assert(moved < order.size() && order[moved] == last && "the moved entry is in the index");
            order[moved] = pos;
        }
        if (head == order.size()) {
            order.clear();
            head = 0;
        } else if (head > order.size() / 2) {
            order.erase(order.begin(), order.begin() + static_cast<ptrdiff_t>(head));
            head = 0;
        }
    }

    // The full check is linear, so outside a fresh build it runs once per `entries.size()`
    // changes: amortized constant per operation, so a build that has it does not turn a drain
    // quadratic.
    void check_order([[maybe_unused]] bool force) {
#ifdef CLOTHO_EXTRA_ASSERTS
        if (!order_valid || (!force && ++ops_since_check < entries.size())) {
            return;
        }
        ops_since_check = 0;
        assert(head <= order.size() && order.size() - head == entries.size() && "the index covers each entry");
        for (size_t i = head; i < order.size(); ++i) {
            assert(order[i] < entries.size() && "an index position is in range");
            assert(i == head || AssocKeyLess::less(key_at(order[i - 1]), key_at(order[i])));
        }
#endif
    }
};

AssocMap* assoc_impl(rt_assoc* h) { return static_cast<AssocMap*>(h->impl); }

// Allocate and construct one AssocMap through the checked allocator. A bare
// `new` raises std::bad_alloc, which cannot propagate out of a runtime entry
// point reached across a C ABI with no unwind tables; this reports the same
// located fatal a dynamic array's failed allocation does.
AssocMap* assoc_new(const rt_alloc_site* site) {
    void* raw = rt_alloc_checked(sizeof(AssocMap), site, rt_diag_now());
    return new (raw) AssocMap();
}

// Makes the empty `slot` an element that holds a copy of the one at `from`.
void slot_copy_construct(SlotVec& slot, const rt_elem_ops* ops, const uint8_t* from, const rt_alloc_site* site) {
    slot.resize(static_cast<size_t>(ops->stride));
    copy_element(ops, slot.data(), from, site);
}

// Deinit every element value through the descriptor, then drop the map.
void assoc_free(AssocMap* m, const rt_elem_ops* ops) {
    if (m == nullptr) {
        return;
    }
    if (ops->kind != rt_elem_pod) {
        for (auto& kv : m->entries) {
            destroy_element(ops, kv.second.data());
        }
        if (m->has_default) {
            destroy_element(ops, m->default_slot.data());
        }
    }
    // Matches assoc_new: the storage came from the checked allocator, so it is
    // destroyed by hand and returned to free() rather than to operator delete.
    m->~AssocMap();
    buffer_free(m, sizeof(AssocMap));
}

// Drop every entry but keep the map alive, so the pattern default survives.
void assoc_clear_entries(AssocMap* m, const rt_elem_ops* ops) {
    if (ops->kind != rt_elem_pod) {
        for (auto& kv : m->entries) {
            destroy_element(ops, kv.second.data());
        }
    }
    m->entries.clear();
    m->drop_order();
}

void assoc_set_span(const Key* k, const uint8_t** out_ptr, uint32_t* out_len) {
    *out_ptr = reinterpret_cast<const uint8_t*>(k->data());
    *out_len = static_cast<uint32_t>(k->size());
}

} // namespace

extern "C" void* rt_assoc_get_ptr(rt_assoc* h, const uint8_t* kptr, uint32_t klen) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr) {
        return nullptr;
    }
    const auto it = m->entries.find(
      std::string_view(reinterpret_cast<const char*>(kptr), static_cast<size_t>(klen)));
    if (it != m->entries.end()) {
        return it->second.data();
    }
    // Absent key: the pattern default when one was set (LRM 7.9.11 -- and no
    // warning), else null so the backend materializes the Table 7-1 element
    // default. Neither creates an entry.
    return m->has_default ? m->default_slot.data() : nullptr;
}

extern "C" void* rt_assoc_put_ptr(rt_assoc* h, const rt_elem_ops* ops, const uint8_t* kptr,
                                  uint32_t klen, const rt_alloc_site* site) {
    const AssocSiteScope scope(site);
    AssocMap*            m = assoc_impl(h);
    if (m == nullptr) {
        m       = assoc_new(site);
        h->impl = m;
    }
    // Looked up by its bytes, so that only a new entry pays for a copy of the key.
    const std::string_view key(reinterpret_cast<const char*>(kptr), static_cast<size_t>(klen));
    const auto             it = m->entries.find(key);
    if (it != m->entries.end()) {
        // The entry already exists, so nothing about the array's shape changes:
        // a plain overwrite of a present key is the one write that leaves every
        // ref valid, and it does not touch the epoch.
        return it->second.data();
    }
    // The entry holds its key while its element is built, so that a collection in the
    // build finds what the key names; its slot stays empty until the element is whole,
    // so that no collection walks a part of one.
    auto&   slot = m->entries[Key(key)];
    SlotVec built;
    if (m->default_given) {
        slot_copy_construct(built, ops, m->default_slot.data(), site);
    } else {
        built.resize(static_cast<size_t>(ops->stride));
        elem_init_unpublished(ops, built.data(), 0, 1);
    }
    slot = std::move(built);
    m->order_insert(static_cast<uint32_t>(m->entries.size() - 1));
    // Creating an entry changes num(), the first/next traversal order and which
    // keys resolve. Slot buffers are separately owned and do not move, so the
    // bump is conservative -- but a ref's guard checks the container, not one
    // slot (docs/design/data-model.md).
    ++h->epoch;
    return slot.data();
}

extern "C" void* rt_assoc_default_ptr(rt_assoc* h, const rt_elem_ops* ops, int given, const rt_alloc_site* site) {
    const AssocSiteScope scope(site);
    AssocMap*            m = assoc_impl(h);
    if (m == nullptr) {
        m       = assoc_new(site);
        h->impl = m;
    }
    if (!m->has_default) {
        m->default_slot.resize(static_cast<size_t>(ops->stride));
        elem_init_unpublished(ops, m->default_slot.data(), 0, 1);
        m->has_default = true;
        // Creating the default changes what a read of an absent key resolves to.
        // Writing through the returned pointer afterwards does not, so only the
        // call that creates the slot bumps.
        ++h->epoch;
    }
    m->default_given |= given != 0;
    return m->default_slot.data();
}

extern "C" int rt_assoc_exists(rt_assoc* h, const uint8_t* kptr, uint32_t klen) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr) {
        return 0;
    }
    return m->entries.contains(
             std::string_view(reinterpret_cast<const char*>(kptr), static_cast<size_t>(klen)))
             ? 1
             : 0;
}

extern "C" int rt_assoc_default_given(const rt_assoc* h) {
    const AssocMap* m = assoc_impl(const_cast<rt_assoc*>(h));
    return m != nullptr && m->default_given ? 1 : 0;
}

extern "C" void rt_assoc_delete_key(rt_assoc* h, const rt_elem_ops* ops, const uint8_t* kptr,
                                    uint32_t klen) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr) {
        return;
    }
    const auto it = m->entries.find(
      std::string_view(reinterpret_cast<const char*>(kptr), static_cast<size_t>(klen)));
    if (it == m->entries.end()) {
        return;
    }
    if (ops->kind != rt_elem_pod) {
        destroy_element(ops, it->second.data());
    }
    m->order_erase(static_cast<uint32_t>(it - m->entries.begin()));
    m->entries.erase(it);
    m->check_order(false);
    // Reached only when an entry really was erased -- an absent key returned
    // above without touching the epoch.
    ++h->epoch;
}

extern "C" void rt_assoc_delete_all(rt_assoc* h, const rt_elem_ops* ops) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr) {
        // Already empty: nothing is destroyed, so the epoch stays put.
        return;
    }
    ++h->epoch;
    if (m->has_default) {
        // The pattern default outlives the entries (LRM 7.9.11 keeps it
        // independent of the array's contents), so the map has to stay.
        assoc_clear_entries(m, ops);
        return;
    }
    assoc_free(m, ops);
    h->impl = nullptr;
}

extern "C" void rt_assoc_reset(rt_assoc* h, const rt_elem_ops* ops) {
    assoc_free(assoc_impl(h), ops);
    h->impl = nullptr;
    // Advanced, never zeroed, so an epoch is never reused within a run: a ref
    // formed against the discarded contents stays distinguishable from one
    // formed against whatever replaces them. assign and move each call this
    // exactly once, which is where their single bump comes from.
    ++h->epoch;
}

extern "C" uint64_t rt_assoc_num(rt_assoc* h) {
    AssocMap* m = assoc_impl(h);
    return m == nullptr ? 0 : static_cast<uint64_t>(m->entries.size());
}

extern "C" uint32_t rt_assoc_pair(const rt_assoc* a,
                                  const rt_assoc* b,
                                  uint64_t*       pos,
                                  const void**    va,
                                  const void**    vb) {
    const AssocMap* ma  = assoc_impl(const_cast<rt_assoc*>(a));
    const AssocMap* mb  = assoc_impl(const_cast<rt_assoc*>(b));
    const uint64_t  num = ma == nullptr ? 0 : ma->entries.size();
    assert(*pos <= num && "the array did not change between the steps");
    // Of two arrays with as many entries each, neither has a key of its own if every key of one
    // is in the other.
    if (*pos == 0 && num != (mb == nullptr ? 0 : mb->entries.size())) {
        return rt_assoc_pair_differ;
    }
    if (*pos == num) {
        return rt_assoc_pair_none;
    }
    const auto& [key, slot] = ma->entries.values()[static_cast<size_t>((*pos)++)];
    const auto it           = mb->entries.find(key);
    if (it == mb->entries.end()) {
        return rt_assoc_pair_differ;
    }
    *va = slot.data();
    *vb = it->second.data();
    return rt_assoc_pair_found;
}

// The collector's precise walk over an associative array (Runtime.h:934-941). The
// only export of the map's interior, and deliberately the narrowest one that works:
// the entries live in an unordered_dense whose per-entry SlotVec payloads relocate
// on rehash, so an address handed out now is not an address later and no external
// code can iterate the map by address.
//
// Read-only by contract. The visitor marks; it must not insert, erase or resize,
// which would invalidate the iterator this loop holds -- so the entry count is
// captured before the walk and asserted unchanged after it.
extern "C" void rt_assoc_visit(const rt_assoc* h,
                               void (*visit)(void* elem, const uint8_t* key, uint32_t klen,
                                             void* ctx),
                               void* ctx) {
    assert(h != nullptr && "a visit needs an initialized associative-array handle");
    assert(visit != nullptr && "a visit needs a visitor");
    AssocMap* m = assoc_impl(const_cast<rt_assoc*>(h));
    if (m == nullptr) {
        // A null impl IS the empty array -- no map is allocated until the first
        // entry-creating put or default_ptr, and every reader spells that out the
        // same way (rt_assoc_num, :2351-2354; rt_assoc_get_ptr, :2228-2232).
        return;
    }
    [[maybe_unused]] const size_t entries_before = m->entries.size();
    for (auto& kv : m->entries) {
        visit(kv.second.data(), reinterpret_cast<const uint8_t*>(kv.first.data()),
              static_cast<uint32_t>(kv.first.size()), ctx);
    }
    // The pattern default (LRM 7.9.11) is a live element image with no key: a read of
    // ANY absent index yields it, so a class handle inside it is a strong reference
    // just as an entry's is (docs/design/garbage-collection.md). A null `key` is
    // the unambiguous marker for it -- std::string::data() never returns null, not
    // even for the empty string a[""] legitimately produces, so no real entry can
    // present one.
    if (m->has_default) {
        assert(m->default_slot.data() != nullptr && "a present default owns its slot");
        visit(m->default_slot.data(), nullptr, 0, ctx);
    }
    assert(m->entries.size() == entries_before && "a visitor mutated the map");
}

extern "C" int rt_assoc_first(rt_assoc* h, const uint8_t** out_ptr, uint32_t* out_len) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr || m->entries.empty()) {
        return 0;
    }
    m->ensure_order();
    assoc_set_span(m->key_in_order(m->head), out_ptr, out_len);
    return 1;
}

extern "C" int rt_assoc_last(rt_assoc* h, const uint8_t** out_ptr, uint32_t* out_len) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr || m->entries.empty()) {
        return 0;
    }
    m->ensure_order();
    assoc_set_span(m->key_in_order(m->order_end() - 1), out_ptr, out_len);
    return 1;
}

extern "C" int rt_assoc_next(rt_assoc* h, const uint8_t* cur_ptr, uint32_t cur_len,
                             const uint8_t** out_ptr, uint32_t* out_len) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr || m->entries.empty()) {
        return 0;
    }
    const std::string_view cur(reinterpret_cast<const char*>(cur_ptr),
                               static_cast<size_t>(cur_len));
    m->ensure_order();
    // First key strictly greater than `cur`, robust to cur absent.
    const size_t at = m->upper_bound(cur);
    if (at == m->order_end()) {
        return 0;
    }
    assoc_set_span(m->key_in_order(at), out_ptr, out_len);
    return 1;
}

extern "C" int rt_assoc_prev(rt_assoc* h, const uint8_t* cur_ptr, uint32_t cur_len,
                             const uint8_t** out_ptr, uint32_t* out_len) {
    AssocMap* m = assoc_impl(h);
    if (m == nullptr || m->entries.empty()) {
        return 0;
    }
    const std::string_view cur(reinterpret_cast<const char*>(cur_ptr),
                               static_cast<size_t>(cur_len));
    m->ensure_order();
    // Largest key strictly less than `cur`: lower_bound, then step back.
    const size_t at = m->lower_bound(cur);
    if (at == m->head) {
        return 0;
    }
    assoc_set_span(m->key_in_order(at - 1), out_ptr, out_len);
    return 1;
}

extern "C" void rt_assoc_assign(rt_assoc* dst, const rt_assoc* src, const rt_elem_ops* ops, const rt_alloc_site* site) {
    if (dst == src) {
        return;
    }
    const AssocSiteScope scope(site);
    // The pattern default is part of the value, so the copy replaces dst's
    // default with src's -- reset, do not delete_all, so that assigning an
    // array with no default clears the target's. That reset is also where dst's
    // single epoch bump for this assignment comes from.
    rt_assoc_reset(dst, ops);
    AssocMap* sm = assoc_impl(const_cast<rt_assoc*>(src));
    if (sm == nullptr || (sm->entries.empty() && !sm->has_default)) {
        return;
    }
    auto* dm  = assoc_new(site);
    dst->impl = dm;
    dm->entries.reserve(sm->entries.size());
    for (const auto& kv : sm->entries) {
        slot_copy_construct(dm->entries[kv.first], ops, kv.second.data(), site);
    }
    if (sm->has_default) {
        slot_copy_construct(dm->default_slot, ops, sm->default_slot.data(), site);
        dm->has_default   = true;
        dm->default_given = sm->default_given;
    }
}

extern "C" void rt_assoc_move(rt_assoc* dst, rt_assoc* src, const rt_elem_ops* ops) {
    move_contents(dst, src, [&](rt_assoc* h) { rt_assoc_reset(h, ops); });
}

namespace rt_internal {

AssocEntry assoc_entry(const rt_assoc* h, uint64_t i) {
    AssocMap* m = assoc_impl(const_cast<rt_assoc*>(h));
    assert(m != nullptr && i < m->entries.size() && "an entry is within the array");
    m->ensure_order();
    const auto& [key, slot] = m->entries.values()[m->order[m->head + static_cast<size_t>(i)]];
    return { key, const_cast<uint8_t*>(slot.data()) };
}

} // namespace rt_internal

// -- Associative arrays whose key is a struct, an unpacked array or a container --
namespace {

struct EncodedKey {
    const uint8_t* ptr;
    uint32_t       len;
    bool           valid; // false for a key with an x or z bit (LRM 7.8.6)
};

// The bytes stay until the next encode, and no operation needs two keys at once: what one
// runs between encoding a key and its last use of it (creating or destroying an element, a
// collection) never encodes another.
EncodedKey encode_key(const rt_key_table* t, const void* key) {
    static rt_key_buf buf;
    const uint64_t    room = t->fixed_bytes + rt_key_buf_slack;
    if (static_cast<uint64_t>(buf.end - buf.data) < room) {
        rt_key_buf_grow(&buf, buf.data, room);
    }
    const int64_t len = t->encode(t, key, &buf);
    assert(len <= buf.end - buf.data && "an encoder stays within its buffer");
    return { buf.data, static_cast<uint32_t>(len), len >= 0 };
}

} // namespace

extern "C" int rt_assoc_key_valid(const void* key, const rt_key_table* t) {
    return encode_key(t, key).valid ? 1 : 0;
}

extern "C" void* rt_assoc_get_raw(rt_assoc* h, const void* key, const rt_key_table* t) {
    const EncodedKey k = encode_key(t, key);
    return k.valid ? rt_assoc_get_ptr(h, k.ptr, k.len) : nullptr;
}

extern "C" void* rt_assoc_put_raw(rt_assoc*            h,
                                  const rt_elem_ops*   ops,
                                  const void*          key,
                                  const rt_key_table*  t,
                                  const rt_alloc_site* site) {
    const EncodedKey k = encode_key(t, key);
    return k.valid ? rt_assoc_put_ptr(h, ops, k.ptr, k.len, site) : nullptr;
}

extern "C" int rt_assoc_exists_raw(rt_assoc* h, const void* key, const rt_key_table* t) {
    const EncodedKey k = encode_key(t, key);
    return k.valid ? rt_assoc_exists(h, k.ptr, k.len) : 0;
}

extern "C" void rt_assoc_delete_raw(rt_assoc* h, const rt_elem_ops* ops, const void* key, const rt_key_table* t) {
    const EncodedKey k = encode_key(t, key);
    if (k.valid) {
        rt_assoc_delete_key(h, ops, k.ptr, k.len);
    }
}

extern "C" int rt_assoc_step_raw(rt_assoc*            h,
                                 void*                key,
                                 const rt_key_table*  t,
                                 uint32_t             step,
                                 const rt_alloc_site* site) {
    const uint8_t* found = nullptr;
    uint32_t       len   = 0;
    int            got   = 0;
    if (step == rt_assoc_step_first) {
        got = rt_assoc_first(h, &found, &len);
    } else if (step == rt_assoc_step_last) {
        got = rt_assoc_last(h, &found, &len);
    } else if (const EncodedKey k = encode_key(t, key); k.valid) {
        got = step == rt_assoc_step_next ? rt_assoc_next(h, k.ptr, k.len, &found, &len)
                                         : rt_assoc_prev(h, k.ptr, k.len, &found, &len);
    }
    if (got != 0) {
        rt_key_decode(t, found, len, key, site);
    }
    return got;
}
