#pragma once

// Guard experiment (branch steady-census, not for merge): value speculation whose
// guards compare a stored value with the value assumed for its slot.
//
// Under CLOTHO_SPEC_SITES the lowering marks the state accesses a recompile may
// specialize with placeholder calls, and says where each access's storage lies
// (a Site). A first compilation strips them (strip). At the tier-up, on the sim
// thread, the host reads every site's storage for each instance whose code makes
// the access and decides which sites assume a value (plan); the recompile then
// replaces each placeholder (resolve):
//
// - a load of a speculated site becomes the value, unless its function makes a
//   sunk store to the same storage;
// - a blocking store sits in the branch `ne`, which becomes
//   `v != C | clotho_spec_broken`: the store, its wake service and the fire
//   happen only when the value differs from the assumed one, or once anything
//   fired (a later store of C in the same activation must still write);
// - a nonblocking staging is followed by the same compare, without the store
//   moved: its shadow is what the commit copies;
// - a fire calls clotho_spec_fire, which points every swapped wake slot back at
//   its first-compilation entry.

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include <llvm/ADT/APInt.h>

namespace llvm {
class Module;
}

namespace clotho::ir::spec {

inline constexpr uint32_t kAbsolute = ~0u;
inline constexpr uint32_t kNoSite   = ~0u;

// Where an access's storage lies. A record site: for each record of
// Design::record_groups[records], the pointer at byte `ctx_off` of the record,
// plus `off`. An absolute site: global `global` plus `off`. `bits` is the width
// of the accessed word.
struct Site {
    uint32_t    records = kAbsolute;
    uint32_t    ctx_off = 0;
    std::string global;
    uint32_t    off  = 0;
    uint32_t    bits = 0;
};

enum class WriteKind : uint8_t {
    Sunk,      // a blocking store under an `ne` placeholder
    Guarded,   // a nonblocking staging followed by one
    Unguarded, // any other write of the storage
};

struct Write {
    uint32_t  site = 0;
    WriteKind kind = WriteKind::Unguarded;
    // In a thunk body, which the tier-up recompiles.
    bool swapped = false;
    // In a thunk group whose schedule group has other rows: the dispatcher runs
    // the rest after a fire.
    bool multi_row = false;
    // In a body that runs once (initial, final).
    bool once = false;
    // The stored word is a compile-time constant, `value`.
    bool        constant = false;
    llvm::APInt value;
};

struct Design {
    bool                                  on = false;
    std::vector<Site>                     sites;
    std::vector<std::vector<std::string>> record_groups;
    std::vector<Write>                    writes;
};

// Placeholder names; each but kFire is suffixed with its word's width (".i<N>").
//   iN @clotho.spec.ld.iN(i32 site, iN v)         -- the loaded value v
//   i1 @clotho.spec.ne.iN(i32 site, iN v, i1 sunk) -- v may differ from the assumed value
//   void @clotho.spec.fire(i32 site, i32 site_z)  -- a store of the pair differed
inline constexpr const char* kLoad = "clotho.spec.ld.";
inline constexpr const char* kNe   = "clotho.spec.ne.";
inline constexpr const char* kFire = "clotho.spec.fire";

// The first compilation's reading: loads are the loaded value, every `ne` is true,
// no fire.
void strip(llvm::Module& m);

struct Stats {
    uint64_t loads      = 0; // loads replaced by a value
    uint64_t loads_kept = 0; // loads of a speculated site kept: their function stores it
    uint64_t sunk       = 0; // blocking stores behind their compare
    uint64_t guarded    = 0; // nonblocking stagings followed by one
};

// The value each speculated site assumes, and the storage (as stability layout
// rows) it reaches; a load is kept in a function that makes a sunk store to any of
// its rows.
struct Plan {
    std::unordered_map<uint32_t, llvm::APInt>           value;
    std::unordered_map<uint32_t, std::vector<uint32_t>> rows;
    // False: loads still fold, but every store stays as it is and nothing fires
    // (the unguarded reference arm, unsound).
    bool guards = true;
    // Nothing folds and every store stays; each compare that sees a value differ
    // from the assumed one calls clotho_spec_watch, and the run goes on correct
    // (finds the slots that change within a time step, which sampling misses).
    bool watch = false;
    // CLOTHO_SPEC_EXIT: what a guard that exits to generic code at once would
    // leave: no broken byte, and loads fold after a sunk store of their slot too
    // (a passing guard left memory at the value). Unsound after a fire here, as
    // nothing exits yet; for measuring with none.
    bool exit_model = false;
};

void resolve(llvm::Module& m, const Plan& plan, Stats& stats);

// Called by clotho_spec_fire2 after it sets clotho_spec_broken.
void set_fire_handler(void (*handler)(void*, uint32_t), void* arg);
// Called by clotho_spec_watch.
void set_watch_handler(void (*handler)(void*, uint32_t), void* arg);

} // namespace clotho::ir::spec

extern "C" void    clotho_spec_fire2(uint32_t site, uint32_t site_z);
extern "C" void    clotho_spec_watch(uint32_t site);
extern "C" uint8_t clotho_spec_broken;
