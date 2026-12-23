
#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

#include <llvm/IR/DerivedTypes.h>

#include "ir/Ir.h"
#include "ir/Module.h"
#include "ir/llvm/LValue.h"
#include "ir/plan/InstanceTree.h"
#include "ir/plan/NbaPlan.h"

namespace clotho::ir::backend {

// A leaf of a signal whose nonblocking updates wait in the shadow (NbaRoute::Shadow).
struct ShadowLeaf {
    uint32_t              leaf = 0; // NbaPlan::leaf_of
    Ref                   type = Ref::Invalid;
    std::vector<uint32_t> path; // its place in SignalSlot::storage_ty; empty for a packed variable
    llvm::StructType*     slot_ty       = nullptr;
    uint32_t              width         = 0;
    bool                  four_state    = false;
    bool                  has_z         = false;
    bool                  partial       = false; // as in NbaLeaf
    bool                  run_time_bits = false;
    // Fields of the shadow struct; the mask of the bits written only with run_time_bits.
    uint32_t mm_field   = 0;
    uint32_t z_field    = 0;
    uint32_t mask_field = 0;
};

struct SignalSlot {
    llvm::StructType* slot_ty = nullptr;
    llvm::Type* storage_ty = nullptr;
    std::vector<uint32_t> path;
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
    // Its records in an array or struct queue carry a mask of the bits to write.
    bool     rec_masked    = false;
    bool     intra_masked  = false;
    // LRM 10.4.2. Captures the resolved destination pointer and instance context at arm time.
    bool     intra_ptr     = false;
    // Above 1, each record tracks its registered trigger ids so the first trigger removes the rest.
    uint32_t intra_trigs   = 0;
    std::vector<ShadowLeaf> shadow; // by ascending leaf
    // The signal's fields of the shadow struct are contiguous.
    uint32_t sh_first = 0;
    uint32_t sh_count = 0;
    bool is_string = false;
    // `slot_ty` is null and `width` is unused for aggregates.
    bool is_agg    = false;
    Ref  ir_type   = Ref::Invalid;
    bool is_dynarr = false;
    bool is_queue = false;
    bool is_assoc = false;
    // no_anchor for root-level signals.
    static constexpr uint32_t no_anchor = InstanceTree::none;
    uint32_t anchor = no_anchor;
    // no_flags unless the signal holds a container that can reach a class handle.
    static constexpr uint32_t no_flags   = ~0u;
    uint32_t                  cflag_base = no_flags;
    // LRM 25.9, 10.4.2. Every writer takes the record path so commits stay in order.
    bool vif_rec = false;

    const ShadowLeaf& shadow_leaf(uint32_t leaf) const {
        const auto it = std::ranges::lower_bound(shadow, leaf, {}, &ShadowLeaf::leaf);
        assert(it != shadow.end() && it->leaf == leaf && "the plan stages this leaf in the shadow");
        return *it;
    }
};

enum class IdFamily : uint32_t { Arr, Agg, Handle, Str, Intra, TrigPos, TrigNeg, TrigAny };
inline constexpr uint32_t kIdFamilies = 8;
inline constexpr uint32_t no_id       = ~0u;

// Writer-facing per-signal struct; keeps unit code independent of the owner's record layout.
inline constexpr uint32_t no_port_elem = ~0u;
struct PortLayout {
    static constexpr std::array<uint32_t, kIdFamilies> none_ids = { no_port_elem, no_port_elem, no_port_elem, no_port_elem,
                                                                    no_port_elem, no_port_elem, no_port_elem, no_port_elem };
    llvm::StructType* ty = nullptr;
    std::array<uint32_t, kIdFamilies> id = none_ids;
    uint32_t vcd = no_port_elem;
    uint32_t shadow   = no_port_elem;
    uint32_t n_shadow = 0;
    // Indexed [Edge::Any, Positive, Negative]. no_port_elem for absent buckets.
    std::array<uint32_t, 3> sta = { no_port_elem, no_port_elem, no_port_elem };
    struct Dynamic {
        uint32_t base = no_port_elem;
        uint32_t len  = no_port_elem;
        uint32_t cap  = no_port_elem;
    };
    std::array<Dynamic, 3> dyn;
    std::array<uint32_t, 3> vif = { no_port_elem, no_port_elem, no_port_elem };
    // Bits: e=static, 3+e=dynamic, 6+e=`<= @` trigger, 9=dumped.
    uint32_t mask = no_port_elem;
    static constexpr uint32_t mask_sta  = 0;
    static constexpr uint32_t mask_dyn  = 3;
    static constexpr uint32_t mask_trig = 6;
    static constexpr uint32_t mask_vcd  = 9;
    // Joined over all bindings a unit's shared code can reach.
    uint32_t need = ~0u;
    uint32_t all  = 0;
};

// LRM 10.6. no_hold means ungated.
struct NbaHold {
    static constexpr Signal no_hold = static_cast<Signal>(UINT32_MAX);
    Signal                  force   = no_hold;
    Signal                  assign  = no_hold;

    bool operator==(const NbaHold&) const = default;
};

inline constexpr uint32_t kCtxFirstVcd = 0;
inline constexpr uint32_t kCtxShadow   = 1;
inline constexpr uint32_t kCtxState    = 2;
inline constexpr uint32_t kCtxFixed    = 3;

inline constexpr uint64_t kExpectHandlesOffset = 8;

inline constexpr uint32_t kListHeader = 1;

inline constexpr uint32_t kTriggerBits = 31;

// Each scope owns `@clotho.inst.<hier>.state` so unit code stays def-relative.
struct Anchor {
    const Instance&       inst;
    llvm::GlobalVariable* state_gv = nullptr;
    llvm::StructType* ty = nullptr;
    uint32_t n_owned = 0;
    uint32_t wake_base = 0;
    llvm::StructType*     shadow_ty      = nullptr;
    llvm::GlobalVariable* shadow_gv      = nullptr;
    llvm::GlobalVariable* shadow_base_gv = nullptr;
    uint32_t vif_head_base = 0;
    // -1 when none.
    int32_t first_vcd = -1;
    // no_cards when the scope holds no class handle.
    static constexpr uint32_t no_cards    = ~0u;
    uint32_t                  cards_field = no_cards;
    // no_flags when no signal holds a container of handles.
    static constexpr uint32_t no_flags    = ~0u;
    uint32_t                  flags_field = no_flags;

    // Per-instance record `@clotho.inst.<hier>.ctx` (fields 0=vcd, 1=shadow, 2=state,
    // followed by ctx_*_base sections).
    llvm::StructType*     ctx_ty         = nullptr;
    llvm::GlobalVariable* ctx_gv         = nullptr;
    uint32_t              ctx_blk_base   = 0;
    uint32_t              ctx_wake_base  = 0;
    uint32_t              ctx_port_base  = 0;
    uint32_t n_blk  = 0;
    uint32_t n_port = 0;
    // Three ptr fields per binding: storage, owner record, port (null for no instance).
    uint32_t ctx_bind_base = 0;
    uint32_t                                         ctx_fbind_base = 0;
    uint32_t                                         n_fbind        = 0;
    std::vector<uint8_t> fbind_used; // empty when none is
    uint32_t ctx_name_base = 0;
    // LRM 16.4.2.
    uint32_t ctx_defer_base = 0;
    uint32_t n_defer        = 0;
    uint32_t ctx_proc_base = 0;
    uint32_t n_proc        = 0;
    // LRM 24.3.
    uint32_t ctx_prog_base = 0;
    uint32_t n_prog        = 0;
    uint32_t              ctx_dis_base = 0;
    uint32_t              ctx_cov_base = 0;
    uint32_t              ctx_subblk_base = 0;
    uint32_t              ctx_expect_base = 0;
    // LRM 35.5.3.
    uint32_t                ctx_dpi_base = 0;
    uint32_t n_bind        = 0;
    std::vector<uint8_t> bind_used; // empty when none is
};

} // namespace clotho::ir::backend
