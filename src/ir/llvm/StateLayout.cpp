// Design state layout: scheduling flags, signal slots, scope and instance structs, context access.

#include "ir/llvm/Backend.h"

#include <numeric>
#include <set>

namespace clotho::ir::backend {

// Per-process wake word, one i64 per process. Bit 0 is the "scheduled"
// flag: non-zero while the process is already queued to run this instant,
// which is how a persistent (always-block) wait entry avoids being woken
// more than once per instant when several of its sensitivity signals change
// together. Bits 1..kTriggerBits are TRIGGER bits of a comb group's gated
// members (sched_state_.trig_bit): a static list entry ORs in the bits of the members that
// wait on its signal (trigger_mask), so the group's row runs a gated member only
// when one of its own signals fired. The seed's time-zero run sets every bit.
//
// The whole word is tested against zero, never against one, and cleared to
// zero to re-arm -- so the queued/not-queued discipline is unchanged by the
// trigger bits riding above it.
//
// Words live in one array, clotho.wake, of slots `{ word, handle, entry, record }`.
// An instance's processes take a contiguous run starting at its wake_base; the
// processes of no instance follow.
void Backend::build_sched_flags() {
    const auto procs = mod_.processes();
    sched_state_.proc_sched_anchor.assign(std::max<size_t>(procs.size(), 1), ~0u);
    sched_state_.proc_sched_ord.assign(std::max<size_t>(procs.size(), 1), 0);
    sched_state_.wake_slot.assign(std::max<size_t>(procs.size(), 1), 0);
    std::vector<uint32_t> owned(anchors_.size(), 0);
    uint32_t              n_root = 0;
    for (uint32_t k = 0; k < procs.size(); ++k) {
        if (const uint32_t aid = process_anchor(procs[k]); aid != SignalSlot::no_anchor) {
            sched_state_.proc_sched_anchor[k] = aid;
            sched_state_.proc_sched_ord[k]    = owned[aid]++;
        } else {
            sched_state_.proc_sched_ord[k] = n_root++;
        }
    }
    uint32_t next = 0;
    for (uint32_t a = 0; a < anchors_.size(); ++a) {
        anchors_[a].n_owned   = owned[a];
        anchors_[a].wake_base = next;
        next += owned[a];
    }
    const uint32_t root_base = next;
    for (uint32_t k = 0; k < procs.size(); ++k) {
        const uint32_t aid = sched_state_.proc_sched_anchor[k];
        sched_state_.wake_slot[k]      = (aid != SignalSlot::no_anchor ? anchors_[aid].wake_base : root_base) + sched_state_.proc_sched_ord[k];
    }
    sched_state_.n_wake = std::max<uint32_t>(root_base + n_root, 1);
    auto* const wake_arr = llvm::ArrayType::get(wake_ty(), sched_state_.n_wake);
    sched_state_.wake_gv = new llvm::GlobalVariable(env_->llmod, wake_arr, false, llvm::GlobalValue::InternalLinkage,
                                        llvm::ConstantAggregateZero::get(wake_arr), "clotho.wake");
}

uint32_t Backend::process_anchor(const Process& p) const {
    return p.scope != Process::no_scope && p.scope < anchor_of_scope_.size() ? anchor_of_scope_[p.scope]
                                                                              : SignalSlot::no_anchor;
}

llvm::IntegerType* Backend::sched_word_ty() {
    return llvm::Type::getInt64Ty(ctx_);
}

llvm::StructType* Backend::wake_ty() {
    auto* const ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(ctx_, { sched_word_ty(), ptr, ptr, ptr });
}

llvm::Value* Backend::wake_slot_value(uint32_t m) {
    const uint32_t aid = sched_state_.proc_sched_anchor[m];
    if (aid != SignalSlot::no_anchor && aid == own_anchor_) {
        Anchor&            a    = anchors_[aid];
        llvm::Value* const base = ctx_field(a, a.ctx_wake_base, b_.getInt32Ty());
        return b_.CreateAdd(base, b_.getInt32(sched_state_.proc_sched_ord[m]));
    }
    if (aid != SignalSlot::no_anchor) {
        taint("names the wake slot of a process of one instance");
    }
    return b_.getInt32(sched_state_.wake_slot[m]);
}

llvm::Constant* Backend::sched_wake_ptr(uint32_t k, uint32_t member) {
    if (sched_state_.proc_sched_anchor[k] != SignalSlot::no_anchor) {
        taint("names the wake slot of a process of one instance");
    }
    return llvm::ConstantExpr::getInBoundsGetElementPtr(
      sched_state_.wake_gv->getValueType(), sym(sched_state_.wake_gv),
      llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(sched_state_.wake_slot[k]), b_.getInt32(member) });
}

llvm::Constant* Backend::sched_flag_ptr(uint32_t k) {
    return sched_wake_ptr(k, 0);
}

// Memoized slot struct per (width, domain, has_z). The single-field form keeps
// the struct wrapper so GEP paths and array-of-slot addressing stay uniform.
llvm::StructType* Backend::slot_type(uint32_t width, bool four_state, bool has_z) {
    assert((four_state || !has_z) && "a 2-state slot has no z word");
    for (const auto& [w, four, z, ty] : slot_types_) {
        if (w == width && four == four_state && z == has_z) {
            return ty;
        }
    }
    const std::string name =
      std::string(four_state ? (has_z ? "logic." : "logic.nz.") : "bit.") + std::to_string(width);
    std::vector<llvm::Type*> fields{ int_ty(four_state ? 2 * width : width) };
    if (has_z) {
        fields.push_back(int_ty(width));
    }
    auto* ty = llvm::StructType::create(ctx_, fields, name);
    slot_types_.emplace_back(width, four_state, has_z, ty);
    return ty;
}

// The opaque rt_string handle slot type
// (`%clotho.string = { i64, [sizeof(rt_string) - 8 x i8] }`), memoized. A struct
// wrapper keeps GEP paths and array-of-slot addressing uniform with the plane
// slots.
//
// The leading i64 is what carries the runtime type's alignment: rt_string is
// `alignas(8)`, and a plain `{ [32 x i8] }` mirror is align 1, so a string leaf
// inside an aggregate landed at whatever offset the preceding field left it (an
// `int` puts it at +4) and every runtime access to it was misaligned -- UB that
// UBSan reports on a struct-with-string signal and on a container element alike.
// The trailing bytes stay a byte array, which holds the inline characters and the
// length byte.
llvm::StructType* Backend::str_slot_ty() {
    if (decls_.str_slot_ty == nullptr) {
        static_assert(sizeof(rt_string) > 8 && sizeof(rt_string) % 8 == 0);
        decls_.str_slot_ty = llvm::StructType::create(
          ctx_, { b_.getInt64Ty(), llvm::ArrayType::get(b_.getInt8Ty(), sizeof(rt_string) - 8) }, "clotho.string");
    }
    return decls_.str_slot_ty;
}

llvm::Constant* Backend::str_empty_const() {
    return llvm::ConstantAggregateZero::get(str_slot_ty());
}

// Zeros `slot` word by word. No alignment is claimed: a staged nonblocking record
// holds its handle unaligned.
void Backend::emit_str_init(llvm::Value* slot) {
    static_assert(sizeof(rt_string) % sizeof(uint64_t) == 0);
    auto* const i64 = b_.getInt64Ty();
    for (uint64_t word = 0; word < sizeof(rt_string) / sizeof(uint64_t); ++word) {
        b_.CreateAlignedStore(b_.getInt64(0), b_.CreateConstInBoundsGEP1_64(i64, slot, word), llvm::Align(1));
    }
}

uint32_t Backend::handle_epoch_field(Ref type) const {
    if (is_assoc_type(type)) {
        return 1; // { impl, epoch }
    }
    return is_queue_type(type) ? 4u  // { base, head, len, cap, epoch }
                               : 2u; // { data, len, epoch }
}

bool Backend::is_dynarr_type(Ref type) const {
    return types::is_dynarr(mod_.pool, type);
}

bool Backend::is_assoc_type(Ref type) const {
    return types::is_assoc(mod_.pool, type);
}

// Children are NOT nested as fields; each scope owns its own state global and
// recurses into its own anchor and struct. Struct types are deduplicated per
// module definition: instances of one unit share one identified type.
void Backend::scope_type(const InstanceScope& scope, std::vector<bool>& claimed, const std::string& hier) {
    const auto aid = static_cast<uint32_t>(anchors_.size());
    anchors_.push_back(Anchor{ .name = hier, .unit = scope.unit, .unit_key = scope.unit_key });
    if (scope.id >= anchor_of_scope_.size()) {
        anchor_of_scope_.resize(scope.id + 1, SignalSlot::no_anchor);
    }
    anchor_of_scope_[scope.id] = aid;
    for (const Signal e : scope.externs) {
        if (e == InstanceScope::no_extern) {
            continue;
        }
        Anchor& an = anchors_[aid];
        // Two declarations can name one signal in one instance (an inout port
        // and the contribution a child drives through it, when the child is the
        // net's only driver). A flat signal says nothing of which declaration the
        // code named, so the first stands for all of them: code is shared
        // between instances whose declarations alias alike (code_key).
        an.bind_of.try_emplace(static_cast<uint32_t>(e), static_cast<uint32_t>(an.externs.size()));
        an.externs.push_back(e);
    }
    {
        Anchor& an    = anchors_[aid];
        an.fn_locals  = scope.fn_locals;
        an.fn_externs = scope.fn_externs;
        an.disable_locals = scope.disable_locals;
        an.cover_locals   = scope.cover_locals;
        for (uint32_t m = scope.monitor_base; m < scope.monitor_base + scope.monitor_count; ++m) {
            if (mod_.monitors[m].kind == AssertionKind::Expect) {
                an.expect_locals.push_back(m);
            }
        }
        for (uint32_t k = 0; k < an.fn_externs.size(); ++k) {
            an.fn_bind_of.try_emplace(static_cast<uint32_t>(an.fn_externs[k]), k);
        }
        for (const FunctionId f : an.fn_locals) {
            const Function& fn = mod_.function(f);
            if (fn.is_dpi && fn.dpi_context) {
                an.dpi_ctx_locals.push_back(f);
            }
        }
    }
    const std::vector<Signal>& defined = scope.unit == InstanceScope::no_unit ? scope.signals : scope.locals;
    for (uint32_t k = 0; k < defined.size(); ++k) {
        const auto si = static_cast<uint32_t>(defined[k]);
        if (si >= slots_.size() || claimed[si]) {
            throw BackendError{ "malformed instance hierarchy: signal claimed twice" };
        }
        claimed[si] = true;
        slots_[si].anchor = aid;
    }
    for (const InstanceScope& child : scope.children) {
        scope_type(child, claimed, hier + "." + child.name);
    }
    build_scope_struct(scope, aid);
}

// State struct for one instance scope. Local nets (sched_state_.local_net) are excluded:
// their path is a def-local index past the struct's last field.
void Backend::build_scope_struct(const InstanceScope& scope, uint32_t aid) {
    const std::vector<Signal>& defined = scope.unit == InstanceScope::no_unit ? scope.signals : scope.locals;
    const auto dropped = [&](uint32_t si) { return si < sched_state_.local_net.size() && sched_state_.local_net[si] != 0; };
    std::vector<llvm::Type*>   fields;
    // Fields by ABI alignment, widest first, declaration order within a class,
    // so the struct carries no padding between slots. Every access goes through
    // the field path, so only the order moves; the order depends only on the
    // types, so twins of a unit agree.
    std::vector<uint32_t> order(defined.size());
    std::iota(order.begin(), order.end(), 0u);
    const llvm::DataLayout& dl = env_->llmod.getDataLayout();
    std::stable_sort(order.begin(), order.end(), [&](uint32_t x, uint32_t y) {
        return dl.getABITypeAlign(slots_[static_cast<uint32_t>(defined[x])].storage_ty) >
               dl.getABITypeAlign(slots_[static_cast<uint32_t>(defined[y])].storage_ty);
    });
    for (const uint32_t k : order) {
        const auto si = static_cast<uint32_t>(defined[k]);
        if (dropped(si)) {
            continue;
        }
        slots_[si].path = { static_cast<uint32_t>(fields.size()) };
        fields.push_back(slots_[si].storage_ty);
    }
    // Waiter-list heads for `@(edge vif.sig)` (LRM 25.9). One per (member, edge)
    // waited on, in the definition's own state struct, shaped like an event object.
    anchors_[aid].vif_head_base = static_cast<uint32_t>(fields.size());
    for (const Signal sig : defined) {
        const auto si = static_cast<uint32_t>(sig);
        for (uint32_t e = 0; e < 3; ++e) {
            if (vif_wait_[si][e]) {
                vif_head_ord_[si][e] = static_cast<uint32_t>(fields.size()) -
                                       anchors_[aid].vif_head_base;
                fields.push_back(event_obj_ty());
            }
        }
    }
    bool     any_handle = false;
    uint32_t nflags     = 0;
    for (const Signal sig : defined) {
        SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
        any_handle    = any_handle || queries_.reaches_class_handle(s.ir_type);
        nflags += assign_gc_flags(s, nflags);
    }
    const uint32_t cards_field = add_gc_cards(fields, any_handle);
    anchors_[aid].cards_field  = cards_field;
    anchors_[aid].flags_field  = add_gc_flags(fields, nflags);

    llvm::StructType* ty = nullptr;
    for (const auto& [def, flds, t] : def_types_) {
        if (def == scope.def_name && flds == fields) {
            ty = t;
            break;
        }
    }
    if (ty == nullptr) {
        ty = llvm::StructType::create(ctx_, fields, scope.def_name + ".state");
        def_types_.emplace_back(scope.def_name, fields, ty);
    }
    anchors_[aid].ty = ty;
    // Dropped signals, numbered past the last field in declaration order.
    uint32_t next = ty->getNumElements();
    for (const Signal sig : defined) {
        if (dropped(static_cast<uint32_t>(sig))) {
            slots_[static_cast<uint32_t>(sig)].path = { next++ };
        }
    }
}

void Backend::relayout_local_nets() {
    if (std::none_of(sched_state_.local_net.begin(), sched_state_.local_net.end(), [](uint8_t l) { return l != 0; })) {
        return;
    }
    // The first layout's types stay in the context, unused; they give up their
    // names so the new ones keep `<def>.state`.
    for (auto& [def, fields, ty] : def_types_) {
        ty->setName("");
    }
    def_types_.clear();
    std::vector<const InstanceScope*> work;
    for (const InstanceScope& top : mod_.tops()) {
        work.push_back(&top);
    }
    while (!work.empty()) {
        const InstanceScope* s = work.back();
        work.pop_back();
        if (s->id < anchor_of_scope_.size() && anchor_of_scope_[s->id] != SignalSlot::no_anchor) {
            build_scope_struct(*s, anchor_of_scope_[s->id]);
        }
        for (const InstanceScope& c : s->children) {
            work.push_back(&c);
        }
    }
}

bool Backend::slot_dropped(const SignalSlot& s) const {
    return s.anchor != SignalSlot::no_anchor && !s.path.empty() &&
           s.path.front() >= anchors_[s.anchor].ty->getNumElements();
}

// z storage is a may-property: the join is an OR, so an instance whose writers
// cannot produce z pays the z word its twin needs. A canonical shape (`ref` actual,
// virtual-interface member) is a must. Power-on values (init_z, undriven_mask)
// stay per instance: they are initializer data, not layout.
void Backend::join_twin_slots() {
    for (const std::vector<Signal>& set : facts_.unit_twins) {
        bool has_z = false;
        for (const Signal sig : set) {
            has_z = has_z || slots_[static_cast<uint32_t>(sig)].has_z;
        }
        for (const Signal sig : set) {
            SignalSlot& s = slots_[static_cast<uint32_t>(sig)];
            if (s.slot_ty == nullptr || s.is_string || s.is_agg || s.is_dynarr || s.is_queue || s.is_assoc) {
                continue;
            }
            s.has_z      = s.four_state && has_z;
            s.slot_ty    = slot_type(s.width, s.four_state, s.has_z);
            s.storage_ty = s.is_array ? static_cast<llvm::Type*>(llvm::ArrayType::get(s.slot_ty, s.elem_count))
                                      : s.slot_ty;
        }
    }
}

// Builds the design's state types: per-signal slot / storage types, one struct per
// module definition (own signals only), and the root `%clotho.state`. The NBA shadow
// is a separate global, not part of any definition struct: staging is a backend
// artifact, not part of a module's declared state.
void Backend::build_state_types() {
    const auto sigs = mod_.signals();
    slots_.resize(sigs.size());
    // Before classification: which members a handle nonblocking-writes decides
    // their staging path, and every writer of such a member must agree on it.
    collect_vif_nba();
    for (uint32_t i = 0; i < sigs.size(); ++i) {
        slots_[i].vif_rec = vif_nba_[i];
    }
    nba_classify();

    // A slot keeps its z word when the may-z analysis cannot prove it z-free
    // or a pointer ABI needs z storage behind it.
    const std::vector<bool> may_z =
      config_.z_elision ? facts_.may_z : std::vector<bool>(sigs.size(), true);
    const std::vector<bool>& ptr_arg = facts_.ptr_arg;
    // An undriven 4-state net powers up z (LRM 6.6); a partially-driven net uses this mask.
    const std::vector<bool>& undriven = facts_.undriven;
    collect_vif_waits();
    uniform_.assign(sigs.size(), 0);

    for (uint32_t i = 0; i < sigs.size(); ++i) {
        const Layout lay = mod_.pool.layout(sigs[i].type);
        const Type&  ty  = std::get<Type>(mod_.pool.get(sigs[i].type));

        SignalSlot& slot = slots_[i];
        slot.ir_type     = sigs[i].type;
        slot.width       = lay.width == 0 ? 1 : lay.width;
        slot.four_state  = lay.domain == Domain::Four;
        if (is_string_type(sigs[i].type)) {
            slot.is_string = true;
            slot.has_z     = false;
            slot.slot_ty   = str_slot_ty();
            if (ty.kind == Type::Kind::UnpackedArray) {
                slot.is_array   = true;
                slot.elem_count = array_leaf_count(sigs[i].type);
                slot.storage_ty = llvm::ArrayType::get(slot.slot_ty, slot.elem_count);
            } else {
                slot.storage_ty = slot.slot_ty;
            }
            continue;
        }
        // A `ref` actual of plain array type does NOT switch to aggregate storage: it
        // keeps flat storage because a flat `[N x slot]` over canonical element slots
        // is byte-identical to the canonical mirror, so both sides compute the same address.
        if (needs_agg_storage(sigs[i].type) ||
            (sigs[i].force_agg && is_agg_abi(sigs[i].type))) {
            slot.is_agg     = true;
            slot.has_z      = false;
            slot.storage_ty = agg_storage_ty(sigs[i].type);
            std::vector<uint32_t> path;
            collect_static_leaves(sigs[i].type, path, slot.static_leaves);
            continue;
        }
        if (ty.kind == Type::Kind::DynArray) {
            slot.is_dynarr  = true;
            slot.has_z      = false;
            slot.slot_ty    = dynarr_slot_ty();
            slot.storage_ty = slot.slot_ty;
            continue;
        }
        if (ty.kind == Type::Kind::Queue) {
            slot.is_queue   = true;
            slot.has_z      = false;
            slot.slot_ty    = queue_slot_ty();
            slot.storage_ty = slot.slot_ty;
            continue;
        }
        if (ty.kind == Type::Kind::Assoc) {
            slot.is_assoc   = true;
            slot.has_z      = false;
            slot.slot_ty    = assoc_slot_ty();
            slot.storage_ty = slot.slot_ty;
            continue;
        }
        slot.is_real     = mod_.pool.is_float(leaf_type(sigs[i].type));
        slot.init_z      = undriven[i] && sigs[i].is_net && slot.four_state;
        // A partially-driven net: its undriven bits power on z. Only set for a
        // 4-state net of packed elements (the analysis's candidate set matches);
        // an unpacked array's mask spans every element. Fully-undriven takes
        // init_z; fully-driven has no mask.
        const std::span<const uint64_t> pmask = facts_.undriven_mask(static_cast<Signal>(i));
        if (!slot.init_z && slot.four_state && !pmask.empty()) {
            slot.undriven_mask.assign(pmask.begin(), pmask.end());
        }
        // A 4-state signal keeps its z word unless the analysis proves it never-z
        // and none of: ptr_arg, vif_reachable, uniform_. Those take the canonical
        // type-derived shape (LRM 25.9) so both sides of an alias agree.
        uniform_[i] = i < mod_.port_bound.size() && mod_.port_bound[i] != 0 && !facts_.vif_reachable[i] &&
                      !sigs[i].is_event && ty.kind != Type::Kind::UnpackedArray;
        slot.has_z  = slot.four_state && (may_z[i] || slot.init_z || !slot.undriven_mask.empty() ||
                                          ptr_arg[i] || facts_.vif_reachable[i] || uniform_[i] != 0);
        slot.slot_ty = slot_type(slot.width, slot.four_state, slot.has_z);
        if (ty.kind == Type::Kind::UnpackedArray) {
            slot.is_array   = true;
            slot.elem_count = array_leaf_count(sigs[i].type);
            slot.storage_ty = llvm::ArrayType::get(slot.slot_ty, slot.elem_count);
        } else {
            slot.storage_ty = slot.slot_ty;
        }
    }
    join_twin_slots();

    std::vector<llvm::Type*> root_fields;
    std::vector<bool>        claimed(sigs.size(), false);
    for (const InstanceScope& top : mod_.tops()) {
        scope_type(top, claimed, top.name);
    }
    for (uint32_t i = 0; i < sigs.size(); ++i) {
        if (!claimed[i]) {
            slots_[i].path = { static_cast<uint32_t>(root_fields.size()) };
            root_fields.push_back(slots_[i].storage_ty);
        }
    }

    // Shadow staging fields for NBA targets. Per-scope fields go into per-definition
    // sub-structs so sh_* indices are def-local and twin instances stage through
    // identical constants.
    if (n_nba_ > 0) {
        const auto add_slot_fields = [&](SignalSlot& slot, std::vector<llvm::Type*>& sf) {
            // An aggregate target shadows each static leaf's mm (and z, for a
            // 4-state leaf) plane; the commit selects leaves by the block's
            // static-leaf-set mask. A runtime-path-only aggregate (deferred
            // records) needs no block shadow at all.
            if (slot.is_agg) {
                if (slot.nba_agg) {
                    for (AggLeaf& m : slot.static_leaves) {
                        m.sh_mm_field = static_cast<uint32_t>(sf.size());
                        sf.push_back(int_ty(m.four_state ? 2 * m.width : m.width));
                        if (m.has_z) {
                            m.sh_z_field = static_cast<uint32_t>(sf.size());
                            sf.push_back(int_ty(m.width));
                        }
                    }
                }
                return;
            }
            slot.sh_mm_field = static_cast<uint32_t>(sf.size());
            sf.push_back(int_ty(slot.four_state ? 2 * slot.width : slot.width));
            if (slot.has_z) {
                slot.sh_z_field = static_cast<uint32_t>(sf.size());
                sf.push_back(int_ty(slot.width));
            }
            // Only a dynamic-select target needs a runtime dirty-mask field; a
            // static-select target's mask is a compile-time immediate in its
            // block commit.
            if (slot.nba_dyn) {
                slot.sh_mask_field = static_cast<uint32_t>(sf.size());
                sf.push_back(int_ty(slot.width));
            }
        };
        // A signal's fields are contiguous: a writer of another unit finds each
        // one's address in the signal's port, by its place in the group.
        const auto add_fields = [&](SignalSlot& slot, std::vector<llvm::Type*>& sf) {
            slot.sh_first = static_cast<uint32_t>(sf.size());
            add_slot_fields(slot, sf);
            slot.sh_count = static_cast<uint32_t>(sf.size()) - slot.sh_first;
        };

        std::vector<llvm::Type*> sf;
        std::vector<std::tuple<llvm::StructType*, std::vector<llvm::Type*>, llvm::StructType*>>
          shadow_defs;
        for (uint32_t a = 0; a < anchors_.size(); ++a) {
            std::vector<llvm::Type*> af;
            for (uint32_t i = 0; i < sigs.size(); ++i) {
                if (slots_[i].anchor == a && slots_[i].nba) {
                    add_fields(slots_[i], af);
                }
            }
            if (af.empty()) {
                continue;
            }
            Anchor& an = anchors_[a];
            for (const auto& [ty, flds, st] : shadow_defs) {
                if (ty == an.ty && flds == af) {
                    an.shadow_ty = st;
                    break;
                }
            }
            if (an.shadow_ty == nullptr) {
                an.shadow_ty = llvm::StructType::create(ctx_, af, an.ty->getName().str() + ".shadow");
                shadow_defs.emplace_back(an.ty, std::move(af), an.shadow_ty);
            }
        }
        for (uint32_t i = 0; i < sigs.size(); ++i) {
            if (slots_[i].anchor == SignalSlot::no_anchor && slots_[i].nba) {
                add_fields(slots_[i], sf);
            }
        }
        if (!sf.empty()) {
            shadow_ty_ = llvm::StructType::create(ctx_, sf, "clotho.nba.shadow");
        }
    }

    {
        bool     any_handle = false;
        uint32_t nflags     = 0;
        for (uint32_t i = 0; i < sigs.size(); ++i) {
            if (claimed[i]) {
                continue;
            }
            any_handle = any_handle || queries_.reaches_class_handle(slots_[i].ir_type);
            nflags += assign_gc_flags(slots_[i], nflags);
        }
        root_cards_field_ = add_gc_cards(root_fields, any_handle);
        root_flags_field_ = add_gc_flags(root_fields, nflags);
    }
    state_ty_ = llvm::StructType::create(ctx_, root_fields, "clotho.state");
}

// A region that holds a class handle gets one byte of dirty flag for each
// RT_GC_CARD_BYTES of what precedes them, so the card of any place is at a
// constant offset from the region's base.
uint32_t Backend::add_gc_cards(std::vector<llvm::Type*>& fields, bool any_handle) {
    if (!any_handle) {
        return Anchor::no_cards;
    }
    assert(!fields.empty() && "a region that holds a handle has a field");
    const llvm::DataLayout& dl = root_env_->llmod.getDataLayout();
    const auto*             sl = dl.getStructLayout(llvm::StructType::get(ctx_, fields));
    const uint64_t          end =
      sl->getElementOffset(static_cast<unsigned>(fields.size() - 1)) + dl.getTypeAllocSize(fields.back());
    assert(end < UINT32_MAX / 2 && "a state region is smaller than 2 GiB");
    const uint64_t ncards = ((end - 1) >> RT_GC_CARD_SHIFT) + 1;
    fields.push_back(llvm::ArrayType::get(llvm::Type::getInt8Ty(ctx_), ncards));
    return static_cast<uint32_t>(fields.size() - 1);
}

uint32_t Backend::gc_cards_field(const SignalSlot& s) const {
    const uint32_t field = s.anchor == SignalSlot::no_anchor ? root_cards_field_ : anchors_[s.anchor].cards_field;
    assert(field != Anchor::no_cards && "a signal that holds a handle is in a region with card bytes");
    return field;
}

uint32_t Backend::gc_flags_field(const SignalSlot& s) const {
    const uint32_t field = s.anchor == SignalSlot::no_anchor ? root_flags_field_ : anchors_[s.anchor].flags_field;
    assert(field != Anchor::no_flags && s.cflag_base != SignalSlot::no_flags &&
           "a signal that holds a container of handles is in a region with flag bytes");
    return field;
}

// The container flag bytes follow the card bytes, so the two arrays are one run: the table
// says where the flags start by the cards' end (gc_roots_global asserts it).
uint32_t Backend::add_gc_flags(std::vector<llvm::Type*>& fields, uint32_t nflags) {
    if (nflags == 0) {
        return Anchor::no_flags;
    }
    assert(!fields.empty() && fields.back()->isArrayTy() && "the flag bytes follow the card bytes");
    fields.push_back(llvm::ArrayType::get(llvm::Type::getInt8Ty(ctx_), nflags));
    return static_cast<uint32_t>(fields.size() - 1);
}

uint32_t Backend::assign_gc_flags(SignalSlot& s, uint32_t first) {
    if (!holds_gc_container(s.ir_type)) {
        return 0;
    }
    const uint64_t bytes = root_env_->llmod.getDataLayout().getTypeAllocSize(s.storage_ty);
    s.cflag_base         = first;
    return static_cast<uint32_t>((bytes + RT_GC_CFLAG_BYTES - 1) >> RT_GC_CFLAG_SHIFT);
}

bool Backend::holds_gc_container(Ref type) {
    assert(type != Ref::Invalid && "a container search needs a real type");
    [[maybe_unused]] static constexpr uint32_t kWalkStepsMax = 1u << 20;
    std::vector<Ref>                           work{ type };
    [[maybe_unused]] uint32_t                  steps = 0;
    while (!work.empty()) {
        ++steps;
        assert(steps < kWalkStepsMax && "container search did not converge");
        const Ref r = work.back();
        work.pop_back();
        if (types::is_container(mod_.pool, r)) {
            if (queries_.reaches_class_handle(r)) {
                return true;
            }
            continue;
        }
        const Type& t = std::get<Type>(mod_.pool.get(r));
        if (t.kind == Type::Kind::UnpackedArray) {
            work.push_back(t.element);
        } else if (t.kind == Type::Kind::Struct && !t.is_packed) {
            for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
                work.push_back(fld.type);
            }
        }
    }
    return false;
}

const SignalSlot& Backend::slot_of(Signal s) const {
    return slots_[static_cast<uint32_t>(s)];
}

uint32_t Backend::binding_of(const SignalSlot& s) {
    if (own_anchor_ == SignalSlot::no_anchor || s.anchor == own_anchor_ || ctx_override_for(s)) {
        return no_bind;
    }
    if (&s < slots_.data() || &s >= slots_.data() + slots_.size()) {
        return no_bind;
    }
    Anchor&    a  = anchors_[own_anchor_];
    const auto it = a.bind_of.find(static_cast<uint32_t>(&s - slots_.data()));
    if (it == a.bind_of.end()) {
        return no_bind;
    }
    a.bind_used.resize(a.externs.size(), 0);
    a.bind_used[it->second] = 1;
    return it->second;
}

llvm::Value* Backend::own_field(uint32_t field, llvm::Type* ty) {
    Anchor& a = anchors_[own_anchor_];
    if (own_ctx_ != nullptr) {
        return b_.CreateLoad(ty, b_.CreateInBoundsGEP(a.ctx_ty, own_ctx_, { b_.getInt32(0), b_.getInt32(field) }));
    }
    auto* gep = llvm::ConstantExpr::getInBoundsGetElementPtr(
      a.ctx_ty, ensure_ctx(a), llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(field) });
    return b_.CreateLoad(ty, gep);
}

llvm::Constant* Backend::storage_address(const SignalSlot& s) {
    if (slot_dropped(s)) {
        throw BackendError{ "internal: address of a local net outside its comb group" };
    }
    std::vector<llvm::Constant*> idx{ b_.getInt32(0) };
    for (const uint32_t f : s.path) {
        idx.push_back(b_.getInt32(f));
    }
    if (s.anchor == SignalSlot::no_anchor) {
        return llvm::ConstantExpr::getInBoundsGetElementPtr(state_ty_, sym(state_global_), idx);
    }
    Anchor& a = anchors_[s.anchor];
    return llvm::ConstantExpr::getInBoundsGetElementPtr(a.ty, sym(a.state_gv), idx);
}

llvm::Constant* Backend::port_address(const SignalSlot& s) {
    assert(s.anchor != SignalSlot::no_anchor && port_of(s) != nullptr);
    const auto si = static_cast<size_t>(&s - slots_.data());
    Anchor&    a  = anchors_[s.anchor];
    return llvm::ConstantExpr::getInBoundsGetElementPtr(
      a.ctx_ty, ensure_ctx(a),
      llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(a.ctx_port_base + port_field_[si]) });
}

llvm::Value* Backend::bound_record(const SignalSlot& s) {
    const uint32_t k = binding_of(s);
    if (k == no_bind || s.anchor == SignalSlot::no_anchor) {
        return nullptr;
    }
    return own_field(anchors_[own_anchor_].ctx_bind_base + 3 * k + 1, llvm::PointerType::getUnqual(ctx_));
}

llvm::Value* Backend::bound_port(const SignalSlot& s) {
    if (s.anchor == SignalSlot::no_anchor || port_of(s) == nullptr) {
        return nullptr;
    }
    const uint32_t k = binding_of(s);
    if (k == no_bind) {
        return nullptr;
    }
    return own_field(anchors_[own_anchor_].ctx_bind_base + 3 * k + 2, llvm::PointerType::getUnqual(ctx_));
}

const PortLayout* Backend::port_of(const SignalSlot& s) const {
    const auto si = static_cast<size_t>(&s - slots_.data());
    if (si >= port_idx_.size() || port_idx_[si] == no_port) {
        return nullptr;
    }
    return &port_layouts_[port_idx_[si]];
}

bool Backend::uniform(Signal sig) const {
    const auto si = static_cast<uint32_t>(sig);
    return si < uniform_.size() && uniform_[si] != 0 && slots_[si].anchor != SignalSlot::no_anchor;
}

bool Backend::port_reachable(const SignalSlot& s) {
    return s.anchor != SignalSlot::no_anchor && port_of(s) != nullptr &&
           (def_relative_for(s) || binding_of(s) != no_bind);
}

llvm::Value* Backend::port_elem_ptr(const SignalSlot& s, uint32_t elem) {
    const PortLayout* pl = port_of(s);
    assert(pl != nullptr && elem != no_port_elem);
    llvm::Value* port = bound_port(s);
    if (port == nullptr) {
        const auto si = static_cast<size_t>(&s - slots_.data());
        Anchor&    a  = anchors_[s.anchor];
        port          = ctx_field_ptr(a, a.ctx_port_base + port_field_[si]);
    }
    return b_.CreateStructGEP(pl->ty, port, elem);
}

llvm::Value* Backend::storage_ptr(const SignalSlot& s) {
    // A local net of the group being lowered lives in the group's alloca.
    if (!local_alloca_.empty()) {
        if (const auto it = local_alloca_.find(static_cast<uint32_t>(&s - slots_.data())); it != local_alloca_.end()) {
            return it->second;
        }
    }
    if (slot_dropped(s)) {
        throw BackendError{ "internal: storage of a local net outside its comb group" };
    }
    // A record's state pointer and its bindings are filled at start-up and never
    // written again, so their loads are invariant: every access of a group body
    // shares one base, and a store to a signal forwards to its later loads.
    const auto mark = [&](llvm::Value* v, bool own) {
        auto* li = llvm::dyn_cast<llvm::LoadInst>(v);
        if (li == nullptr) {
            return v;
        }
        li->setMetadata(llvm::LLVMContext::MD_invariant_load, llvm::MDNode::get(ctx_, {}));
        li->setMetadata(ctx_.getMDKindID("clotho.base"),
                        llvm::MDNode::get(ctx_, llvm::MDString::get(ctx_, own ? "own" : "foreign")));
        return v;
    };
    if (const uint32_t k = binding_of(s); k != no_bind) {
        return mark(own_field(anchors_[own_anchor_].ctx_bind_base + 3 * k, llvm::PointerType::getUnqual(ctx_)), false);
    }
    std::vector<llvm::Value*> idx;
    idx.push_back(b_.getInt32(0));
    if (s.anchor == SignalSlot::no_anchor) {
        for (const uint32_t f : s.path) {
            idx.push_back(b_.getInt32(f));
        }
        return b_.CreateInBoundsGEP(state_ty_, sym(state_global_), idx);
    }
    Anchor&      a    = anchors_[s.anchor];
    const bool   own  = own_anchor_ != SignalSlot::no_anchor && &a == &anchors_[own_anchor_] && ctx_override_ == nullptr;
    llvm::Value* base = def_relative_for(s) ? mark(ctx_field(a, kCtxState, llvm::PointerType::getUnqual(ctx_)), own)
                                            : static_cast<llvm::Value*>(sym(a.state_gv));
    for (const uint32_t f : s.path) {
        idx.push_back(b_.getInt32(f));
    }
    return b_.CreateInBoundsGEP(a.ty, base, idx);
}

llvm::Value* Backend::vif_head_ptr(Signal sig, uint32_t edge) {
    const SignalSlot& s   = slot_of(sig);
    const auto        si  = static_cast<uint32_t>(sig);
    const uint32_t    ord = vif_head_ord_[si][edge];
    if (s.anchor == SignalSlot::no_anchor || ord == ~0u) {
        throw BackendError{ "internal: no virtual-interface waiter head for this member" };
    }
    Anchor&      a    = anchors_[s.anchor];
    if (llvm::Value* port = bound_port(s); port != nullptr && port_of(s)->vif[edge] != no_port_elem) {
        const PortLayout& pl = *port_of(s);
        return b_.CreateLoad(llvm::PointerType::getUnqual(ctx_), b_.CreateStructGEP(pl.ty, port, pl.vif[edge]));
    }
    llvm::Value* base = def_relative_for(s) ? ctx_field(a, kCtxState, llvm::PointerType::getUnqual(ctx_))
                                            : static_cast<llvm::Value*>(sym(a.state_gv));
    return b_.CreateInBoundsGEP(a.ty, base,
                                { b_.getInt32(0), b_.getInt32(a.vif_head_base + ord) });
}

// The shadow base is loaded from a global (not state+offset) to prevent Zen 4
// memory-renaming mis-speculation: the shadow mirrors live state at constant distance,
// so state-relative addressing would produce a colliding (base, displacement) form.
// Whether the code being emitted addresses `owner`'s structures def-relatively,
// through the instance record (own-instance groups and virtual-interface accesses).
bool Backend::def_relative_for(const SignalSlot& owner) const {
    // A virtual interface access is def-relative by construction: the instance
    // is not known until run time, so there is no absolute form to fold to.
    return ctx_override_for(owner) ||
           (own_anchor_ != SignalSlot::no_anchor && owner.anchor == own_anchor_);
}

// `owner` is the signal whose (def-local, for an anchored signal) shadow
// field is addressed. An instance's own code (def_relative_for) loads its
// record's shadow base (@clotho.inst.*.shadow); every other context
// folds the sub-struct index through the root base; unscoped signals keep
// the flat root field. Every path loads a base pointer, preserving the
// opacity requirement above.
llvm::Value* Backend::shadow_ptr(const SignalSlot& owner, uint32_t field) {
    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    if (owner.anchor != SignalSlot::no_anchor) {
        if (llvm::Value* port = bound_port(owner); port != nullptr) {
            const PortLayout& pl = *port_of(owner);
            assert(field >= owner.sh_first && field - owner.sh_first < pl.n_shadow);
            return b_.CreateLoad(ptr, b_.CreateStructGEP(pl.ty, port, pl.shadow + (field - owner.sh_first)));
        }
        // An NBA target's anchor always carries a shadow struct (the
        // fields were assigned per anchor in build_state_types).
        Anchor&      a    = anchors_[owner.anchor];
        llvm::Value* base = def_relative_for(owner) ? ctx_field(a, kCtxShadow, ptr) : b_.CreateLoad(ptr, anchor_shadow_base(a));
        return b_.CreateInBoundsGEP(a.shadow_ty, base, { b_.getInt32(0), b_.getInt32(field) });
    }
    llvm::Value* base = b_.CreateLoad(ptr, shadow_base_gv());
    return b_.CreateInBoundsGEP(shadow_ty_, base, { b_.getInt32(0), b_.getInt32(field) });
}

// Per-instance shadow base global. Same one-load opacity as shadow_base_gv.
llvm::GlobalVariable* Backend::anchor_shadow_base(Anchor& a) {
    if (a.shadow_base_gv == nullptr) {
        auto* ptr        = llvm::PointerType::getUnqual(ctx_);
        a.shadow_base_gv = new llvm::GlobalVariable(root_env_->llmod, ptr, false,
                                                    llvm::GlobalValue::InternalLinkage,
                                                    llvm::ConstantPointerNull::get(ptr),
                                                    "clotho.inst." + a.name + ".shadow_base");
    }
    return sym(a.shadow_base_gv);
}

void Backend::emit_state_global() {
    auto* state_gv = new llvm::GlobalVariable(env_->llmod, state_ty_, false,
                                              llvm::GlobalValue::InternalLinkage,
                                              root_state_initializer(), "clotho.state");
    state_gv->setAlignment(llvm::Align(64));
    state_global_ = state_gv;

    for (Anchor& a : anchors_) {
        a.state_gv = new llvm::GlobalVariable(env_->llmod, a.ty, false,
                                              llvm::GlobalValue::InternalLinkage,
                                              scope_state_initializer(a),
                                              "clotho.inst." + a.name + ".state");
    }

    for (Anchor& a : anchors_) {
        if (a.shadow_ty != nullptr) {
            a.shadow_gv = new llvm::GlobalVariable(env_->llmod, a.shadow_ty, false,
                                                   llvm::GlobalValue::InternalLinkage,
                                                   llvm::ConstantAggregateZero::get(a.shadow_ty),
                                                   "clotho.inst." + a.name + ".shadow");
        }
    }
    if (shadow_ty_ != nullptr) {
        shadow_global_ = new llvm::GlobalVariable(env_->llmod, shadow_ty_, false,
                                                  llvm::GlobalValue::InternalLinkage,
                                                  llvm::ConstantAggregateZero::get(shadow_ty_),
                                                  "clotho.nba.shadow");
    }

    const auto procs = mod_.processes();
    for (uint32_t k = 0; k < procs.size(); ++k) {
        const uint32_t sc = procs[k].scope;
        if (sc == Process::no_scope || sc >= anchor_of_scope_.size() ||
            anchor_of_scope_[sc] == SignalSlot::no_anchor) {
            continue;
        }
        uint32_t& first = anchors_[anchor_of_scope_[sc]].first_proc;
        first           = std::min(first, k);
    }
}

llvm::GlobalVariable* Backend::ensure_ctx(Anchor& a) {
    if (a.ctx_gv == nullptr) {
        a.ctx_gv = new llvm::GlobalVariable(root_env_->llmod, a.ctx_ty, false,
                                            llvm::GlobalValue::InternalLinkage,
                                            llvm::ConstantAggregateZero::get(a.ctx_ty),
                                            "clotho.inst." + a.name + ".ctx");
    }
    return sym(a.ctx_gv);
}

// Address of one instance-record field. `ctx_override_` redirects to an instance
// chosen at run time — a virtual interface access (LRM 25.9).
llvm::Value* Backend::ctx_field_ptr(Anchor& a, uint32_t field) {
    llvm::Value* rec = nullptr;
    if (ctx_override_ != nullptr && ctx_override_anchor_ != SignalSlot::no_anchor &&
        &a == &anchors_[ctx_override_anchor_]) {
        rec = ctx_override_;
    } else if (own_ctx_ != nullptr && &a == &anchors_[own_anchor_]) {
        rec = own_ctx_;
    }
    if (rec != nullptr) {
        return b_.CreateInBoundsGEP(a.ctx_ty, rec, { b_.getInt32(0), b_.getInt32(field) });
    }
    return llvm::ConstantExpr::getInBoundsGetElementPtr(
      a.ctx_ty, ensure_ctx(a), llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(field) });
}

llvm::Value* Backend::ctx_field(Anchor& a, uint32_t field, llvm::Type* ty) {
    return b_.CreateLoad(ty, ctx_field_ptr(a, field));
}

llvm::Value* Backend::record_ptr(const SignalSlot& s, llvm::Value* vif_ctx) {
    if (vif_ctx != nullptr) {
        return vif_ctx;
    }
    if (ctx_override_for(s)) {
        return ctx_override_;
    }
    if (own_ctx_ != nullptr && s.anchor == own_anchor_) {
        return own_ctx_;
    }
    if (llvm::Value* rec = bound_record(s); rec != nullptr) {
        return rec;
    }
    return ensure_ctx(anchors_[s.anchor]);
}

uint32_t Backend::lvalue_ctx_anchor(const LValueInfo& lv) const {
    return lv.vif_ctx != nullptr && lv.is_signal ? slot_of(lv.sig).anchor : SignalSlot::no_anchor;
}

bool Backend::ctx_override_for(const SignalSlot& owner) const {
    return ctx_override_ != nullptr && owner.anchor == ctx_override_anchor_;
}

void Backend::materialize_group_ctx() {
    if (sched_ptr_ != nullptr) {
        return;
    }
    Anchor&            a    = anchors_[own_anchor_];
    llvm::Value* const slot = b_.CreateAdd(ctx_field(a, a.ctx_wake_base, b_.getInt32Ty()), b_.getInt32(own_ordinal_));
    sched_ptr_ = b_.CreateInBoundsGEP(wake_ty(), sym(sched_state_.wake_gv), { slot, b_.getInt32(0) });
}

llvm::GlobalVariable* Backend::shadow_base_gv() {
    if (shadow_base_gv_ == nullptr) {
        auto* ptr       = llvm::PointerType::getUnqual(ctx_);
        shadow_base_gv_ = new llvm::GlobalVariable(root_env_->llmod, ptr, false, llvm::GlobalValue::InternalLinkage,
                                                   llvm::ConstantPointerNull::get(ptr), "clotho.nba.shadow_base");
    }
    return sym(shadow_base_gv_);
}

llvm::Value* Backend::lv_field_ptr(const LValue& lv, uint32_t field) {
    if (lv.is_agg) {
        // Struct fields and array indices are both GEP index operands.
        std::vector<llvm::Value*> idx;
        idx.reserve(lv.agg_path.size() + 2);
        idx.push_back(b_.getInt32(0));
        for (llvm::Value* step : lv.agg_path) {
            idx.push_back(step);
        }
        idx.push_back(b_.getInt32(field));
        return b_.CreateInBoundsGEP(lv.root_ty, lv.base, idx);
    }
    if (lv.array_ty != nullptr) {
        llvm::Value* idx = lv.elem_idx != nullptr ? lv.elem_idx : b_.getInt32(0);
        return b_.CreateInBoundsGEP(lv.array_ty, lv.base, { b_.getInt32(0), idx, b_.getInt32(field) });
    }
    return b_.CreateStructGEP(lv.slot_ty, lv.base, field);
}

llvm::Value* Backend::slot_ptr(const LValue& lv) {
    if (lv.is_agg) {
        return agg_slot_ptr(lv);
    }
    if (lv.array_ty != nullptr) {
        llvm::Value* idx = lv.elem_idx != nullptr ? lv.elem_idx : b_.getInt32(0);
        return b_.CreateInBoundsGEP(lv.array_ty, lv.base, { b_.getInt32(0), idx });
    }
    return lv.base;
}

// `sel` rooted at the slot `slot` itself: the path and the element index it carried
// were spent forming `slot`, so none is left to apply to it.
LValue Backend::slot_lvalue(const LValueInfo& sel, llvm::Value* slot) {
    LValue lv;
    static_cast<LValueInfo&>(lv) = sel;
    lv.base                      = slot;
    lv.array_ty                  = nullptr;
    lv.elem_idx                  = nullptr;
    lv.is_agg                    = false;
    lv.root_ty                   = nullptr;
    lv.agg_path.clear();
    return lv;
}

// An invalid place stands in for a scratch slot at the element default (LRM 7.4.5),
// so writes go nowhere and reads return the defined default.
LValue Backend::safe_lvalue(const Guarded& g) {
    if (g.valid() == nullptr) {
        return g.unguarded();
    }
    assert(!g.is_string && !g.is_handle && "a managed place has its own sink");
    const auto scratch = [&]() -> llvm::Value* {
        auto* slot = entry_alloca(g.slot_ty, "valid.scratch");
        b_.CreateStore(slot_default_const(g.slot_ty, g.store_width, g.four_state, g.has_z), slot);
        return slot;
    };
    return slot_lvalue(
      g, g.pointer_or(b_, [&](const LValue& lv) { return slot_ptr(lv); }, scratch));
}

// The power-on image of one leaf slot: what an out-of-range read of it must
// yield (LRM 7.4.5 / Table 7-1 -- x for a 4-state element, 0 for 2-state).
llvm::Constant* Backend::slot_default_const(llvm::StructType* slot_ty, uint32_t width, bool four_state,
                                            bool has_z) {
    std::vector<llvm::Constant*> fields{ four_state ? x_mm(width) : zero(width) };
    if (has_z) {
        fields.push_back(zero(width));
    }
    return llvm::ConstantStruct::get(slot_ty, fields);
}

// The aliased storage pointer, with relocation epochs for a heap-rooted place.
// A bit or part selection is rejected: not a valid `ref` actual.
RefActual Backend::ref_actual_arg(const Guarded& raw, Ref type) {
    // An associative-array element is a DEFERRED place, and a `ref` is its third
    // consumer alongside Load and Store: it needs the address itself. Resolve it
    // with put_ptr, because LRM 13.5.2 binds the formal to a VARIABLE — there is
    // no variable to alias until the entry exists, so forming the ref creates it,
    // exactly as a mutating method on `a[k]` does.
    const Guarded g = raw.is_assoc ? assoc_elem_lvalue(raw, /*for_write=*/true) : raw;
    RefActual     ra;
    for (llvm::Value* ep : g.epoch_chain) {
        ra.epochs.push_back(ep);
        ra.expects.push_back(b_.CreateLoad(b_.getInt64Ty(), ep, "ref.epoch.at.call"));
    }
    ra.slot = ref_actual_ptr(g, type);
    return ra;
}

llvm::Value* Backend::ref_queue_bound(const Guarded& actual, Index actual_ix) {
    if (actual.queue_bound != nullptr) {
        return actual.queue_bound;
    }
    const Inst::Payload& p = ir_->payload(actual_ix);
    std::optional<Ref>   declared;
    switch (ir_->tag(actual_ix)) {
        case Inst::Tag::Signal:
            declared = mod_.signal(p.signal).type;
            break;
        case Inst::Tag::IfaceSignal:
            declared = mod_.signal(ir_->extra_data<IfaceMember>(p.op_extra.extra).signal).type;
            break;
        case Inst::Tag::Local:
            declared = p.local.type;
            break;
        case Inst::Tag::ElemSelect:
            declared = std::get<Type>(mod_.pool.get(ir_->extra_data<ElemSelect>(p.op_extra.extra).array_type)).element;
            break;
        case Inst::Tag::MemberSelect: {
            const auto  ms = ir_->extra_data<MemberSelect>(p.op_extra.extra);
            const Type& st = std::get<Type>(mod_.pool.get(ms.struct_type));
            declared       = mod_.pool.struct_fields(st.fields_id)[ms.field_index].type;
            break;
        }
        default:
            break;
    }
    const uint64_t bound = declared && is_queue_type(*declared) ? std::get<Type>(mod_.pool.get(*declared)).left : 0;
    return b_.getInt64(bound);
}

llvm::Value* Backend::queue_bound_of(const LValueInfo& lv, uint64_t type_bound) {
    return lv.queue_bound != nullptr ? lv.queue_bound : b_.getInt64(type_bound);
}

llvm::Value* Backend::ref_witness_chain(const RefActual& ra) {
    auto* const ptr = llvm::PointerType::getUnqual(ctx_);
    if (ra.epochs.empty()) {
        return llvm::ConstantPointerNull::get(ptr);
    }
    auto* const pair  = ref_witness_ty();
    auto* const arr   = llvm::ArrayType::get(pair, ra.epochs.size() + 1);
    llvm::Value* chain = nullptr;
    if (in_coroutine_body()) {
        // Frame-resident, like the task-call record: a task's frame is what the
        // callee reads through while the caller is suspended inside the call.
        llvm::IRBuilder<> ab(coro_begin_->getParent(), std::next(coro_begin_->getIterator()));
        chain = ab.CreateAlloca(arr, nullptr, "ref.chain");
    } else {
        chain = entry_alloca(arr, "ref.chain");
    }
    for (size_t lvl = 0; lvl < ra.epochs.size(); ++lvl) {
        b_.CreateStore(ra.epochs[lvl], b_.CreateInBoundsGEP(arr, chain, { b_.getInt32(0), b_.getInt32(static_cast<uint32_t>(lvl)), b_.getInt32(0) }));
        b_.CreateStore(ra.expects[lvl], b_.CreateInBoundsGEP(arr, chain, { b_.getInt32(0), b_.getInt32(static_cast<uint32_t>(lvl)), b_.getInt32(1) }));
    }
    b_.CreateStore(llvm::ConstantPointerNull::get(ptr),
                   b_.CreateInBoundsGEP(arr, chain, { b_.getInt32(0), b_.getInt32(static_cast<uint32_t>(ra.epochs.size())), b_.getInt32(0) }));
    return chain;
}

// Storage pointer the `ref` formal aliases. An invalid element binds to a fresh
// scratch slot at the element default (LRM 7.4.5): the clause does not specify this
// case, and the alternative (aliasing real storage) is memory corruption.
llvm::Value* Backend::ref_actual_ptr(const Guarded& g, Ref type) {
    emit_bounds_reports(g, /*is_write=*/true);
    if (g.is_string || g.is_handle) {
        return g.is_string ? lv_string_ptr(g, StringUse::Place) : lv_handle_ptr(g, HandleUse::Place);
    }
    if (g.is_agg && !g.agg_leaf) {
        return agg_place_ptr(g, type);
    }
    if (!g.is_agg) {
        const bool whole = !g.masked() && is_zero_const(g.bit_off) && g.width == g.store_width;
        if (!whole) {
            throw BackendError{ "ref actual must be a whole variable, element or member" };
        }
    }
    // A plane slot: the whole variable, `&array[idx]`, or a leaf of an aggregate.
    const auto sink = [&]() -> llvm::Value* {
        auto* slot = entry_alloca(g.slot_ty, "ref.sink");
        b_.CreateStore(slot_default_const(g.slot_ty, g.store_width, g.four_state, g.has_z), slot);
        return slot;
    };
    return g.pointer_or(b_, [&](const LValue& lv) { return slot_ptr(lv); }, sink);
}

llvm::Value* Backend::lv_mm_ptr(const LValue& lv) {
    return lv_field_ptr(lv, 0);
}

llvm::Value* Backend::lv_z_ptr(const LValue& lv) {
    // A never-z slot has no field 1; any consumer must branch on has_z
    // before asking for the pointer.
    assert(lv.has_z);
    return lv_field_ptr(lv, 1);
}

void Backend::assign_id_fields() {
    const size_t n = mod_.signals().size();
    id_val_.assign(n, [] {
        std::array<uint32_t, kIdFamilies> a;
        a.fill(no_id);
        return a;
    }());
    id_has_.assign(n, {});
    const auto note = [&](const std::vector<Signal>& sigs, IdFamily f, uint32_t base) {
        for (uint32_t k = 0; k < sigs.size(); ++k) {
            id_val_[static_cast<uint32_t>(sigs[k])][static_cast<uint32_t>(f)] = base + k;
        }
    };
    const auto na = static_cast<uint32_t>(array_nba_sigs_.size());
    const auto ng = static_cast<uint32_t>(agg_nba_sigs_.size());
    const auto nh = static_cast<uint32_t>(handle_nba_sigs_.size());
    note(array_nba_sigs_, IdFamily::Arr, 0);
    note(agg_nba_sigs_, IdFamily::Agg, na);
    note(handle_nba_sigs_, IdFamily::Handle, na + ng);
    note(string_nba_sigs_, IdFamily::Str, na + ng + nh);
    note(intra_nba_sigs_, IdFamily::Intra, 0);
    for (uint32_t i = 0; i < n && i < trigger_id_.size(); ++i) {
        for (uint32_t e = 0; e < 3; ++e) {
            if (trigger_id_[i][e] >= 0) {
                id_val_[i][static_cast<uint32_t>(IdFamily::TrigPos) + e] = static_cast<uint32_t>(trigger_id_[i][e]);
            }
        }
    }
    // A member a handle writes (SignalSlot::vif_rec) is staged under the ids of the
    // representative the code names, and the code reads them through the record of
    // whichever instance of the definition the handle named, at the
    // representative's ordinals. So the representative's ids are in every twin's
    // record, in the same fields, whichever unit the twin is.
    {
        using Ids = std::array<uint32_t, kIdFamilies>;
        Ids blank;
        blank.fill(no_id);
        ankerl::unordered_dense::map<std::string, std::vector<Ids>> rep_ids;
        const auto collect = [&](auto&& self, const InstanceScope& sc) -> void {
            auto& w = rep_ids[sc.def_name];
            if (w.size() < sc.signals.size()) {
                w.resize(sc.signals.size(), blank);
            }
            for (uint32_t k = 0; k < sc.signals.size(); ++k) {
                const auto si = static_cast<uint32_t>(sc.signals[k]);
                for (uint32_t f = 0; slots_[si].vif_rec && f < kIdFamilies; ++f) {
                    if (id_val_[si][f] != no_id && w[k][f] == no_id) {
                        w[k][f] = id_val_[si][f];
                    }
                }
            }
            for (const InstanceScope& c : sc.children) {
                self(self, c);
            }
        };
        const auto spread = [&](auto&& self, const InstanceScope& sc) -> void {
            const auto& w = rep_ids[sc.def_name];
            for (uint32_t k = 0; k < sc.signals.size(); ++k) {
                const auto si = static_cast<uint32_t>(sc.signals[k]);
                for (uint32_t f = 0; slots_[si].vif_rec && f < kIdFamilies; ++f) {
                    if (id_val_[si][f] == no_id) {
                        id_val_[si][f] = w[k][f];
                    }
                }
            }
            for (const InstanceScope& c : sc.children) {
                self(self, c);
            }
        };
        for (const InstanceScope& top : mod_.tops()) {
            collect(collect, top);
        }
        for (const InstanceScope& top : mod_.tops()) {
            spread(spread, top);
        }
    }
    // The instances that share a state type (a definition) lay their ports out
    // alike: an id is there for a member if any of them has it. Code lowered
    // against one instance of a definition runs on another's record when a handle
    // names it (CtxOverride), and the units of two instances of a definition can
    // differ in which of their members have ids.
    using Presence = std::vector<std::array<bool, kIdFamilies>>;
    ankerl::unordered_dense::map<llvm::StructType*, Presence> present;
    for (uint32_t ai = 0; ai < anchors_.size(); ++ai) {
        Presence&   p    = present[anchors_[ai].ty];
        const auto& sigs = anchor_signals_[ai];
        if (p.size() < sigs.size()) {
            p.resize(sigs.size(), {});
        }
        for (uint32_t pos = 0; pos < sigs.size(); ++pos) {
            if (sigs[pos] == Signal{ ~0u }) {
                continue;
            }
            for (uint32_t f = 0; f < kIdFamilies; ++f) {
                p[pos][f] = p[pos][f] || id_val_[static_cast<uint32_t>(sigs[pos])][f] != no_id;
            }
        }
    }
    for (uint32_t ai = 0; ai < anchors_.size(); ++ai) {
        const Presence& p    = present.at(anchors_[ai].ty);
        const auto&     sigs = anchor_signals_[ai];
        for (uint32_t pos = 0; pos < sigs.size(); ++pos) {
            if (sigs[pos] != Signal{ ~0u }) {
                id_has_[static_cast<uint32_t>(sigs[pos])] = p[pos];
            }
        }
    }
}

void Backend::build_ports() {
    const size_t n = mod_.signals().size();
    port_layouts_.clear();
    ty_ports_.clear();
    port_idx_.assign(n, no_port);
    port_field_.assign(n, no_port);

    struct Facts {
        std::array<bool, 3>           sta{};
        std::array<bool, 3>           dyn{};
        std::array<bool, 3>           vif{};
        std::array<bool, kIdFamilies> id{};
        bool                          vcd      = false;
        bool                          canon    = false;
        uint32_t                      n_shadow = 0;
    };
    ankerl::unordered_dense::map<llvm::StructType*, std::vector<Facts>> joined;
    for (uint32_t ai = 0; ai < anchors_.size(); ++ai) {
        std::vector<Facts>& facts = joined[anchors_[ai].ty];
        const auto&         sigs  = anchor_signals_[ai];
        if (facts.size() < sigs.size()) {
            facts.resize(sigs.size());
        }
        for (uint32_t pos = 0; pos < sigs.size(); ++pos) {
            if (sigs[pos] == Signal{ ~0u }) {
                continue;
            }
            const auto si = static_cast<uint32_t>(sigs[pos]);
            Facts&     f  = facts[pos];
            for (uint32_t e = 0; e < 3; ++e) {
                f.sta[e] = f.sta[e] || sched_state_.sta_has[si][e];
                f.dyn[e] = f.dyn[e] || sched_state_.wait_dyn_gv[si][e] != nullptr;
                f.vif[e] = f.vif[e] || vif_wait_[si][e];
            }
            for (uint32_t k = 0; k < kIdFamilies; ++k) {
                f.id[k] = f.id[k] || id_has_[si][k];
            }
            f.vcd      = f.vcd || (design_uses_vcd_ && vcd_index_[si] >= 0);
            f.n_shadow = std::max(f.n_shadow, slots_[si].sh_count);
            if (uniform(sigs[pos])) {
                // The canonical port of bound storage: a wake mask, every bucket,
                // every id, the dump-var index whenever the design dumps, and a
                // shadow address for each field the slot can stage (mm, z, dirty
                // mask), so a child's code finds one layout whichever signal it is
                // bound to. What this instance lacks the record leaves null or no_id.
                f.canon = true;
                f.sta.fill(true);
                f.dyn.fill(true);
                f.id.fill(true);
                f.vcd      = f.vcd || design_uses_vcd_;
                f.n_shadow = std::max(f.n_shadow, slots_[si].four_state ? 3u : 2u);
            }
        }
    }

    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    auto* i32 = b_.getInt32Ty();
    // Port elements are a function of the facts alone.
    const auto lay_out = [&](const Facts& f) {
        PortLayout               pl;
        std::vector<llvm::Type*> el;
        const auto               add = [&](llvm::Type* t) {
            el.push_back(t);
            return static_cast<uint32_t>(el.size() - 1);
        };
        if (f.canon) {
            pl.mask = add(i32);
        }
        for (uint32_t e = 0; e < 3; ++e) {
            if (f.sta[e]) {
                pl.sta[e] = add(ptr);
            }
            if (f.dyn[e]) {
                pl.dyn[e] = { .base = add(ptr), .len = add(ptr), .cap = add(i32) };
            }
        }
        for (uint32_t k = 0; k < kIdFamilies; ++k) {
            if (f.id[k]) {
                pl.id[k] = add(i32);
            }
        }
        for (uint32_t e = 0; e < 3; ++e) {
            if (f.vif[e]) {
                pl.vif[e] = add(ptr);
            }
        }
        if (f.vcd) {
            pl.vcd = add(i32);
        }
        if (f.n_shadow != 0) {
            pl.shadow   = static_cast<uint32_t>(el.size());
            pl.n_shadow = f.n_shadow;
            for (uint32_t k = 0; k < f.n_shadow; ++k) {
                add(ptr);
            }
        }
        if (!el.empty()) {
            pl.ty = llvm::StructType::get(ctx_, el);
        }
        return pl;
    };

    ankerl::unordered_dense::map<llvm::StructType*, std::vector<std::pair<uint32_t, uint32_t>>> placed;
    for (const auto& [ty, facts] : joined) {
        auto& at = placed[ty];
        for (const Facts& f : facts) {
            PortLayout pl = lay_out(f);
            if (pl.ty == nullptr) {
                at.emplace_back(no_port, no_port);
                continue;
            }
            auto& types = ty_ports_[ty];
            at.emplace_back(static_cast<uint32_t>(port_layouts_.size()), static_cast<uint32_t>(types.size()));
            types.push_back(pl.ty);
            port_layouts_.push_back(std::move(pl));
        }
    }
    for (uint32_t ai = 0; ai < anchors_.size(); ++ai) {
        const auto& at   = placed.at(anchors_[ai].ty);
        const auto& sigs = anchor_signals_[ai];
        for (uint32_t pos = 0; pos < sigs.size(); ++pos) {
            if (sigs[pos] == Signal{ ~0u }) {
                continue;
            }
            const auto si  = static_cast<uint32_t>(sigs[pos]);
            port_idx_[si]   = at[pos].first;
            port_field_[si] = at[pos].second;
        }
    }

    // The wake bits each canonical port's code decides from (PortLayout::need,
    // all). Code that stores to a port is shared two ways: the instances of the
    // port's own unit share their code, and the instances of a unit that imports
    // the signal share theirs, reaching whatever signal binding k names in each
    // through the record (bound_port). The layout of a parent's signal is per
    // position in the parent, so two instances of one child can be bound to
    // signals of different layouts, and code lowered for the first must be right
    // for the second. So the bits are joined over every signal of the layout, and
    // then over every layout a binding ordinal of a unit names in any instance.
    if (!config_.port_wake_needs) {
        return;
    }
    std::vector<uint8_t> seen(port_layouts_.size(), 0);
    for (uint32_t si = 0; si < n; ++si) {
        if (port_idx_[si] == no_port || slots_[si].anchor == SignalSlot::no_anchor) {
            continue;
        }
        PortLayout& pl = port_layouts_[port_idx_[si]];
        if (pl.mask == no_port_elem) {
            continue;
        }
        const uint32_t mask = wake_mask(si, pl);
        if (seen[port_idx_[si]] == 0) {
            seen[port_idx_[si]] = 1;
            pl.need             = 0;
            pl.all              = ~0u;
        }
        pl.need |= mask;
        pl.all &= mask;
    }

    std::vector<uint32_t> root(port_layouts_.size());
    std::iota(root.begin(), root.end(), 0u);
    const auto find = [&](uint32_t p) {
        while (root[p] != p) {
            root[p] = root[root[p]];
            p       = root[p];
        }
        return p;
    };
    // Per unit, the layout its binding k names in the first instance seen.
    ankerl::unordered_dense::map<uint32_t, std::vector<uint32_t>> first;
    for (const Anchor& a : anchors_) {
        if (a.unit == InstanceScope::no_unit) {
            continue;
        }
        std::vector<uint32_t>& at = first[a.unit];
        if (at.size() < a.externs.size()) {
            at.resize(a.externs.size(), no_port);
        }
        for (uint32_t k = 0; k < a.externs.size(); ++k) {
            const auto si = static_cast<uint32_t>(a.externs[k]);
            if (slots_[si].anchor == SignalSlot::no_anchor || port_idx_[si] == no_port ||
                port_layouts_[port_idx_[si]].mask == no_port_elem) {
                continue;
            }
            if (at[k] == no_port) {
                at[k] = port_idx_[si];
            } else {
                root[find(port_idx_[si])] = find(at[k]);
            }
        }
    }
    std::vector<uint32_t> need(port_layouts_.size(), 0);
    std::vector<uint32_t> all(port_layouts_.size(), ~0u);
    for (uint32_t p = 0; p < port_layouts_.size(); ++p) {
        need[find(p)] |= port_layouts_[p].need;
        all[find(p)] &= port_layouts_[p].all;
    }
    for (uint32_t p = 0; p < port_layouts_.size(); ++p) {
        port_layouts_[p].need = need[find(p)];
        port_layouts_[p].all  = all[find(p)];
    }
}

uint32_t Backend::wake_mask(uint32_t si, const PortLayout& pl) const {
    uint32_t mask = 0;
    for (uint32_t e = 0; e < 3; ++e) {
        const uint32_t trig = static_cast<uint32_t>(IdFamily::TrigPos) + e;
        mask |= (sched_state_.sta_list[si][e] != 0 ? 1u : 0u) << (PortLayout::mask_sta + e);
        mask |= (sched_state_.wait_dyn_gv[si][e] != nullptr ? 1u : 0u) << (PortLayout::mask_dyn + e);
        mask |= (id_val_[si][trig] != no_id ? 1u : 0u) << (PortLayout::mask_trig + e);
    }
    mask |= (pl.vcd != no_port_elem && vcd_index_[si] >= 0 ? 1u : 0u) << PortLayout::mask_vcd;
    return mask;
}

// Runs after fusion grouping, trigger colouring, wait-queue sizing and
// build_sched_flags, before lowering. The block-id field of a group function
// is indexed by the def-local ordinal of its front process.
void Backend::build_instance_ctx_layout() {
    assign_id_fields();
    build_ports();
    disable_owner_.assign(mod_.disable_targets, { SignalSlot::no_anchor, 0 });
    cover_owner_.assign(mod_.cover_types.size(), { SignalSlot::no_anchor, 0 });
    dpi_ctx_owner_.assign(mod_.function_count(), { SignalSlot::no_anchor, 0 });
    expect_owner_.assign(mod_.monitors.size(), { SignalSlot::no_anchor, 0 });
    for (uint32_t ai = 0; ai < anchors_.size(); ++ai) {
        for (uint32_t k = 0; k < anchors_[ai].disable_locals.size(); ++k) {
            disable_owner_.at(anchors_[ai].disable_locals[k]) = { ai, k };
        }
        for (uint32_t k = 0; k < anchors_[ai].cover_locals.size(); ++k) {
            cover_owner_.at(anchors_[ai].cover_locals[k]) = { ai, k };
        }
        for (uint32_t k = 0; k < anchors_[ai].expect_locals.size(); ++k) {
            expect_owner_.at(anchors_[ai].expect_locals[k]) = { ai, k };
        }
        for (uint32_t k = 0; k < anchors_[ai].dpi_ctx_locals.size(); ++k) {
            dpi_ctx_owner_.at(static_cast<uint32_t>(anchors_[ai].dpi_ctx_locals[k])) = { ai, k };
        }
    }
    // Twin instances own the same number of processes; size blk fields by the
    // definition-wide maximum so layouts agree even if one of them degenerated
    // (they should be equal by construction).
    ankerl::unordered_dense::map<llvm::StructType*, uint32_t> def_blk;
    for (const Anchor& a : anchors_) {
        auto& n = def_blk[a.ty];
        n       = std::max(n, a.n_owned);
    }

    auto* ptr = llvm::PointerType::getUnqual(ctx_);
    any_defer_ = std::any_of(facts_.processes.begin(), facts_.processes.end(),
                             [](const auto& p) { return p.gen_counter; });
    const bool any_rng = std::any_of(rng_procs_.begin(), rng_procs_.end(), [](bool b) { return b; });
    auto* i32 = b_.getInt32Ty();
    // Per unit, not per state type: two units can lay their own signals out
    // alike (the same definition at different parameters) yet import different
    // things, and the record is as much a unit's as its code is.
    std::map<std::pair<llvm::StructType*, uint32_t>, llvm::StructType*> def_ctx;
    for (Anchor& a : anchors_) {
        a.n_blk          = def_blk[a.ty];
        a.n_bind         = static_cast<uint32_t>(a.externs.size());
        a.n_fbind        = static_cast<uint32_t>(a.fn_externs.size());
        a.n_defer        = any_defer_ ? a.n_blk : 0;
        a.n_proc         = design_uses_process_ || any_rng ? a.n_blk : 0;
        a.n_prog         = queries_.has_program_initial() ? 1 : 0;
        a.n_port         = static_cast<uint32_t>(ty_ports_[a.ty].size());
        a.ctx_blk_base   = kCtxFixed;
        a.ctx_wake_base  = a.ctx_blk_base + a.n_blk;
        // The wake base, then the ports: the fields that lead are the ones every
        // body reads, and the ports of a definition are the same for every unit of it.
        a.ctx_port_base   = a.ctx_wake_base + 1;
        a.ctx_bind_base   = a.ctx_port_base + a.n_port;
        a.ctx_fbind_base  = a.ctx_bind_base + 3 * a.n_bind;
        a.ctx_name_base   = a.ctx_fbind_base + a.n_fbind;
        a.ctx_defer_base  = a.ctx_name_base + 1;
        a.ctx_proc_base   = a.ctx_defer_base + a.n_defer;
        a.ctx_prog_base   = a.ctx_proc_base + a.n_proc;
        a.ctx_dis_base    = a.ctx_prog_base + a.n_prog;
        a.ctx_cov_base    = a.ctx_dis_base + static_cast<uint32_t>(a.disable_locals.size());
        a.ctx_subblk_base = a.ctx_cov_base + static_cast<uint32_t>(a.cover_locals.size());
        a.ctx_expect_base = a.ctx_subblk_base + static_cast<uint32_t>(a.fn_locals.size());
        a.ctx_dpi_base    = a.ctx_expect_base + static_cast<uint32_t>(a.expect_locals.size());
        const auto [it, fresh] = def_ctx.try_emplace({ a.ty, a.unit }, nullptr);
        if (fresh) {
            std::vector<llvm::Type*> f{ i32, ptr, ptr };
            static_assert(kCtxFixed == 3 && kCtxFirstVcd == 0 && kCtxShadow == 1 && kCtxState == 2,
                          "the record's leading fields are first_vcd, shadow, state");
            f.insert(f.end(), a.n_blk, i32);
            f.push_back(i32); // the index of the first wake slot (ctx_wake_base)
            f.insert(f.end(), ty_ports_[a.ty].begin(), ty_ports_[a.ty].end()); // the ports (ctx_port_base)
            f.insert(f.end(), 3 * a.n_bind, ptr);
            f.insert(f.end(), a.n_fbind, ptr);
            f.push_back(ptr); // the instance's name handle (ctx_name_base)
            f.insert(f.end(), a.n_defer, b_.getInt64Ty());
            f.insert(f.end(), a.n_proc, i32);
            f.insert(f.end(), a.n_prog, i32);
            f.insert(f.end(), a.disable_locals.size(), i32);
            f.insert(f.end(), a.cover_locals.size(), i32);
            f.insert(f.end(), a.fn_locals.size(), i32);
            f.insert(f.end(), a.expect_locals.size(), ptr);
            f.insert(f.end(), a.dpi_ctx_locals.size(), i32);
            it->second = llvm::StructType::create(
              ctx_, f, a.ty->getName().str() + ".ctx");
        }
        a.ctx_ty = it->second;
        assert(a.ctx_ty->getNumElements() ==
                 a.ctx_dpi_base + a.dpi_ctx_locals.size() &&
               "instances of one unit lay their records out alike");
    }
}

// Power-up: undriven 4-state nets come up Z (LRM 6.6), other 4-state signals X,
// 2-state 0. Arrays are filled at runtime: a large memory X-fill as a constant
// would bloat the JIT object's `.data`. Events are allocated here (LRM Table 6-7).
void Backend::init_state() {
    std::vector<llvm::Constant*> events;
    for (const SignalSlot& s : slots_) {
        if (mod_.signals()[static_cast<size_t>(&s - slots_.data())].const_data != Ref::Invalid) {
            // A materialized constant table is already its own state
            // initializer (slot_const); an X-fill would erase it.
            continue;
        }
        if (mod_.signals()[static_cast<size_t>(&s - slots_.data())].is_event) {
            events.push_back(llvm::ConstantExpr::getInBoundsGetElementPtr(
              s.slot_ty, storage_address(s), llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(0) }));
            continue;
        }
        if (s.is_agg) {
            std::vector<llvm::Value*> path;
            emit_agg_init(s.ir_type, storage_ptr(s), path, s.storage_ty);
            continue;
        }
        if (!s.is_array || s.is_string) {
            // An array of strings is all empty strings as zeroinitialized.
            continue;
        }
        emit_array_init(s);
    }
    auto* ptr = raw_ptr_ty();
    emit_rows(events, ptr, "clotho.init.events", [&](llvm::Value* row) {
        b_.CreateStore(b_.CreateCall(RUNTIME_FN(rt_event_new)), b_.CreateLoad(ptr, row));
    });
    // A design-wide change notifier is the object one of those events just got
    // (SignalInfo::shared_notify). Its handle is copied to clotho.chg_shared, where
    // the store of any unit finds it; the signal keeps the object alive.
    for (const SignalSlot& s : slots_) {
        const SignalInfo& info = mod_.signals()[static_cast<size_t>(&s - slots_.data())];
        if (info.shared_notify == kNoNotify) {
            continue;
        }
        assert(info.is_event && "a design-wide change notifier is an event");
        llvm::Value* handle = b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(s.slot_ty, storage_ptr(s), 0));
        b_.CreateStore(handle, chg_shared_slot(info.shared_notify));
    }
}

// Power-on initializer for one state global. Each field holds signal k's power-on
// constant; array leaves get zeroinitializer (filled at runtime by init_state).
llvm::Constant* Backend::state_init_fields(llvm::StructType* ty, const std::vector<const SignalSlot*>& by_field) {
    std::vector<llvm::Constant*> elems;
    elems.reserve(ty->getNumElements());
    for (uint32_t f = 0; f < ty->getNumElements(); ++f) {
        elems.push_back(by_field[f] != nullptr
                          ? slot_const(*by_field[f])
                          : llvm::Constant::getNullValue(ty->getElementType(f)));
    }
    return llvm::ConstantStruct::get(ty, elems);
}

llvm::Constant* Backend::root_state_initializer() {
    std::vector<const SignalSlot*> by_field(state_ty_->getNumElements(), nullptr);
    for (const SignalSlot& s : slots_) {
        if (s.anchor == SignalSlot::no_anchor && !s.path.empty()) {
            by_field[s.path.front()] = &s;
        }
    }
    return state_init_fields(state_ty_, by_field);
}

llvm::Constant* Backend::scope_state_initializer(const Anchor& a) {
    const auto aid = static_cast<uint32_t>(&a - anchors_.data());
    std::vector<const SignalSlot*> by_field(a.ty->getNumElements(), nullptr);
    for (const SignalSlot& s : slots_) {
        if (s.anchor == aid && !slot_dropped(s)) {
            by_field[s.path.front()] = &s;
        }
    }
    return state_init_fields(a.ty, by_field);
}

// Samples every scalar slot of instance state. Unpacked arrays, strings, aggregates,
// and local nets are excluded. State globals stay local to root; one exported array
// holds their addresses for the host.
void Backend::plan_stability() {
    if (config_.stability_report.empty()) {
        return;
    }
    const llvm::DataLayout&                                    dl = root_env_->llmod.getDataLayout();
    std::map<std::pair<std::string, uint32_t>, uint32_t>       key_of;
    std::map<llvm::GlobalVariable*, uint32_t>                  state_of;
    std::vector<llvm::Constant*>                               addresses;
    std::set<std::pair<const llvm::GlobalVariable*, uint32_t>> seen;
    for (size_t k = 0; k < slots_.size(); ++k) {
        const SignalSlot& s = slots_[k];
        if (s.slot_ty == nullptr || s.is_array || s.is_string || s.is_agg || slot_dropped(s)) {
            continue;
        }
        const bool            scoped = s.anchor != SignalSlot::no_anchor;
        llvm::GlobalVariable* gv     = scoped ? anchors_[s.anchor].state_gv : state_global_;
        llvm::Type*           ty     = scoped ? static_cast<llvm::Type*>(anchors_[s.anchor].ty) : state_ty_;
        if (gv == nullptr || ty == nullptr || s.path.empty()) {
            continue;
        }
        uint64_t offset = 0;
        for (const uint32_t f : s.path) {
            auto* const st = llvm::cast<llvm::StructType>(ty);
            offset += dl.getStructLayout(st)->getElementOffset(f);
            ty = st->getElementType(f);
        }
        if (!seen.emplace(gv, static_cast<uint32_t>(offset)).second) {
            continue;
        }
        const auto [sit, fresh_state] = state_of.try_emplace(gv, static_cast<uint32_t>(addresses.size()));
        if (fresh_state) {
            assert(gv->getParent() == &root_env_->llmod && "instance state is root's");
            addresses.push_back(gv);
            stability_.states.push_back(gv->getName().str());
        }
        const std::string unit  = scoped ? unit_symbol(anchors_[s.anchor]) : std::string(kRootSymbol);
        const auto        bytes = static_cast<uint32_t>(dl.getTypeStoreSize(ty));
        const auto [it, fresh]  = key_of.try_emplace(std::pair(unit, static_cast<uint32_t>(offset)),
                                                     static_cast<uint32_t>(stability_.keys.size()));
        if (fresh) {
            stability_.keys.push_back(stability::Key{ .unit   = unit,
                                                      .signal = mod_.signal(static_cast<Signal>(k)).name,
                                                      .offset = static_cast<uint32_t>(offset),
                                                      .bytes  = bytes });
        }
        stability_.rows.push_back(stability::Row{
          .state = sit->second, .offset = static_cast<uint32_t>(offset), .bytes = bytes, .key = it->second });
    }
    auto* const ty = llvm::ArrayType::get(llvm::PointerType::getUnqual(ctx_), addresses.size());
    new llvm::GlobalVariable(root_env_->llmod,
                             ty,
                             true,
                             llvm::GlobalValue::ExternalLinkage,
                             llvm::ConstantArray::get(ty, addresses),
                             stability::kStatesSymbol);
}

} // namespace clotho::ir::backend
