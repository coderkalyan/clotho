#pragma once

// Compiled code kept between runs: a directory that maps a key to a relocatable object. It
// stores bytes under a digest and knows nothing about what made them; the key's owner
// (compile_modules) hashes everything that decides the object into it. An object is checked
// when it is read, so a damaged one is compiled again.

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include <llvm/ADT/ArrayRef.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/Support/Error.h>

namespace clotho::ir {

class ObjectCache {
public:
    // A BLAKE3 digest.
    using Key = std::array<uint8_t, 32>;

    // Room for some tens of versions of a large design: Rocket's objects take 81 MB.
    static constexpr uint64_t kMaxBytes = uint64_t{ 5 } << 30;
    // Pruning looks at every file, about 2 s for 5 GB of small objects, and the simulation
    // waits for it. Until the next time, the cache can be larger than its limit.
    static constexpr std::chrono::seconds kPruneInterval = std::chrono::hours(24);

    // Use `dir`, which is created if it does not exist. Fails if it cannot be, or if another
    // user owns it or can write to it: what is in it runs as this user.
    static llvm::Expected<ObjectCache> open(std::string dir, uint64_t max_bytes = kMaxBytes);

    // The object stored under `key`, which then counts as used now. Empty if there is none,
    // or if what is there is not what was stored.
    std::optional<llvm::SmallVector<char, 0>> find(const Key& key) const;

    // Store `object` under `key`. Other processes see all of it or nothing. A failure only
    // means that the object is not found later.
    void store(const Key& key, llvm::ArrayRef<char> object) const;

    // Remove the least recently used objects beyond `max_bytes`, unless that was done less
    // than `interval` ago. LLVM's own limits apply too: 75% of the space that the disk has
    // free or the cache takes, and a million files.
    void prune(std::chrono::seconds interval = kPruneInterval) const;

private:
    ObjectCache(std::string dir, uint64_t max_bytes)
      : dir_(std::move(dir))
      , max_bytes_(max_bytes) {}

    std::string path_of(const Key& key) const;

    std::string dir_;
    uint64_t    max_bytes_;
};

} // namespace clotho::ir
