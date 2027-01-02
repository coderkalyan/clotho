// Design state layout: scheduling flags, signal slots, scope and instance structs, context access.

#include "ir/llvm/BodyEmitter.h"

#include <numeric>
#include <set>

namespace clotho::ir::backend {

uint32_t DesignEmitter::process_anchor(const Process& p) const {
    return tree_.of_scope(p.scope);
}

void StorageStruct::pad(uint64_t bytes, llvm::LLVMContext& ctx) {
    if (bytes != 0) {
        elements.push_back(llvm::ArrayType::get(llvm::Type::getInt8Ty(ctx), bytes));
    }
}

uint32_t StorageStruct::add(Extent extent, llvm::Type* type) {
    const uint64_t end = layout.end();
    const uint32_t f   = layout.add(extent);
    pad(layout.offset(f) - end, type->getContext());
    element_of.push_back(static_cast<uint32_t>(elements.size()));
    elements.push_back(type);
    return element_of.back();
}

llvm::StructType* Emitter::storage_struct(const FieldLayout& layout, llvm::ArrayRef<llvm::Type*> types,
                                          llvm::StringRef name) {
    assert(layout.size() == types.size() && "a type for each field");
    StorageStruct s;
    for (uint32_t f = 0; f < layout.size(); ++f) {
        s.add(layout.field(f), types[f]);
    }
    return storage_struct(std::move(s), name);
}

llvm::StructType* Emitter::storage_struct(StorageStruct s, llvm::StringRef name) {
    s.pad(s.layout.extent().bytes - s.layout.end(), ctx_);
    // LLVM still has a size for each element, and an alignment that a load or store of it
    // assumes. This is where they are held to the layout's.
    [[maybe_unused]] const llvm::DataLayout& dl = root_env_.llmod.getDataLayout();
    for (uint32_t f = 0; f < s.layout.size(); ++f) {
        [[maybe_unused]] llvm::Type* const type = s.elements[s.element_of[f]];
        assert(dl.getTypeAllocSize(type) == s.layout.field(f).bytes && "a field is as big as its type");
        assert(dl.getABITypeAlign(type).value() <= s.layout.field(f).align && "a field is aligned for its type");
    }
    auto* st   = llvm::StructType::create(ctx_, s.elements, name, /*isPacked=*/true);
    s.elements = {}; // the type has them now
    decls_.storage.try_emplace(st, std::move(s));
    return st;
}

const FieldLayout& Emitter::layout_of(const llvm::StructType* st) const {
    return decls_.storage.at(st).layout;
}

uint32_t Emitter::element_of(const llvm::StructType* st, uint32_t field) const {
    return decls_.storage.at(st).element_of[field];
}

llvm::Constant* Emitter::storage_const(llvm::StructType* st, llvm::ArrayRef<llvm::Constant*> fields) const {
    const StorageStruct& s = decls_.storage.at(st);
    assert(fields.size() == s.layout.size() && "a value for each field");
    std::vector<llvm::Constant*> elements(st->getNumElements());
    for (uint32_t f = 0; f < fields.size(); ++f) {
        elements[s.element_of[f]] = fields[f];
    }
    for (size_t e = 0; e < elements.size(); ++e) {
        if (elements[e] == nullptr) {
            elements[e] = llvm::Constant::getNullValue(st->getElementType(static_cast<unsigned>(e)));
        }
    }
    return llvm::ConstantStruct::get(st, elements);
}

const StorageStruct* Emitter::storage_in(llvm::Type* type) const {
    while (auto* array = llvm::dyn_cast<llvm::ArrayType>(type)) {
        type = array->getElementType();
    }
    auto*      st = llvm::dyn_cast<llvm::StructType>(type);
    const auto it = st != nullptr ? decls_.storage.find(st) : decls_.storage.end();
    return it != decls_.storage.end() ? &it->second : nullptr;
}

// At least a word, as LLVM aligns any struct that is a variable.
void Emitter::align_storage(llvm::AllocaInst* slot) const {
    if (const StorageStruct* s = storage_in(slot->getAllocatedType()); s != nullptr) {
        slot->setAlignment(llvm::Align(std::max(kWordExtent.align, s->layout.extent().align)));
    }
}

// LLVM aligns a global it defines at 8 or more of its own accord, so only more than that is
// stated. The alignment stated must divide the size: alias analysis takes a global to be as big
// as its size rounded up to it, and so to overlap what follows it.
void Emitter::align_storage(llvm::GlobalVariable* gv) const {
    const StorageStruct* s = storage_in(gv->getValueType());
    if (s == nullptr) {
        return;
    }
    const llvm::Align align(s->layout.extent().align);
    if (root_env_.llmod.getDataLayout().getPreferredAlign(gv) < align) {
        gv->setAlignment(align);
    }
}

// A declaration does not see how its definition is aligned: only what the layout promises.
llvm::MaybeAlign Emitter::declared_align(const llvm::GlobalVariable* gv) const {
    if (gv->getAlign()) {
        return gv->getAlign();
    }
    const StorageStruct* s = storage_in(gv->getValueType());
    return s != nullptr ? llvm::MaybeAlign(s->layout.extent().align) : llvm::MaybeAlign();
}

// Memoized slot struct per (width, domain, has_z). The single-field form keeps
// the struct wrapper so GEP paths and array-of-slot addressing stay uniform.
llvm::StructType* DesignEmitter::slot_type(uint32_t width, bool four_state, bool has_z) {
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
    auto* ty = storage_struct(plane_layout(width, four_state, has_z), fields, name);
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
llvm::StructType* Emitter::str_slot_ty() {
    if (decls_.str_slot_ty == nullptr) {
        static_assert(sizeof(rt_string) > 8 && sizeof(rt_string) % 8 == 0);
        static_assert(kStringExtent == Extent{ sizeof(rt_string), alignof(rt_string) });
        decls_.str_slot_ty = llvm::StructType::create(
          ctx_, { b_.getInt64Ty(), llvm::ArrayType::get(b_.getInt8Ty(), sizeof(rt_string) - 8) }, "clotho.string");
    }
    return decls_.str_slot_ty;
}

llvm::Constant* Emitter::str_empty_const() {
    return llvm::ConstantAggregateZero::get(str_slot_ty());
}

uint32_t Emitter::handle_epoch_field(Ref type) const {
    if (is_assoc_type(type)) {
        return rt_types::field_index<&rt_assoc::epoch>;
    }
    return is_queue_type(type) ? rt_types::field_index<&rt_queue::epoch> : rt_types::field_index<&rt_dynarr::epoch>;
}

bool Emitter::is_dynarr_type(Ref type) const {
    return types::is_dynarr(mod_.pool, type);
}

bool Emitter::is_assoc_type(Ref type) const {
    return types::is_assoc(mod_.pool, type);
}

// What each signal is, before anything is known of where it lies.
void DesignEmitter::build_slots() {
    const auto sigs = mod_.signals();
    slots_.resize(sigs.size());
    for (uint32_t i = 0; i < sigs.size(); ++i) {
        slots_[i].anchor = tree_.owner(Signal{ i });
    }
    // An undriven 4-state net powers up z (LRM 6.6); a partially-driven net uses this mask.
    const std::vector<bool>& undriven = facts_.undriven;
    uniform_.assign(sigs.size(), 0);

    for (uint32_t i = 0; i < sigs.size(); ++i) {
        const Layout lay = mod_.pool.layout(sigs[i].type);
        const Type&  ty  = std::get<Type>(mod_.pool.get(sigs[i].type));

        SignalSlot& slot = slots_[i];
        slot.ir_type     = sigs[i].type;
        slot.storage_ty  = agg_storage_ty(sigs[i].type);
        slot.width       = lay.width == 0 ? 1 : lay.width;
        slot.four_state  = lay.domain == Domain::Four;
        if (is_string_type(sigs[i].type)) {
            slot.is_string = true;
            slot.has_z     = false;
            slot.slot_ty   = str_slot_ty();
            if (ty.kind == Type::Kind::UnpackedArray) {
                slot.is_array   = true;
                slot.elem_count = array_leaf_count(sigs[i].type);
            }
            continue;
        }
        // A `ref` actual of plain array type does NOT switch to aggregate storage: it
        // keeps its own storage because over canonical element slots that is the
        // canonical mirror, so both sides compute the same address.
        if (types::signal_in_agg_storage(mod_.pool, sigs[i].type, sigs[i].force_agg)) {
            slot.is_agg = true;
            slot.has_z  = false;
            continue;
        }
        if (ty.kind == Type::Kind::DynArray) {
            slot.is_dynarr = true;
            slot.has_z     = false;
            slot.slot_ty   = dynarr_slot_ty();
            continue;
        }
        if (ty.kind == Type::Kind::Queue) {
            slot.is_queue = true;
            slot.has_z    = false;
            slot.slot_ty  = queue_slot_ty();
            continue;
        }
        if (ty.kind == Type::Kind::Assoc) {
            slot.is_assoc = true;
            slot.has_z    = false;
            slot.slot_ty  = assoc_slot_ty();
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
        uniform_[i]  = port_shared(mod_, i) && (!facts_.vif_reachable[i] || handle_bound(static_cast<Signal>(i)));
        slot.has_z   = lay.may_z;
        slot.slot_ty = agg_leaf_slot_ty(leaf_type(sigs[i].type));
        assert((slot.has_z || (!slot.init_z && slot.undriven_mask.empty())) && "a net at rest holds z (LRM 6.6)");
        if (ty.kind == Type::Kind::UnpackedArray) {
            slot.is_array   = true;
            slot.elem_count = array_leaf_count(sigs[i].type);
        }
    }
    nba_classify();
}

llvm::StructType* DesignEmitter::region_ty(const StateRegion& region, const std::string& name) {
    static_assert(kEventObjectExtent == Extent{ sizeof(rt_event), alignof(rt_event) });
    static_assert(kGcCardShift == RT_GC_CARD_SHIFT && kGcFlagShift == RT_GC_CFLAG_SHIFT);
    std::vector<llvm::Type*> types;
    types.reserve(region.fields.size());
    for (const Ref type : region.types) {
        types.push_back(agg_storage_ty(type));
    }
    if (region.heads != 0) {
        types.insert(types.end(), region.heads, event_obj_ty());
    }
    for (const uint32_t bytes : { region.cards, region.flags }) {
        if (bytes != StateRegion::none) {
            types.push_back(llvm::ArrayType::get(b_.getInt8Ty(), region.fields.field(bytes).bytes));
        }
    }
    return storage_struct(region.fields, types, name);
}

const StateRegion& DesignEmitter::region_of(uint32_t anchor) const {
    return anchor == SignalSlot::no_anchor ? layout_->root() : layout_->regions()[layout_->region_of(anchor)];
}

// The state structs: one per region, named for the definition, and the root `%clotho.state`. The
// NBA shadow is a separate global, not part of any of them: staging is a backend artifact, not
// part of a module's declared state.
StateTypes DesignEmitter::state_types(const StateLayout& layout) {
    StateTypes types;
    types.regions.reserve(layout.regions().size());
    for (const StateRegion& region : layout.regions()) {
        types.regions.push_back(region_ty(region, tree_[region.instance].decl.def_name + ".state"));
    }
    types.root = region_ty(layout.root(), "clotho.state");
    return types;
}

void DesignEmitter::place_signals(const StateLayout& layout, const StateTypes& types) {
    for (uint32_t i = 0; i < slots_.size(); ++i) {
        SignalSlot& slot = slots_[i];
        slot.stored      = layout.stored(Signal{ i });
        slot.field       = layout.field(Signal{ i });
        slot.cflag_base  = layout.flag(Signal{ i });
        if (slot.stored) {
            slot.element = element_of(types.of(layout, slot.anchor), slot.field);
        }
    }
}

// Shadow staging fields for NBA targets. Per-scope fields go into per-definition
// sub-structs so sh_* indices are def-local and twin instances stage through
// identical constants.
void DesignEmitter::build_shadow_types() {
    shadows_.resize(tree_.size());
    // A signal's fields are contiguous: a writer of another unit finds each
    // one's address in the signal's port, by its place in the group.
    const auto add_fields = [&](Signal sig, std::vector<llvm::Type*>& sf) {
        const std::span<const NbaLeaf> plan = nba_.of(sig);
        if (std::ranges::none_of(plan, [](const NbaLeaf& l) { return l.route == NbaRoute::Shadow; })) {
            return;
        }
        SignalSlot&           slot = slots_[static_cast<uint32_t>(sig)];
        uint32_t              leaf = 0;
        std::vector<uint32_t> path;
        collect_shadow(slot.ir_type, plan, leaf, path, slot.shadow);
        slot.sh_first  = static_cast<uint32_t>(sf.size());
        const auto add = [&](uint32_t bits) {
            sf.push_back(int_ty(bits));
            return static_cast<uint32_t>(sf.size()) - 1;
        };
        for (ShadowLeaf& m : slot.shadow) {
            m.mm_field = add(m.four_state ? 2 * m.width : m.width);
            if (m.has_z) {
                m.z_field = add(m.width);
            }
            if (m.run_time_bits) {
                m.mask_field = add(m.width);
            }
        }
        slot.sh_count = static_cast<uint32_t>(sf.size()) - slot.sh_first;
    };

    std::vector<std::tuple<uint32_t, std::vector<llvm::Type*>, llvm::StructType*>> shadow_defs;
    for (uint32_t a = 0; a < tree_.size(); ++a) {
        std::vector<llvm::Type*> af;
        for (const Signal sig : tree_[a].signals) {
            add_fields(sig, af);
        }
        if (af.empty()) {
            continue;
        }
        const uint32_t region = layout_->region_of(a);
        Shadow&        shadow = shadows_[a];
        for (const auto& [of, flds, st] : shadow_defs) {
            if (of == region && flds == af) {
                shadow.ty = st;
                break;
            }
        }
        if (shadow.ty == nullptr) {
            shadow.ty = llvm::StructType::create(ctx_, af, state_ty(a)->getName().str() + ".shadow");
            shadow_defs.emplace_back(region, std::move(af), shadow.ty);
        }
    }
    std::vector<llvm::Type*> sf;
    for (uint32_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].anchor == SignalSlot::no_anchor) {
            add_fields(Signal{ i }, sf);
        }
    }
    if (!sf.empty()) {
        shadow_ty_ = llvm::StructType::create(ctx_, sf, "clotho.nba.shadow");
    }
}

const SignalSlot& DesignEmitter::slot_of(Signal s) const {
    return slots_[static_cast<uint32_t>(s)];
}

bool BodyEmitter::bound_member(const Target& at) const {
    return at.record() != nullptr && at.slot() != kNoVifSlot &&
           design_.member_field_[at.slot()] != DesignEmitter::no_member;
}

llvm::Value* BodyEmitter::handle_record(const Target& at) const {
    const bool own_structures =
      at.record() != nullptr && !bound_member(at) && design_.slot_of(at.rep()).anchor != SignalSlot::no_anchor;
    return own_structures ? at.record() : nullptr;
}

std::optional<BodyEmitter::Binding> BodyEmitter::binding_of(const Target& at) {
    const SignalSlot& s = design_.slot_of(at.rep());
    if (bound_member(at)) {
        const uint32_t anchor = design_.tree_.of_scope(mod_.vif_slots[at.slot()].targets.front().scope);
        return Binding{ .part   = RecordPart::MemberBind,
                        .k      = design_.member_field_[at.slot()],
                        .anchor = anchor,
                        .record = at.record() };
    }
    if (own_anchor_ == SignalSlot::no_anchor || s.anchor == own_anchor_ || handle_record(at) != nullptr) {
        return std::nullopt;
    }
    if (&s < design_.slots_.data() || &s >= design_.slots_.data() + design_.slots_.size()) {
        return std::nullopt;
    }
    const Instance& inst = design_.tree_[own_anchor_];
    const auto      it   = inst.extern_at.find(static_cast<uint32_t>(&s - design_.slots_.data()));
    if (it == inst.extern_at.end()) {
        return std::nullopt;
    }
    LoweredBody& body = design_.recording();
    assert(body.anchor == own_anchor_ && "the imports are the instance's of the body");
    body.binds.resize(inst.externs.size(), 0);
    body.binds[it->second] = 1;
    return Binding{ .part = RecordPart::Bind, .k = it->second, .anchor = own_anchor_ };
}

llvm::Value* BodyEmitter::binding_field(const Binding& binding, BindField field) {
    if (binding.record == nullptr) {
        return own_field(binding.part, bind_field(binding.k, field));
    }
    llvm::StructType* const record = design_.record_ty(binding.anchor);
    const uint32_t at = design_.record_layout(binding.anchor).field(binding.part, bind_field(binding.k, field));
    return b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(record, binding.record, at));
}

Target BodyEmitter::handle_target(llvm::Value* record, uint32_t slot, Signal rep) {
    assert(record != nullptr && "a handle names an instance record");
    // Without its member, a signal that some instance binds would be addressed as the
    // representative's, whatever the handle names.
    if (slot == kNoVifSlot && design_.handle_bound(rep)) {
        internal_error("internal: an access through a handle lost the member it means");
    }
    return { record, slot, rep };
}

bool BodyEmitter::may_dump(const Target& sig) {
    return design_.signal_dumped(sig.rep()) || (design_.design_uses_vcd_ && bound_member(sig));
}

llvm::Value* BodyEmitter::own_field(RecordPart part, uint32_t k) {
    llvm::StructType* const record = design_.record_ty(own_anchor_);
    const uint32_t          field  = design_.record_layout(own_anchor_).field(part, k);
    llvm::Type* const       ty     = cell_ty(*cell_of(part));
    if (own_ctx_ != nullptr) {
        return b_.CreateLoad(ty, b_.CreateInBoundsGEP(record, own_ctx_, { b_.getInt32(0), b_.getInt32(field) }));
    }
    auto* gep = llvm::ConstantExpr::getInBoundsGetElementPtr(
      record, design_.ensure_ctx(own_anchor_), llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(field) });
    return b_.CreateLoad(ty, gep);
}

llvm::Constant* DesignEmitter::storage_address(const SignalSlot& s) {
    if (!s.stored) {
        internal_error("internal: address of a local net outside its comb group");
    }
    const std::array<llvm::Constant*, 2> idx{ b_.getInt32(0), b_.getInt32(s.element) };
    return llvm::ConstantExpr::getInBoundsGetElementPtr(state_ty(s.anchor), sym(state_gv(s.anchor)), idx);
}

llvm::Constant* DesignEmitter::port_address(const SignalSlot& s) {
    assert(port_of(s) != nullptr);
    const auto sig = static_cast<Signal>(&s - slots_.data());
    if (s.anchor == SignalSlot::no_anchor) {
        llvm::GlobalVariable*& port = root_ports_[static_cast<uint32_t>(sig)];
        if (port == nullptr) {
            llvm::StructType* const ty = port_ty(*port_of(s));
            port = new llvm::GlobalVariable(root_env_.llmod, ty, false, llvm::GlobalValue::InternalLinkage,
                                            llvm::ConstantAggregateZero::get(ty),
                                            "clotho.port." + mod_.signal(sig).name);
        }
        return sym(port);
    }
    const uint32_t field = record_layout(s.anchor).field(RecordPart::Port, ports_->position(sig));
    return llvm::ConstantExpr::getInBoundsGetElementPtr(
      record_ty(s.anchor), ensure_ctx(s.anchor), llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(field) });
}

llvm::Value* BodyEmitter::bound_record(const Target& at) {
    const SignalSlot&            s       = design_.slot_of(at.rep());
    const std::optional<Binding> binding = binding_of(at);
    if (!binding || s.anchor == SignalSlot::no_anchor) {
        return nullptr;
    }
    return binding_field(*binding, BindField::Record);
}

llvm::Value* BodyEmitter::bound_port(const Target& at) {
    if (design_.port_of(design_.slot_of(at.rep())) == nullptr) {
        return nullptr;
    }
    const std::optional<Binding> binding = binding_of(at);
    if (!binding) {
        return nullptr;
    }
    return binding_field(*binding, BindField::Port);
}

const PortLayout* DesignEmitter::port_of(const SignalSlot& s) const {
    const auto si = static_cast<size_t>(&s - slots_.data());
    return ports_.has_value() && si < slots_.size() ? ports_->of(static_cast<Signal>(si)) : nullptr;
}

bool DesignEmitter::uniform(Signal sig) const {
    const auto si = static_cast<uint32_t>(sig);
    return si < uniform_.size() && uniform_[si] != 0 && slots_[si].anchor != SignalSlot::no_anchor;
}

bool DesignEmitter::handle_bound(Signal sig) const {
    return !facts_.handle_bound.empty() && facts_.handle_bound[static_cast<uint32_t>(sig)];
}

bool DesignEmitter::full_port(Signal sig) const {
    return uniform(sig) || handle_bound(sig);
}

void DesignEmitter::check_member_ports(const VifSlot& slot) const {
    const PortLayout* const first = port_of(slot_of(slot.targets.front().signal));
    for (const VifSlot::Target& t : slot.targets) {
        const PortLayout* const port = port_of(slot_of(t.signal));
        if (port == nullptr || first == nullptr || port->cells != first->cells || port->vif != first->vif ||
            port->vcd != first->vcd || port->card != first->card || port->flag != first->flag ||
            port->n_shadow != first->n_shadow) {
            internal_error("internal: the signals of one interface member have ports of different layouts");
        }
    }
}

bool BodyEmitter::port_reachable(const Target& at) {
    const SignalSlot& s = design_.slot_of(at.rep());
    return design_.port_of(s) != nullptr &&
           ((s.anchor != SignalSlot::no_anchor && def_relative_for(at)) || binding_of(at).has_value());
}

llvm::Value* BodyEmitter::port_elem_ptr(const Target& at, uint32_t elem) {
    const PortLayout* pl = design_.port_of(design_.slot_of(at.rep()));
    assert(pl != nullptr && elem != no_port_elem);
    llvm::Value* port = bound_port(at);
    if (port == nullptr) {
        port = target_field_ptr(at, RecordPart::Port, design_.ports_->position(at.rep()));
    }
    return b_.CreateStructGEP(design_.port_ty(*pl), port, elem);
}

llvm::Value* BodyEmitter::port_cell(const PortLayout& pl, llvm::Value* port, uint32_t cell) {
    return b_.CreateLoad(cell_ty(pl.cells[cell]), b_.CreateStructGEP(design_.port_ty(pl), port, cell));
}

llvm::Value* BodyEmitter::load_static_ptr(llvm::GlobalVariable* ptr) {
    assert(ptr != nullptr && "the static is stored in the root state");
    auto* const li = b_.CreateLoad(raw_ptr_ty(), design_.sym(ptr));
    li->setMetadata(llvm::LLVMContext::MD_invariant_load, llvm::MDNode::get(ctx_, {}));
    return li;
}

llvm::Value* BodyEmitter::storage_ptr(const Target& at) {
    const SignalSlot& s = design_.slot_of(at.rep());
    // A local net of the group being lowered lives in the group's alloca.
    if (!local_alloca_.empty()) {
        if (const auto it = local_alloca_.find(static_cast<uint32_t>(&s - design_.slots_.data())); it != local_alloca_.end()) {
            return it->second;
        }
    }
    if (!s.stored) {
        internal_error("internal: storage of a local net outside its comb group");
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
    if (const std::optional<Binding> binding = binding_of(at)) {
        return mark(binding_field(*binding, BindField::Storage), false);
    }
    const std::array<llvm::Value*, 2> idx{ b_.getInt32(0), b_.getInt32(s.element) };
    if (s.anchor == SignalSlot::no_anchor) {
        if (!env_->is_root) {
            return load_static_ptr(design_.static_ptrs_[&s - design_.slots_.data()]);
        }
        return b_.CreateInBoundsGEP(design_.state_tys_.root, design_.sym(design_.state_global_), idx);
    }
    const bool   own  = s.anchor == own_anchor_ && handle_record(at) == nullptr;
    llvm::Value* base = def_relative_for(at) ? mark(target_field(at, RecordPart::State), own)
                                             : static_cast<llvm::Value*>(design_.sym(design_.state_gv(s.anchor)));
    return b_.CreateInBoundsGEP(design_.state_ty(s.anchor), base, idx);
}

llvm::Value* BodyEmitter::vif_head_ptr(const Target& sig, uint32_t edge) {
    const SignalSlot& s    = design_.slot_of(sig.rep());
    const uint32_t    head = design_.layout_->head(sig.rep(), edge);
    if (head == StateLayout::none) {
        internal_error("internal: no virtual-interface waiter head for this member");
    }
    if (llvm::Value* port = bound_port(sig); port != nullptr && design_.port_of(s)->vif[edge] != no_port_elem) {
        const PortLayout& pl = *design_.port_of(s);
        return port_cell(pl, port, pl.vif[edge]);
    }
    llvm::StructType* const ty = design_.state_ty(s.anchor);
    llvm::Value* const      base = def_relative_for(sig)
                                     ? target_field(sig, RecordPart::State)
                                     : static_cast<llvm::Value*>(design_.sym(design_.state_gv(s.anchor)));
    return b_.CreateInBoundsGEP(ty, base, { b_.getInt32(0), b_.getInt32(element_of(ty, head)) });
}

// The shadow base is loaded from a global (not state+offset) to prevent Zen 4
// memory-renaming mis-speculation: the shadow mirrors live state at constant distance,
// so state-relative addressing would produce a colliding (base, displacement) form.
// Whether the code being emitted addresses `at`'s structures def-relatively,
// through the instance record (own-instance groups and virtual-interface accesses).
bool BodyEmitter::def_relative_for(const Target& at) const {
    // A virtual interface access is def-relative by construction: the instance
    // is not known until run time, so there is no absolute form to fold to.
    return handle_record(at) != nullptr ||
           (own_anchor_ != SignalSlot::no_anchor && design_.slot_of(at.rep()).anchor == own_anchor_);
}

// `owner` is the signal whose (def-local, for an anchored signal) shadow
// field is addressed. An instance's own code (def_relative_for) loads its
// record's shadow base (@clotho.inst.*.shadow); every other context
// folds the sub-struct index through the root base; unscoped signals keep
// the flat root field. Every path loads a base pointer, preserving the
// opacity requirement above.
llvm::Value* BodyEmitter::shadow_ptr(const Target& at, uint32_t field) {
    const SignalSlot& owner = design_.slot_of(at.rep());
    auto*             ptr   = llvm::PointerType::getUnqual(ctx_);
    if (llvm::Value* port = bound_port(at); port != nullptr) {
        const PortLayout& pl = *design_.port_of(owner);
        assert(field >= owner.sh_first && field - owner.sh_first < pl.n_shadow);
        return port_cell(pl, port, pl.shadow + (field - owner.sh_first));
    }
    if (owner.anchor != SignalSlot::no_anchor) {
        // An NBA target's anchor always carries a shadow struct (the
        // fields were assigned per anchor in build_shadow_types).
        llvm::Value* base = def_relative_for(at) ? target_field(at, RecordPart::Shadow)
                                                 : b_.CreateLoad(ptr, design_.anchor_shadow_base(owner.anchor));
        return b_.CreateInBoundsGEP(design_.shadows_[owner.anchor].ty, base, { b_.getInt32(0), b_.getInt32(field) });
    }
    llvm::Value* base = b_.CreateLoad(ptr, design_.shadow_base_gv());
    return b_.CreateInBoundsGEP(design_.shadow_ty_, base, { b_.getInt32(0), b_.getInt32(field) });
}

// Per-instance shadow base global. Same one-load opacity as shadow_base_gv.
llvm::GlobalVariable* DesignEmitter::anchor_shadow_base(uint32_t anchor) {
    llvm::GlobalVariable*& base = shadows_[anchor].base_gv;
    if (base == nullptr) {
        auto* ptr = llvm::PointerType::getUnqual(ctx_);
        base      = new llvm::GlobalVariable(root_env_.llmod,
                                             ptr,
                                             false,
                                             llvm::GlobalValue::InternalLinkage,
                                             llvm::ConstantPointerNull::get(ptr),
                                             "clotho.inst." + tree_[anchor].path + ".shadow_base");
    }
    return sym(base);
}

void DesignEmitter::emit_state_global() {
    auto* state_gv = new llvm::GlobalVariable(env_->llmod,
                                              state_tys_.root,
                                              false,
                                              llvm::GlobalValue::InternalLinkage,
                                              root_state_initializer(),
                                              "clotho.state");
    state_gv->setAlignment(llvm::Align(64));
    state_global_ = state_gv;

    const StateRegion& root      = layout_->root();
    const auto         static_at = [&](uint64_t offset, const std::string& name) {
        auto* const ptr   = raw_ptr_ty();
        auto* const place = llvm::ConstantExpr::getInBoundsGetElementPtr(b_.getInt8Ty(), state_gv, b_.getInt64(offset));
        return new llvm::GlobalVariable(env_->llmod, ptr, /*isConstant=*/true, llvm::GlobalValue::InternalLinkage, place,
                                        "clotho.static." + name);
    };
    static_ptrs_.assign(slots_.size(), nullptr);
    static_flag_ptrs_.assign(slots_.size(), nullptr);
    for (size_t i = 0; i < slots_.size(); ++i) {
        const SignalSlot& s = slots_[i];
        if (s.anchor != SignalSlot::no_anchor || !s.stored) {
            continue;
        }
        const std::string& name = mod_.signals()[i].name;
        static_ptrs_[i]         = static_at(root.fields.offset(s.field), name);
        if (s.cflag_base != StateLayout::none) {
            static_flag_ptrs_[i] = static_at(root.fields.offset(root.flags) + s.cflag_base, name + ".flags");
        }
    }
    if (root.cards != StateRegion::none) {
        state_cards_ptr_ = static_at(root.fields.offset(root.cards), "cards");
    }

    state_gvs_.reserve(tree_.size());
    for (uint32_t a = 0; a < tree_.size(); ++a) {
        state_gvs_.push_back(new llvm::GlobalVariable(env_->llmod,
                                                      state_ty(a),
                                                      false,
                                                      llvm::GlobalValue::InternalLinkage,
                                                      scope_state_initializer(a),
                                                      "clotho.inst." + tree_[a].path + ".state"));
        align_storage(state_gvs_.back());
    }

    for (uint32_t a = 0; a < tree_.size(); ++a) {
        if (Shadow& shadow = shadows_[a]; shadow.ty != nullptr) {
            shadow.gv = new llvm::GlobalVariable(env_->llmod,
                                                 shadow.ty,
                                                 false,
                                                 llvm::GlobalValue::InternalLinkage,
                                                 llvm::ConstantAggregateZero::get(shadow.ty),
                                                 "clotho.inst." + tree_[a].path + ".shadow");
        }
    }
    if (shadow_ty_ != nullptr) {
        shadow_global_ = new llvm::GlobalVariable(env_->llmod, shadow_ty_, false,
                                                  llvm::GlobalValue::InternalLinkage,
                                                  llvm::ConstantAggregateZero::get(shadow_ty_),
                                                  "clotho.nba.shadow");
    }
}

llvm::GlobalVariable* DesignEmitter::ensure_ctx(uint32_t anchor) {
    llvm::GlobalVariable*& record = record_gvs_[anchor];
    if (record == nullptr) {
        llvm::StructType* const ty = record_ty(anchor);
        record                     = new llvm::GlobalVariable(root_env_.llmod,
                                                              ty,
                                                              false,
                                                              llvm::GlobalValue::InternalLinkage,
                                                              llvm::ConstantAggregateZero::get(ty),
                                                              "clotho.inst." + tree_[anchor].path + ".ctx");
    }
    return sym(record);
}

// Address of one instance-record field.
llvm::Value* BodyEmitter::ctx_field_ptr(uint32_t anchor, RecordPart part, uint32_t k) {
    llvm::StructType* const ty    = design_.record_ty(anchor);
    const uint32_t          field = design_.record_layout(anchor).field(part, k);
    if (own_ctx_ != nullptr && anchor == own_anchor_) {
        return b_.CreateInBoundsGEP(ty, own_ctx_, { b_.getInt32(0), b_.getInt32(field) });
    }
    return llvm::ConstantExpr::getInBoundsGetElementPtr(
      ty, design_.ensure_ctx(anchor), llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(field) });
}

// The handle's record for a virtual interface access (LRM 25.9).
llvm::Value* BodyEmitter::target_field_ptr(const Target& at, RecordPart part, uint32_t k) {
    const uint32_t     anchor = design_.slot_of(at.rep()).anchor;
    llvm::Value* const record = handle_record(at);
    if (record == nullptr) {
        return ctx_field_ptr(anchor, part, k);
    }
    const uint32_t field = design_.record_layout(anchor).field(part, k);
    return b_.CreateInBoundsGEP(design_.record_ty(anchor), record, { b_.getInt32(0), b_.getInt32(field) });
}

llvm::Value* BodyEmitter::target_field(const Target& at, RecordPart part, uint32_t k) {
    return b_.CreateLoad(cell_ty(*cell_of(part)), target_field_ptr(at, part, k));
}

llvm::Value* BodyEmitter::ctx_field(uint32_t anchor, RecordPart part, uint32_t k) {
    return b_.CreateLoad(cell_ty(*cell_of(part)), ctx_field_ptr(anchor, part, k));
}

llvm::Value* BodyEmitter::record_ptr(const Target& at) {
    if (at.record() != nullptr) {
        return at.record();
    }
    const SignalSlot& s = design_.slot_of(at.rep());
    if (own_ctx_ != nullptr && s.anchor == own_anchor_) {
        return own_ctx_;
    }
    if (llvm::Value* rec = bound_record(at); rec != nullptr) {
        return rec;
    }
    return design_.ensure_ctx(s.anchor);
}

void BodyEmitter::materialize_group_ctx() {
    if (sched_ptr_ != nullptr) {
        return;
    }
    llvm::Value* const slot = b_.CreateAdd(ctx_field(own_anchor_, RecordPart::WakeBase), b_.getInt32(own_ordinal_));
    sched_ptr_ = b_.CreateInBoundsGEP(wake_ty(), design_.sym(design_.sched_state_.wake_gv), { slot, b_.getInt32(0) });
}

llvm::GlobalVariable* DesignEmitter::shadow_base_gv() {
    if (shadow_base_gv_ == nullptr) {
        auto* ptr       = llvm::PointerType::getUnqual(ctx_);
        shadow_base_gv_ = new llvm::GlobalVariable(root_env_.llmod, ptr, false, llvm::GlobalValue::InternalLinkage,
                                                   llvm::ConstantPointerNull::get(ptr), "clotho.nba.shadow_base");
    }
    return sym(shadow_base_gv_);
}

// The GEP indices from `lv.base` to the place.
std::vector<llvm::Value*> Emitter::path_indices(const LValue& lv) {
    std::vector<llvm::Value*> idx;
    idx.reserve(lv.path.size() + 2);
    idx.push_back(b_.getInt32(0));
    for (const PathStep& step : lv.path) {
        idx.push_back(step.index);
    }
    return idx;
}

llvm::Value* BodyEmitter::lv_field_ptr(const LValue& lv, uint32_t field) {
    if (lv.path.empty()) {
        return b_.CreateStructGEP(lv.slot_ty, lv.base, field);
    }
    std::vector<llvm::Value*> idx = path_indices(lv);
    idx.push_back(b_.getInt32(field));
    return b_.CreateInBoundsGEP(lv.root_ty, lv.base, idx);
}

llvm::Value* BodyEmitter::slot_ptr(const LValue& lv) {
    return lv.path.empty() ? lv.base : b_.CreateInBoundsGEP(lv.root_ty, lv.base, path_indices(lv));
}

// `sel` rooted at the slot `slot` itself: the path it carried was spent forming
// `slot`, so none is left to apply to it.
LValue Emitter::slot_lvalue(const LValueInfo& sel, llvm::Value* slot) {
    LValue lv;
    static_cast<LValueInfo&>(lv) = sel;
    lv.base                      = slot;
    lv.is_agg                    = false;
    lv.root_ty                   = lv.slot_ty;
    lv.path.clear();
    return lv;
}

// An invalid place stands in for a scratch slot at the element default (LRM 7.4.5),
// so writes go nowhere and reads return the defined default.
LValue BodyEmitter::safe_lvalue(const Guarded& g) {
    if (g.valid() == nullptr) {
        return g.unguarded();
    }
    assert(!g.is_string && !g.is_handle && "a managed place has its own sink");
    const auto scratch = [&]() -> llvm::Value* {
        auto* slot = entry_alloca(g.slot_ty, "valid.scratch");
        store_slot_default(slot, g.slot_ty, g.store_width, g.four_state, g.has_z);
        return slot;
    };
    return slot_lvalue(
      g, g.pointer_or(b_, [&](const LValue& lv) { return slot_ptr(lv); }, scratch));
}

// Stores the power-on value of one leaf slot: what an out-of-range read of it must
// yield (LRM 7.4.5 / Table 7-1 -- x for a 4-state element, 0 for 2-state). Plane by plane:
// a store of the whole packed struct claims no alignment and writes the padding.
void BodyEmitter::store_slot_default(llvm::Value* slot, llvm::StructType* slot_ty, uint32_t width, bool four_state,
                                     bool has_z) {
    b_.CreateStore(four_state ? x_mm(width) : zero(width), b_.CreateStructGEP(slot_ty, slot, 0));
    if (has_z) {
        b_.CreateStore(zero(width), b_.CreateStructGEP(slot_ty, slot, 1));
    }
}

// The aliased storage pointer, with relocation epochs for a heap-rooted place.
// A bit or part selection is rejected: not a valid `ref` actual.
RefActual BodyEmitter::ref_actual_arg(const Guarded& g, Ref type) {
    RefActual ra;
    for (llvm::Value* ep : g.epoch_chain) {
        ra.epochs.push_back(ep);
        ra.expects.push_back(b_.CreateLoad(b_.getInt64Ty(), ep, "ref.epoch.at.call"));
    }
    ra.slot = ref_actual_ptr(g, type);
    return ra;
}

uint64_t Emitter::queue_type_bound(Ref queue_type) const {
    assert(is_queue_type(queue_type) && "only a queue has a bound");
    return std::get<Type>(mod_.pool.get(queue_type)).left;
}

llvm::Value* Emitter::queue_bound_of(const LValueInfo& lv) {
    return lv.queue_bound != nullptr ? lv.queue_bound : b_.getInt64(queue_type_bound(lv.type));
}

llvm::Value* BodyEmitter::ref_witness_chain(const RefActual& ra) {
    auto* const ptr = llvm::PointerType::getUnqual(ctx_);
    if (ra.epochs.empty()) {
        return llvm::ConstantPointerNull::get(ptr);
    }
    auto* const pair  = ref_witness_ty();
    auto* const arr   = llvm::ArrayType::get(pair, ra.epochs.size() + 1);
    // In a coroutine the callee reads this through the caller's frame while suspended.
    llvm::Value* chain = entry_alloca(arr, "ref.chain");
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
llvm::Value* BodyEmitter::ref_actual_ptr(const Guarded& g, Ref type) {
    emit_bounds_reports(g, /*is_write=*/true);
    if (g.is_string || g.is_handle) {
        return g.is_string ? lv_string_ptr(g, StringUse::Place) : container_ptr(g, type, HandleUse::Place);
    }
    if (g.is_agg && !g.agg_leaf) {
        return agg_place_ptr(g, type);
    }
    if (!g.is_agg) {
        const bool whole = !g.masked() && is_zero_const(g.bit_off) && g.width == g.store_width;
        if (!whole) {
            internal_error("internal: a ref actual is not a whole variable, element or member");
        }
    }
    // A plane slot: the whole variable, `&array[idx]`, or a leaf of an aggregate.
    const auto sink = [&]() -> llvm::Value* {
        auto* slot = entry_alloca(g.slot_ty, "ref.sink");
        store_slot_default(slot, g.slot_ty, g.store_width, g.four_state, g.has_z);
        return slot;
    };
    return g.pointer_or(b_, [&](const LValue& lv) { return slot_ptr(lv); }, sink);
}

void BodyEmitter::lower_find_place(Index i) {
    const Inst::Payload& p    = ir_->payload(i);
    const auto           info = ir_->extra_data<FindPlaceInfo>(p.op_extra.extra);
    const auto           open = [&](Index at) {
        Guarded g = place(at, Access::Read);
        g.bounds_checks.clear(); // nothing is read
        return g;
    };
    const Guarded part  = open(p.op_extra.op);
    const Guarded array = open(info.in);
    llvm::Value*  valid = b_.getTrue();
    for (const Guarded* g : { &part, &array }) {
        valid = g->valid() != nullptr ? b_.CreateAnd(valid, g->valid()) : valid;
    }
    llvm::Value* const address = ref_actual_ptr(part, part.type);
    auto* const       i64  = b_.getInt64Ty();
    const auto        from = [&](llvm::Value* at, llvm::Value* base) {
        return b_.CreateSub(b_.CreatePtrToInt(at, i64), b_.CreatePtrToInt(base, i64));
    };
    const Type&  type = std::get<Type>(mod_.pool.get(array.type));
    llvm::Value* position;
    llvm::Value* inside;
    if (info.elements == 0) {
        position = b_.getInt64(0);
        inside   = b_.CreateICmpEQ(address, ref_actual_ptr(array, array.type));
    } else if (type.kind == Type::Kind::UnpackedArray) {
        const uint32_t count   = types::array_dim(type);
        const auto     element = [&](uint32_t at) {
            const Guarded e = agg_elem(array, b_.getInt32(at));
            return ref_actual_ptr(e, e.type);
        };
        // Elements lie one after another from the left bound on, so two of them give the distance.
        llvm::Value* const first  = element(0);
        llvm::Value* const stride = count > 1 ? from(element(1), first) : llvm::ConstantInt::getAllOnesValue(i64);
        position                  = b_.CreateUDiv(from(address, first), stride);
        inside                    = b_.CreateICmpULT(position, b_.getInt64(count));
    } else {
        const DynElem        e    = design_.dynarr_elem(array.type);
        const SequenceFields seq  = load_sequence(lv_handle_ptr(array, HandleUse::Read), array.type);
        const uint64_t       size = e.is_agg || e.is_handle
                                      ? dynarr_stride(e)
                                      : env_->llmod.getDataLayout().getTypeAllocSize(e.slot_ty).getFixedValue();
        llvm::Value* const   slot = b_.CreateUDiv(from(address, seq.data), b_.getInt64(size));
        if (seq.ring) {
            llvm::Value* const wraps = b_.CreateICmpULT(slot, seq.ring->head);
            position = b_.CreateSub(b_.CreateSelect(wraps, b_.CreateAdd(slot, seq.ring->cap), slot), seq.ring->head);
            inside   = b_.CreateAnd(b_.CreateICmpULT(slot, seq.ring->cap), b_.CreateICmpULT(position, seq.len));
        } else {
            position = slot;
            inside   = b_.CreateICmpULT(slot, seq.len);
        }
    }
    llvm::Value* const found = b_.CreateAnd(valid, inside);
    set_value(i, two_val(b_.CreateSelect(found, position, llvm::ConstantInt::getAllOnesValue(i64))));
}

llvm::Value* BodyEmitter::lv_mm_ptr(const LValue& lv) {
    return lv_field_ptr(lv, 0);
}

llvm::Value* BodyEmitter::lv_z_ptr(const LValue& lv) {
    // A never-z slot has no field 1; any consumer must branch on has_z
    // before asking for the pointer.
    assert(lv.has_z);
    return lv_field_ptr(lv, 1);
}

void DesignEmitter::assign_id_fields() {
    const size_t n = mod_.signals().size();
    id_val_.assign(n, [] {
        std::array<uint32_t, kIdFamilies> a;
        a.fill(no_id);
        return a;
    }());
    for (uint32_t k = 0; k < inertial_sigs_.size(); ++k) {
        id_val_[static_cast<uint32_t>(inertial_sigs_[k])][static_cast<uint32_t>(IdFamily::Inertial)] = k;
    }
    for (uint32_t i = 0; i < n && i < trigger_id_.size(); ++i) {
        for (uint32_t e = 0; e < 3; ++e) {
            if (trigger_id_[i][e] >= 0) {
                id_val_[i][static_cast<uint32_t>(IdFamily::TrigPos) + e] = static_cast<uint32_t>(trigger_id_[i][e]);
            }
        }
    }
}

std::vector<PortFacts> DesignEmitter::port_facts() {
    std::vector<PortFacts> facts(slots_.size());
    for (uint32_t si = 0; si < facts.size(); ++si) {
        PortFacts& f = facts[si];
        for (uint32_t e = 0; e < 3; ++e) {
            f.dyn[e] = sched_state_.wait_dyn_gv[si][e] != nullptr;
        }
        for (uint32_t k = 0; k < kIdFamilies; ++k) {
            f.id[k] = id_val_[si][k] != no_id;
        }
        f.sta     = sched_state_.sta_has[si];
        f.dumped  = signal_dumped(Signal{ si });
        f.uniform = full_port(Signal{ si });
        f.card    = f.uniform && queries_->reaches_class_handle(slots_[si].ir_type);
        f.flag    = handle_bound(Signal{ si }) && slots_[si].cflag_base != StateLayout::none;
        f.shadow  = slots_[si].sh_count;
        f.wake    = wake_mask(si);
    }
    return facts;
}

uint32_t DesignEmitter::wake_mask(uint32_t si) const {
    uint32_t mask = 0;
    for (uint32_t e = 0; e < 3; ++e) {
        const uint32_t trig = static_cast<uint32_t>(IdFamily::TrigPos) + e;
        mask |= (sched_state_.sta_list[si][e] != 0 ? 1u : 0u) << (PortLayout::mask_sta + e);
        mask |= (sched_state_.wait_dyn_gv[si][e] != nullptr ? 1u : 0u) << (PortLayout::mask_dyn + e);
        mask |= (id_val_[si][trig] != no_id ? 1u : 0u) << (PortLayout::mask_trig + e);
        mask |= (facts_.vif_wait[si][e] ? 1u : 0u) << (PortLayout::mask_vif + e);
    }
    mask |= (signal_dumped(static_cast<Signal>(si)) ? 1u : 0u) << PortLayout::mask_vcd;
    return mask;
}

llvm::Type* Emitter::cell_ty(Cell cell) {
    switch (cell) {
        case Cell::Int32:
            return b_.getInt32Ty();
        case Cell::Int64:
            return b_.getInt64Ty();
        case Cell::Pointer:
            return raw_ptr_ty();
    }
    llvm_unreachable("a cell has a type");
}

llvm::StructType* DesignEmitter::port_ty(const PortLayout& port) const {
    return record_tys_.ports[port.index];
}

RecordPlan::Uses DesignEmitter::record_uses() const {
    return {
        .defer = std::ranges::any_of(facts_.processes, [](const auto& p) { return p.gen_counter; }),
        .processes = design_uses_process_ || queries_->any_proc_draws_rng(),
        .program   = queries_->has_program_initial(),
    };
}

RecordTypes DesignEmitter::record_types(const StateLayout& layout,
                                        const StateTypes&  states,
                                        const PortPlan&    ports,
                                        const RecordPlan&  records) {
    RecordTypes types;
    // LLVM lays out a struct that is not packed for itself, so its offsets are held to the plan's.
    [[maybe_unused]] const auto agree = [&](llvm::StructType* st, const FieldLayout& fields) {
        const llvm::StructLayout* of = root_env_.llmod.getDataLayout().getStructLayout(st);
        bool                      ok = of->getSizeInBytes() == fields.extent().bytes;
        for (uint32_t f = 0; f < fields.size(); ++f) {
            ok = ok && of->getElementOffset(f) == fields.offset(f);
        }
        return ok;
    };
    for (const PortLayout& port : ports.layouts()) {
        std::vector<llvm::Type*> cells;
        for (const Cell cell : port.cells) {
            cells.push_back(cell_ty(cell));
        }
        types.ports.push_back(llvm::StructType::get(ctx_, cells));
        assert(agree(types.ports.back(), port.fields()) && "LLVM puts a port's cells where the plan does");
    }
    for (const RecordLayout& record : records.layouts()) {
        std::vector<llvm::Type*> fields;
        fields.reserve(record.fields().size());
        for (size_t p = 0; p < kRecordParts; ++p) {
            const auto part = static_cast<RecordPart>(p);
            if (const std::optional<Cell> cell = cell_of(part)) {
                fields.insert(fields.end(), record.count(part), cell_ty(*cell));
                continue;
            }
            for (const uint32_t port : record.ports()) {
                fields.push_back(types.ports[port]);
            }
        }
        types.records.push_back(
          llvm::StructType::create(ctx_, fields, states.of(layout, record.instance())->getName().str() + ".ctx"));
        assert(agree(types.records.back(), record.fields()) && "LLVM puts a record's fields where the plan does");
    }
    return types;
}

// Power-up: undriven 4-state nets come up Z (LRM 6.6), other 4-state signals X,
// 2-state 0. Arrays are filled at runtime: a large memory X-fill as a constant
// would bloat the JIT object's `.data`. Events are allocated here (LRM Table 6-7).
void BodyEmitter::init_state() {
    std::vector<llvm::Constant*> events;
    for (const SignalSlot& s : design_.slots_) {
        if (mod_.signals()[static_cast<size_t>(&s - design_.slots_.data())].const_data != Ref::Invalid) {
            // A materialized constant table is already its own state
            // initializer (slot_const); an X-fill would erase it.
            continue;
        }
        if (mod_.signals()[static_cast<size_t>(&s - design_.slots_.data())].is_event) {
            events.push_back(llvm::ConstantExpr::getInBoundsGetElementPtr(
              s.slot_ty, design_.storage_address(s), llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(0) }));
            continue;
        }
        if (s.is_agg) {
            std::vector<llvm::Value*> path;
            emit_agg_init(s.ir_type, storage_ptr(Target{ design_.signal_of(s) }), path, s.storage_ty);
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
    for (const SignalSlot& s : design_.slots_) {
        const SignalInfo& info = mod_.signals()[static_cast<size_t>(&s - design_.slots_.data())];
        if (info.shared_notify == kNoNotify) {
            continue;
        }
        assert(info.is_event && "a design-wide change notifier is an event");
        llvm::Value* handle =
          b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(s.slot_ty, storage_ptr(Target{ design_.signal_of(s) }), 0));
        b_.CreateStore(handle, design_.chg_shared_slot(info.shared_notify));
    }
}

// Power-on initializer for one state global. Each field holds signal k's power-on
// constant; array leaves get zeroinitializer (filled at runtime by init_state).
llvm::Constant* DesignEmitter::state_init_fields(llvm::StructType* ty, const std::vector<const SignalSlot*>& by_field) {
    std::vector<llvm::Constant*> elems;
    elems.reserve(ty->getNumElements());
    for (uint32_t f = 0; f < ty->getNumElements(); ++f) {
        elems.push_back(by_field[f] != nullptr
                          ? slot_const(*by_field[f])
                          : llvm::Constant::getNullValue(ty->getElementType(f)));
    }
    return llvm::ConstantStruct::get(ty, elems);
}

llvm::Constant* DesignEmitter::root_state_initializer() {
    std::vector<const SignalSlot*> by_field(state_tys_.root->getNumElements(), nullptr);
    for (const SignalSlot& s : slots_) {
        if (s.anchor == SignalSlot::no_anchor) {
            by_field[s.element] = &s;
        }
    }
    return state_init_fields(state_tys_.root, by_field);
}

llvm::Constant* DesignEmitter::scope_state_initializer(uint32_t anchor) {
    std::vector<const SignalSlot*> by_field(state_ty(anchor)->getNumElements(), nullptr);
    for (const Signal sig : tree_[anchor].signals) {
        if (const SignalSlot& s = slot_of(sig); s.stored) {
            by_field[s.element] = &s;
        }
    }
    return state_init_fields(state_ty(anchor), by_field);
}

// Samples every scalar slot of instance state. Unpacked arrays, strings, aggregates,
// and local nets are excluded. State globals stay local to root; one exported array
// holds their addresses for the host.
void DesignEmitter::plan_stability() {
    if (config_.stability_report.empty()) {
        return;
    }
    std::map<std::pair<std::string, uint32_t>, uint32_t>       key_of;
    std::map<llvm::GlobalVariable*, uint32_t>                  state_of;
    std::vector<llvm::Constant*>                               addresses;
    std::set<std::pair<const llvm::GlobalVariable*, uint32_t>> seen;
    for (size_t k = 0; k < slots_.size(); ++k) {
        const SignalSlot& s = slots_[k];
        if (s.slot_ty == nullptr || s.is_array || s.is_string || s.is_agg || !s.stored) {
            continue;
        }
        llvm::GlobalVariable* const gv = state_gv(s.anchor);
        if (gv == nullptr) {
            continue;
        }
        const uint64_t offset = region_of(s.anchor).fields.offset(s.field);
        if (!seen.emplace(gv, static_cast<uint32_t>(offset)).second) {
            continue;
        }
        const auto [sit, fresh_state] = state_of.try_emplace(gv, static_cast<uint32_t>(addresses.size()));
        if (fresh_state) {
            assert(gv->getParent() == &root_env_.llmod && "instance state is root's");
            addresses.push_back(gv);
            stability_.states.push_back(gv->getName().str());
        }
        const std::string unit  = tree_.code_symbol(s.anchor);
        const auto        bytes = static_cast<uint32_t>(storage_.extent(s.ir_type).bytes);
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
    new llvm::GlobalVariable(root_env_.llmod,
                             ty,
                             true,
                             llvm::GlobalValue::ExternalLinkage,
                             llvm::ConstantArray::get(ty, addresses),
                             stability::kStatesSymbol);
}

} // namespace clotho::ir::backend
