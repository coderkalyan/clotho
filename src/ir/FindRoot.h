// The find of a union-find forest.

#pragma once

#include <cstdint>
#include <span>

namespace clotho::ir {

// The root of `i`: `parent[x]` is x's parent, and a root is its own. Halves the path it walks.
inline uint32_t find_root(std::span<uint32_t> parent, uint32_t i) {
    while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i         = parent[i];
    }
    return i;
}

} // namespace clotho::ir
