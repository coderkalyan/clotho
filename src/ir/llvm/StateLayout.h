// Where every signal, port and instance lives in the design state.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <llvm/IR/DerivedTypes.h>

#include "ir/Ir.h"
#include "ir/Module.h"
#include "ir/llvm/LValue.h"

namespace clotho::ir::backend {

// A scalar / string leaf of an aggregate signal reachable by a STATIC path
// (struct fields only, never an array index), so its location is a compile-time
// constant GEP. Used for nonblocking staging: the block-commit path can shadow
// and commit these leaves because their addresses are known. A leaf under an
// array dimension is not static (its element index is runtime) and takes the
// deferred path instead, so it is not listed here.
struct AggLeaf {
    // Constant GEP field indices from the aggregate storage root to this leaf
    // slot (each a struct field index; no array indices by construction).
    std::vector<uint32_t> path;
    llvm::StructType*     slot_ty    = nullptr;
    uint32_t              width      = 0;
    bool                  four_state = false;
    bool                  has_z      = false;
    bool                  is_string  = false;
    // Shadow-struct field indices for nonblocking staging (mm plane, and z plane
    // when has_z), assigned in build_state_layout when the aggregate is an NBA
    // target. Unused otherwise.
    uint32_t sh_mm_field = 0;
    uint32_t sh_z_field  = 0;
};

// Per-signal placement in the state struct plus its cached layout facts. A
// signal owns one `{ i(2W) must|may, iW z }` slot struct (an unpacked array an
// `[elem_count x slot]` of leaf slots), reached from the root state pointer by
// the constant GEP field indices in `path`.
struct SignalSlot {
    // The leaf slot type `{ i(2W), iW }` (of the element, for a memory).
    llvm::StructType* slot_ty = nullptr;
    // The signal's whole storage: slot_ty, or `[elem_count x slot_ty]`.
    llvm::Type* storage_ty = nullptr;
    // GEP field indices from the root state struct to this signal's storage.
    std::vector<uint32_t> path;
    uint32_t width      = 0;
    // The domain of the signal's type: a 2-state slot is the native `{ iW }`, a
    // 4-state one packs must|may into `i(2W)`, with a z word unless proven never-z.
    bool     four_state = false;
    // Whether the slot stores a z word: a 4-state signal that may carry z
    // (compute_may_z), is passed by pointer (ptr_arg) or is reached through a
    // virtual interface. A never-z 4-state slot is just `{ i(2W) }`; a 2-state
    // slot never has one.
    bool has_z = true;
    // Powers up as z rather than x: an undriven 4-state net (LRM 6.6). Implies
    // has_z (undriven nets are a may-z seed).
    bool init_z = false;
    // Per-bit power-on z mask for a PARTIALLY-driven 4-state net: bit set
    // == undriven == powers on z (its driven bits keep the x default, overwritten
    // by their self-start driver at t0). Empty unless the net is partially driven
    // (compute_partial_undriven); the z-plane initializer uses it in place of the
    // whole-signal init_z / zero. Implies has_z. For an unpacked array the mask
    // spans every leaf, bit `leaf ordinal * width + bit` (emit_array_init).
    std::vector<uint64_t> undriven_mask;
    // Leaf element is real / shortreal: the slot stores the IEEE-754 bit
    // pattern in a 2-state word (has_z is false, four_state is false).
    bool is_real = false;
    // Unpacked array (memory): `width` is the leaf element width; `elem_count`
    // the total leaf-element count (product of all dimensions).
    bool     is_array   = false;
    uint32_t elem_count = 0;
    // Nonblocking-assignment staging. Set only for signals that are NBA targets.
    // A target gets shadow `i(2W)` / `iW` fields mirroring its live slot in the
    // root's shadow struct; a target with any dynamic (runtime-indexed) select site
    // also gets an iW dirty mask field. The sh_* members are field indices into the
    // shadow struct.
    bool     nba           = false;
    bool     nba_partial   = false;
    // Any bit/part-select NBA site with a runtime index/offset (BitSelect /
    // DynPartSelect). Such a signal carries a runtime dirty-mask shadow field
    // (sh_mask_field); a static-only partial target instead gets a compile-time
    // constant mask baked into its per-block commit code, no field.
    bool     nba_dyn       = false;
    // Scalar (non-array) NBA target committed per straight-line block (whole and
    // partial alike). False only for array-element targets, which use the runtime
    // deferred queue.
    bool     nba_block     = false;
    // Array-element NBA target with any within-element bit/part-select site: its
    // deferred records carry a per-write mask (whole-element sites store all-ones).
    // A memory written only whole-element (mem[i] <= x) needs no mask.
    bool     arr_masked    = false;
    // Nonblocking intra-assignment target (`x <= #d y` / `x <= @e y`) with any
    // site that writes less than the whole destination: its deferred records
    // carry a per-write mask and the commit does a read-modify-write. Set by
    // classify_intra_target, which applies the masking rule of the shape's
    // plain-NBA sibling (nba_partial for a scalar, arr_masked / agg_masked for an
    // array element or aggregate leaf).
    bool     intra_masked  = false;
    // Nonblocking intra-assignment target whose destination is NOT a link-time
    // constant address: a member written through a virtual interface handle, where
    // the handle picks the instance. Its deferred records carry the resolved
    // destination pointer (and the instance context for the wake) the way an array
    // element's do, and emit_intra_commit loads them per record instead of hoisting
    // storage_ptr. Set by classify_intra_target from vif_rec, the same fact that
    // routes the member's PLAIN NBA to the pointer-carrying array queue.
    //
    // LRM 10.4.2 is what makes this the semantics and not an optimization: "If
    // variable_lvalue requires an evaluation, such as an index expression, class
    // handle, or virtual interface reference, it shall be evaluated at the same
    // time as the expression on the right-hand side." Capturing the resolved
    // destination at arm time IS that rule.
    bool     intra_ptr     = false;
    // Longest `<= @(a or b)` trigger list over the sites targeting this signal.
    // 0 or 1 means every site names one trigger, and the record carries no trigger
    // array at all -- byte-identical codegen to before multi-trigger support. Above
    // that, each record holds the dense ids IT registered on, so the first trigger
    // to mature it can take it off the others (rt_intra_event_register_group).
    uint32_t intra_trigs   = 0;
    uint32_t sh_mm_field   = 0;
    uint32_t sh_z_field    = 0;
    uint32_t sh_mask_field = 0;
    // The signal's fields of the block shadow are contiguous in its instance's
    // shadow struct: `sh_count` of them from `sh_first` (a scalar's mm plane, then
    // its z plane and its dirty mask as it has them; an aggregate target's leaves'
    // planes in order). 0 for a signal that stages nothing there.
    uint32_t sh_first = 0;
    uint32_t sh_count = 0;
    // A string (or array-of-string) signal: the slot is an opaque rt_string
    // handle (`clotho.string`), has_z is false, and `nba` is never set (the
    // frontend rejects nonblocking assignment to strings).
    bool is_string = false;
    // An aggregate signal (its type contains an unpacked struct at some nesting
    // depth): `storage_ty` is the recursive mirror built by agg_storage_ty
    // (nested StructType / ArrayType / leaf slots), addressed by a GEP path
    // (LValue::agg_path) that a MemberSelect / ElemSelect chain composes. `slot_ty`
    // is null and `width` unused (an aggregate has no flat value); whole-object
    // ops decompose in the frontend. `static_leaves` lists the scalar/string
    // leaves reachable by a struct-field-only (static) path, used for nonblocking
    // staging (a leaf under an array is runtime and takes the deferred path).
    bool                  is_agg = false;
    std::vector<AggLeaf>  static_leaves;
    // The signal's interned IR type (aggregate recursion needs it: emit_agg_init,
    // the deferred-runtime-index guard). Set for every slot.
    Ref ir_type = Ref::Invalid;
    // An aggregate nonblocking target: static leaves are committed from an
    // aggregate shadow (each static leaf owns a shadow slot); the block-commit
    // BlockSig `mask` is reinterpreted as a static-leaf-set (bit k = leaf k
    // written). Set by nba_classify; implies `nba` and `nba_block`.
    bool nba_agg = false;
    // Any deferred aggregate NBA site is a partial (bit/part-select) leaf write:
    // its records carry a per-plane mask and the commit does a byte-wise masked
    // read-modify-write instead of a memcpy (mirrors `arr_masked`). Whole-leaf
    // writes to a masked aggregate use an all-ones mask.
    bool agg_masked = false;
    // A dynamic-array signal: the slot is an opaque rt_dynarr handle
    // (`clotho.dynarr`), has_z is false. Elements live in its heap buffer,
    // reached by the ElemSelect dynarr path; the handle powers on { null, 0 }
    // (an empty array) and is freed at teardown.
    bool is_dynarr = false;
    // A queue signal: the slot is an opaque rt_queue ring handle
    // (`clotho.queue`), has_z is false. Elements live in its heap ring buffer,
    // reached by the ElemSelect queue path; the handle powers on
    // { null, 0, 0, 0 } (an empty queue) and is freed at teardown.
    bool is_queue = false;
    // An associative-array signal: the slot is an opaque rt_assoc handle
    // (`clotho.assoc`), has_z is false. Entries live in its heap map, reached by
    // the AssocSelect path; the handle powers on { null } (an empty map) and is
    // freed at teardown.
    bool is_assoc = false;
    // Index of the instance-scope anchor this signal is addressed through
    // (Anchor / storage_ptr); no_anchor for an unscoped root-level signal,
    // which is addressed directly off @clotho.state.
    static constexpr uint32_t no_anchor = ~0u;
    uint32_t anchor = no_anchor;
    // Index of this signal's first container flag byte among its region's (Gc.h, rt_gc_roots),
    // one byte for each RT_GC_CFLAG_BYTES of its storage; no_flags unless it holds a container
    // that can reach a class handle.
    static constexpr uint32_t no_flags   = ~0u;
    uint32_t                  cflag_base = no_flags;
    // A nonblocking target some virtual interface writes (LRM 25.9). Its writes
    // defer a record carrying the destination pointer AND the instance context,
    // instead of the per-signal block shadow: a handle supplies only a
    // representative of the member, so two handles naming twin instances would
    // stage into one shadow and commit into one instance. Every writer of such a
    // member takes the record path, or the two would commit out of execution
    // order (LRM 10.4.2) -- block commits run before records.
    bool vif_rec = false;
};

// The design-wide id spaces a signal can have an id in, each dense over the
// design: a runtime NBA buffer (arrays, aggregates, containers, strings), the
// intra-assignment record pools, and the `<= @e` triggers of each edge. A
// signal's ids sit in its instance's record, so the code that uses one names
// no number.
enum class IdFamily : uint32_t { Arr, Agg, Handle, Str, Intra, TrigPos, TrigNeg, TrigAny };
inline constexpr uint32_t kIdFamilies = 8;
inline constexpr uint32_t no_id       = ~0u;

// A signal's port: everything the code that WRITES the signal needs of the
// signal's instance, kept in a struct of the signal's own, whose elements are a
// function of the signal's facts alone (which wake buckets it has, which ids,
// whether it is dumped, how many shadow fields): the signal's wake buckets (the
// base of each static and dynamic one, a static one's subscriber count and
// trigger bits, a dynamic one's length cell and capacity), its ids in the
// design-wide id spaces, its dump-var index, the address of each of its shadow
// fields and of the heads of its virtual-interface waiter lists. The instance's
// record holds one port per signal that has any
// of these, and a binding of another unit's signal holds that port's address, so
// code that writes a signal of another instance reads its port and names
// nothing of the owner's record layout: what the owner's unit gains elsewhere
// (a process, an event, a covergroup, another signal) moves the port inside the
// record and no one else's code.
inline constexpr uint32_t no_port_elem = ~0u;
struct PortLayout {
    static constexpr std::array<uint32_t, kIdFamilies> none_ids = { no_port_elem, no_port_elem, no_port_elem, no_port_elem,
                                                                    no_port_elem, no_port_elem, no_port_elem, no_port_elem };
    // The struct, or null when nothing of the signal is reached from outside.
    llvm::StructType* ty = nullptr;
    // Element of each id family's i32.
    std::array<uint32_t, kIdFamilies> id = none_ids;
    // Element of the absolute dump-var index (i32) of a dumped signal.
    uint32_t vcd = no_port_elem;
    // Element of the first of `n_shadow` shadow slot addresses (ptr), one per
    // field of the signal's shadow group (SignalSlot::sh_first + k).
    uint32_t shadow   = no_port_elem;
    uint32_t n_shadow = 0;
    // Per edge (Edge::Any, Positive, Negative): the element (ptr) holding the
    // address of the static waiter list in clotho.wait.static (of the empty list
    // at its start when this instance has none); a dynamic bucket's base and
    // length cell (ptr) and capacity (i32). no_port_elem for a bucket it lacks.
    std::array<uint32_t, 3> sta = { no_port_elem, no_port_elem, no_port_elem };
    struct Dynamic {
        uint32_t base = no_port_elem;
        uint32_t len  = no_port_elem;
        uint32_t cap  = no_port_elem;
    };
    std::array<Dynamic, 3> dyn;
    // Per edge, the element holding the address of the waiter-list head that
    // `@(edge vif.sig)` waiters through a virtual interface park on.
    std::array<uint32_t, 3> vif = { no_port_elem, no_port_elem, no_port_elem };
    // A canonical port's (bound storage, build_ports) wake mask (i32): what this
    // instance has there, so a writer calls bound_store_fn only for a change
    // something can see. Bit e: the static bucket of Edge e has subscribers;
    // 3 + e: the dynamic bucket exists; 6 + e: a `<= @` trigger; 9: the signal is
    // dumped.
    uint32_t mask = no_port_elem;
    static constexpr uint32_t mask_sta  = 0;
    static constexpr uint32_t mask_dyn  = 3;
    static constexpr uint32_t mask_trig = 6;
    static constexpr uint32_t mask_vcd  = 9;
    // Of a canonical port, joined over the signals at its position in every
    // instance of the definition, and over every layout some binding ordinal of
    // a unit names in any of its instances, since that unit's shared code reaches
    // them all (build_ports, wake_mask): the mask bits some binding sets (`need`)
    // and the bits every binding sets (`all`). The wake code tests only bits in
    // `need`, and of `all` runs untested the Any bits, which every change
    // satisfies; a bit no binding sets can never pass its test. A joined summary
    // of the unit's context (docs/design/modular-compilation.md).
    // Without SimulationConfig::port_wake_needs every bit is needed and none is
    // assumed, which is the code the record's mask alone decides.
    uint32_t need = ~0u;
    uint32_t all  = 0;
};

// The force / procedural-assign state signals a StoreNbGated names (LRM 10.6):
// the NBA region drops the target's update while either is nonzero. `force` is
// no_hold for an ungated target, `assign` for a target no `assign` names.
struct NbaHold {
    static constexpr Signal no_hold = static_cast<Signal>(UINT32_MAX);
    Signal                  force   = no_hold;
    Signal                  assign  = no_hold;

    bool operator==(const NbaHold&) const = default;
};

// The fixed leading fields of an instance record (Anchor, "Instance context");
// every field after them is addressed through its Anchor::ctx_*_base.
inline constexpr uint32_t kCtxFirstVcd = 0;
inline constexpr uint32_t kCtxShadow   = 1;
inline constexpr uint32_t kCtxState    = 2;
inline constexpr uint32_t kCtxFixed    = 3;

// Where the parked handles of an `expect` queue start (Backend::expect_queue_ty).
inline constexpr uint64_t kExpectHandlesOffset = 8;

// The words that lead a static waiter list in clotho.wait.static (sta_word_ty): the
// entry count.
inline constexpr uint32_t kListHeader = 1;

// The wake-word bits a comb group gives its gated members (Backend::trig_bit_),
// bits 1..kTriggerBits: a static list entry carries them in its high half.
inline constexpr uint32_t kTriggerBits = 31;

// One instance-scope occurrence: the addressing anchor for every signal the
// scope declares. Each scope owns its own state global
// (@clotho.inst.<hier>.state, own signals only — children own theirs), so a
// signal access is `scope global + def-local offset`: a real symbol plus a
// def-content-derived addend, the relocation shape per-definition compilation
// units and object caching need. A definition's code never embeds
// whole-design layout. An instance's own single-scope groups address through
// its instance context, whatever the instance count of its unit, so a unit's
// code does not depend on how many times it is instantiated
// (docs/design/modular-compilation.md, "Code generation").
struct Anchor {
    // The scope's own state global (@clotho.inst.<hier>.state), created by
    // emit_state_global.
    llvm::GlobalVariable* state_gv = nullptr;
    // The scope's definition state struct (GEP source type for member access).
    llvm::StructType* ty = nullptr;
    // Hierarchical instance name (diagnostic / symbol naming).
    std::string name;
    // Lowest process index owned by this scope (~0 when it owns none).
    uint32_t first_proc = ~0u;
    // How many processes the scope owns; each has a wake slot in clotho.wake, at
    // wake_base plus its dense def-local ordinal.
    uint32_t n_owned = 0;
    // The index of the scope's first wake slot (build_sched_flags).
    uint32_t wake_base = 0;
    // This scope's NBA shadow: the per-def staging struct type (null when
    // the scope has no NBA shadow fields), its own global
    // (@clotho.inst.<hier>.shadow), and the opaque base-pointer global
    // (@clotho.inst.<hier>.shadow_base, lazy) every unshared shadow access
    // loads — one load, preserving the mis-speculation opacity (see
    // shadow_ptr) with a def-stable symbol.
    llvm::StructType*     shadow_ty      = nullptr;
    llvm::GlobalVariable* shadow_gv      = nullptr;
    llvm::GlobalVariable* shadow_base_gv = nullptr;
    // First state-struct field of the definition's virtual-interface waiter-list
    // heads (see scope_type); equal to the scope's own signal count.
    uint32_t vif_head_base = 0;
    // Lowest VCD dump-var index of the scope's own dumped signals (-1: none).
    // Touch sites address a dumped signal as vcd base + def-local offset.
    int32_t first_vcd = -1;
    // Field of the state struct that holds the card bytes of the region (Gc.h, rt_gc_roots), or
    // no_cards when the scope holds no class handle.
    static constexpr uint32_t no_cards    = ~0u;
    uint32_t                  cards_field = no_cards;
    // Field of the state struct that holds the container flag bytes of the region, after the
    // card bytes, or no_flags when no signal of the scope holds a container of handles.
    static constexpr uint32_t no_flags    = ~0u;
    uint32_t                  flags_field = no_flags;

    // Instance context: ONE per-instance record (@clotho.inst.<hier>.ctx)
    // holding every base a def-relative body needs, laid out per definition so
    // twin instances load identical field constants. It is the record a thunk
    // group's function takes as its first parameter. Filled by main at startup.
    // Layout:
    //   0             i32  first_vcd
    //   1             ptr  shadow sub-struct base (null when no NBA shadows)
    //   2             ptr  state base (the scope's storage)
    //   ctx_blk_base  i32  first NBA block id, one per process the instance
    //                      owns, at its def-local process ordinal: a group's
    //                      field is its front process's
    //                      (0 when the function registers none)
    //   ctx_wake_base i32  the index of the instance's first slot in clotho.wake
    //                      (Anchor::wake_base): an owned process's wake slot, and
    //                      its masks in clotho.wake.mask, are at that index plus
    //                      its def-local ordinal (a group's are its front process's)
    //   ctx_port_base PortLayout::ty  one port per signal of the definition that
    //                      has anything for a writer (see PortLayout), in the
    //                      definition's signal order and the same for every unit
    //                      of one state type (a virtual interface names a member by
    //                      its representative's field): static waiter lists, dynamic
    //                      bucket bases and counts, ids, dump-var index, shadow addresses
    //   ctx_bind_base ptr  three per binding (see n_bind): the address of an
    //                      imported signal's storage, the record of the instance
    //                      that owns it and the address of its port in that record
    //                      (null for a signal of no instance, or with no port)
    //   ctx_fbind_base ptr one per function binding (see n_fbind): the record
    //                      of the instance that owns an imported function
    //                      (null for a function of none)
    // A writer in the instance's own code finds a static waiter list through its
    // port, and a guarded group its masks through the wake base, so neither is
    // baked into unit code: the lists depend on who subscribes and the bits on the
    // design-global colours (compute_trigger_masks), which are other units'
    // business. A writer of another unit's signal reads the signal's port through
    // its binding, never at an offset of the owner's record.
    // ctx_ty is shared across instances of one unit; the global is
    // created lazily by the first def-relative use.
    llvm::StructType*     ctx_ty         = nullptr;
    llvm::GlobalVariable* ctx_gv         = nullptr;
    uint32_t              ctx_blk_base   = 0;
    uint32_t              ctx_wake_base  = 0;
    uint32_t              ctx_port_base  = 0;
    // Def-local count of owned processes (sizes the blk fields) and the number of
    // ports of the definition.
    uint32_t n_blk  = 0;
    uint32_t n_port = 0;
    // Bindings: one per extern signal declaration of the unit that names an
    // instance's storage (InstanceScope::externs), in the unit's order, three
    // record fields each at ctx_bind_base + 3 * ordinal -- the address of the
    // imported signal's storage, the record of the instance that owns it and the
    // address of the signal's port in that record (null for a signal of no
    // instance) -- so every instance of a unit has the same layout whatever its
    // imports resolve to. `externs` is the flat signal each is bound to in THIS
    // instance; bind_of is its inverse, which names a flat signal's binding while
    // the code of this instance is lowered.
    uint32_t ctx_bind_base = 0;
    // Function bindings: one per extern function declaration of the unit
    // (InstanceScope::fn_externs), in the unit's order, one record field each at
    // ctx_fbind_base + ordinal: the record of the instance that owns the
    // function, which a call passes as the callee's first argument, so a unit's
    // code names the function and never the instance it runs on. `fn_externs`
    // is the flat function each is bound to in THIS instance; fn_bind_of is its
    // inverse (the first declaration of a function stands for all that name it),
    // which names a function's binding while the code of this instance is
    // lowered.
    uint32_t                                         ctx_fbind_base = 0;
    uint32_t                                         n_fbind        = 0;
    std::vector<FunctionId>                          fn_externs;
    ankerl::unordered_dense::map<uint32_t, uint32_t> fn_bind_of;
    // The functions the instance defines, in the unit's order (InstanceScope::
    // fn_locals): a function's position is its ordinal in the unit.
    std::vector<FunctionId> fn_locals;
    // Which function bindings the lowered code of this instance reads (only
    // those are filled).
    std::vector<uint8_t> fbind_used;
    // The instance's hierarchical name (`%m`): one ptr field at ctx_name_base, the
    // address of the borrowed string handle of its path (Backend::inst_path_global),
    // filled at startup, so code of the unit reads its instance's name and bakes
    // none. It follows the bindings; later fields append after it.
    uint32_t ctx_name_base = 0;
    // Deferred-assertion generation counters (LRM 16.4.2): one i64 per owned
    // process at ctx_defer_base + its def-local ordinal (that of the front process
    // of a group), n_defer of them (n_blk when the design has a deferred
    // assertion, else 0). The counter is the field itself: a group bumps it at
    // each activation and tags its queued reports with it, so no counter is named
    // by unit code.
    uint32_t ctx_defer_base = 0;
    uint32_t n_defer        = 0;
    // Process identity: one i32 per owned process at ctx_proc_base + its def-local
    // ordinal, the process's design-wide index (n_proc of them: n_blk when the
    // design has control blocks or a per-process random stream, else 0). Code
    // that needs a thread's control block or seeds its random stream reads the
    // index here, so it names no process of the instance it was lowered for.
    uint32_t ctx_proc_base = 0;
    uint32_t n_proc        = 0;
    // The program instance (LRM 24.3) of the instance's program `initial`s: one i32
    // at ctx_prog_base, its index among the design's program instances, when the
    // design has a program `initial` (n_prog 1, else 0).
    uint32_t ctx_prog_base = 0;
    uint32_t n_prog        = 0;
    // The `disable` targets and covergroup types the instance declares (the unit's
    // own, in its order: InstanceScope::disable_locals / cover_locals) and their
    // flat ids, one i32 field each at ctx_dis_base / ctx_cov_base + ordinal, so code
    // of the unit names a target or type by position and the id is data.
    std::vector<uint32_t> disable_locals;
    std::vector<uint32_t> cover_locals;
    uint32_t              ctx_dis_base = 0;
    uint32_t              ctx_cov_base = 0;
    // The first NBA block id of each subroutine the instance defines, one i32 at
    // ctx_subblk_base + the subroutine's ordinal in its unit (fn_locals), like a
    // group's at its process ordinal (ctx_blk_base).
    uint32_t              ctx_subblk_base = 0;
    // The `expect`s the instance's unit declares (the flat monitors of its range
    // whose kind is Expect, in the unit's order) and the address of each one's
    // waiter queue, one ptr field at ctx_expect_base + ordinal, so the wait and
    // the wake of an `expect`, both code of the unit, name no monitor of the design.
    std::vector<uint32_t> expect_locals;
    uint32_t              ctx_expect_base = 0;
    // The `context` DPI imports the instance's unit declares (its functions that are
    // DPI imports with the context property, in the unit's order) and, one i32 field
    // each at ctx_dpi_base + ordinal, the DPI scope each runs in: the index main
    // registers the scope under, which a call of the import makes current (LRM
    // 35.5.3). Data of the record, so the code of a unit that calls one names no scope
    // and is the same for every instance.
    std::vector<FunctionId> dpi_ctx_locals;
    uint32_t                ctx_dpi_base = 0;
    uint32_t n_bind        = 0;
    std::vector<Signal> externs;
    ankerl::unordered_dense::map<uint32_t, uint32_t> bind_of;
    // Which bindings the lowered code of this instance reads (only those are
    // filled).
    std::vector<uint8_t> bind_used;
    // The Design unit the scope expands (InstanceScope::unit).
    uint32_t unit = InstanceScope::no_unit;
    // InstanceScope::unit_key: the name of the unit's module and of its code's
    // symbols. Empty for a scope built without a unit.
    std::string unit_key;
};

} // namespace clotho::ir::backend
