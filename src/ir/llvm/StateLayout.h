
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <llvm/IR/DerivedTypes.h>

#include "ir/Ir.h"
#include "ir/Module.h"
#include "ir/llvm/LValue.h"
#include "ir/plan/InstanceTree.h"
#include "ir/plan/RecordLayout.h"
#include "ir/plan/StateLayout.h"

namespace clotho::ir::backend {

// Struct-field-only leaves only (array-indexed leaves take the deferred path).
struct AggLeaf {
    std::vector<uint32_t> path;
    llvm::StructType*     slot_ty    = nullptr;
    uint32_t              width      = 0;
    bool                  four_state = false;
    bool                  has_z      = false;
    bool                  is_string  = false;
    uint32_t sh_mm_field = 0;
    uint32_t sh_z_field  = 0;
};

struct SignalSlot {
    llvm::StructType* slot_ty = nullptr;
    llvm::Type* storage_ty = nullptr;
    // From the design's StateLayout: whether it has storage, its field, and where the state
    // struct has that.
    bool     stored  = true;
    uint32_t field   = StateLayout::none;
    uint32_t element = StateLayout::none;
    uint32_t width      = 0;
    bool     four_state = false;
    // 2-state slots never have a z word; 4-state slots drop it if proven never-z.
    bool has_z = true;
    // LRM 6.6. Implies has_z.
    bool init_z = false;
    // Bit set means undriven (powers on z). For arrays, bit `leaf * width + bit`.
    std::vector<uint64_t> undriven_mask;
    bool is_real = false;
    bool     is_array   = false;
    uint32_t elem_count = 0;
    bool     nba           = false;
    bool     nba_partial   = false;
    bool     nba_dyn       = false;
    bool     nba_block     = false;
    bool     arr_masked    = false;
    bool     intra_masked  = false;
    // LRM 10.4.2. Captures the resolved destination pointer and instance context at arm time.
    bool     intra_ptr     = false;
    // Above 1, each record tracks its registered trigger ids so the first trigger removes the rest.
    uint32_t intra_trigs   = 0;
    uint32_t sh_mm_field   = 0;
    uint32_t sh_z_field    = 0;
    uint32_t sh_mask_field = 0;
    // 0 for signals with no block shadow.
    uint32_t sh_first = 0;
    uint32_t sh_count = 0;
    bool is_string = false;
    // `slot_ty` is null and `width` is unused for aggregates.
    bool                  is_agg = false;
    std::vector<AggLeaf>  static_leaves;
    Ref ir_type = Ref::Invalid;
    // `mask` is a static-leaf bitset. Implies `nba` and `nba_block`.
    bool nba_agg = false;
    bool agg_masked = false;
    bool is_dynarr = false;
    bool is_queue = false;
    bool is_assoc = false;
    // no_anchor for root-level signals.
    static constexpr uint32_t no_anchor = InstanceTree::none;
    uint32_t anchor = no_anchor;
    // StateLayout::flag.
    uint32_t cflag_base = StateLayout::none;
    // LRM 25.9, 10.4.2. Every writer takes the record path so commits stay in order.
    bool vif_rec = false;
};

// LRM 10.6. no_hold means ungated.
struct NbaHold {
    static constexpr Signal no_hold = static_cast<Signal>(UINT32_MAX);
    Signal                  force   = no_hold;
    Signal                  assign  = no_hold;

    bool operator==(const NbaHold&) const = default;
};

inline constexpr uint64_t kExpectHandlesOffset = 8;

inline constexpr uint32_t kListHeader = 1;

inline constexpr uint32_t kTriggerBits = 31;

// The state structs of a StateLayout.
struct StateTypes {
    std::vector<llvm::StructType*> regions;
    llvm::StructType*              root = nullptr;

    // Of an instance, or of the signals of none.
    llvm::StructType* of(const StateLayout& layout, uint32_t anchor) const {
        return anchor == SignalSlot::no_anchor ? root : regions[layout.region_of(anchor)];
    }
};

// The structs of a PortPlan's and a RecordPlan's layouts.
struct RecordTypes {
    std::vector<llvm::StructType*> ports;
    std::vector<llvm::StructType*> records;
};

// The nonblocking assignments of one instance are staged in a struct of their own.
struct Shadow {
    llvm::StructType*     ty      = nullptr; // null when it has none
    llvm::GlobalVariable* gv      = nullptr;
    llvm::GlobalVariable* base_gv = nullptr; // holds the address of `gv`; null until used
};

// Which imports of an instance the code lowered for it uses, empty when none is.
struct UsedImports {
    std::vector<uint8_t> signals;
    std::vector<uint8_t> functions;
};

} // namespace clotho::ir::backend
