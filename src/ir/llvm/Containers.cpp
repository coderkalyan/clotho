
#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

Backend::DynElem Backend::elem_desc(Ref elem_type) {
    DynElem     e;
    e.elem_type    = elem_type;
    const Type& et = std::get<Type>(mod_.pool.get(elem_type));
    if (et.kind == Type::Kind::String) {
        e.is_string = true;
        e.slot_ty   = str_slot_ty();
        return e;
    }
    if (et.kind == Type::Kind::DynArray || et.kind == Type::Kind::Queue ||
        et.kind == Type::Kind::Assoc) {
        e.is_handle = true;
        e.slot_ty   = handle_slot_ty(elem_type);
        return e;
    }
    if (!is_leaf_type(elem_type)) {
        e.is_agg = true;
        e.agg_ty = agg_storage_ty(elem_type);
        return e;
    }
    const Layout lay = mod_.pool.layout(elem_type);
    e.width      = lay.width == 0 ? 1 : lay.width;
    e.four_state = lay.domain == Domain::Four;
    e.has_z      = e.four_state;
    e.slot_ty    = slot_type(e.width, e.four_state, e.has_z); // 2-state / real -> native iW
    return e;
}

Backend::DynElem Backend::dynarr_elem(Ref array_type) {
    return elem_desc(std::get<Type>(mod_.pool.get(array_type)).element);
}

uint64_t Backend::dynarr_stride(const DynElem& e) {
    return env_->llmod.getDataLayout().getTypeAllocSize(e.is_agg ? e.agg_ty : e.slot_ty);
}

Backend::ContainerFmt Backend::container_fmt(Ref container_type) {
    const DynElem e = dynarr_elem(container_type);
    ContainerFmt  cf;
    cf.is_queue =
      std::get<Type>(mod_.pool.get(container_type)).kind == Type::Kind::Queue ? 1 : 0;
    cf.stride = dynarr_stride(e);
    if (e.is_string) {
        cf.kind = 2;
    } else if (mod_.pool.is_float(e.elem_type)) {
        cf.kind = 1;
    } else {
        cf.width     = e.width;
        cf.four      = e.four_state ? 1u : 0u;
        cf.has_z     = e.has_z ? 1u : 0u;
        cf.is_signed = std::get<Type>(mod_.pool.get(container_type)).elem_signed ? 1u : 0u;
        if (e.has_z) {
            cf.z_off = static_cast<uint32_t>(
              env_->llmod.getDataLayout().getStructLayout(e.slot_ty)->getElementOffset(1));
        }
    }
    return cf;
}

// Built against the caller's exact `storage` LLVM type (agg_storage_ty mints a fresh StructType per call).
llvm::Constant* Backend::agg_proto_const(Ref type, llvm::Type* storage) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        auto*                        arr = llvm::cast<llvm::ArrayType>(storage);
        llvm::Constant*              e   = agg_proto_const(t.element, arr->getElementType());
        std::vector<llvm::Constant*> elems(array_dim(t), e);
        return llvm::ConstantArray::get(arr, elems);
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        auto*                        st = llvm::cast<llvm::StructType>(storage);
        std::vector<llvm::Constant*> fields;
        const auto                   flds = mod_.pool.struct_fields(t.fields_id);
        for (uint32_t k = 0; k < flds.size(); ++k) {
            fields.push_back(agg_proto_const(flds[k].type, st->getElementType(k)));
        }
        return llvm::ConstantStruct::get(st, fields);
    }
    if (t.kind == Type::Kind::String || t.kind == Type::Kind::DynArray || t.kind == Type::Kind::Queue ||
        t.kind == Type::Kind::Assoc) {
        // Managed leaves power on empty/null so rt_elem_init leaves a valid empty leaf.
        return elem_proto_const(elem_desc(type));
    }
    const Layout   lay  = mod_.pool.layout(type);
    const uint32_t w    = lay.width == 0 ? 1 : lay.width;
    const bool     four = lay.domain == Domain::Four;
    std::vector<llvm::Constant*> fields{ four ? x_mm(w) : zero(w) };
    if (four) {
        fields.push_back(zero(w));
    }
    return llvm::ConstantStruct::get(llvm::cast<llvm::StructType>(storage), fields);
}

// LRM 7.8.6, Table 7-1.
llvm::GlobalVariable* Backend::agg_proto_global(Ref type) {
    llvm::Type* st = agg_storage_ty(type);
    return new llvm::GlobalVariable(env_->llmod, st, /*isConstant=*/true,
                                    llvm::GlobalValue::InternalLinkage,
                                    agg_proto_const(type, st), "clotho.agg.proto");
}

llvm::Constant* Backend::elem_proto_const(const DynElem& e) {
    if (e.is_agg) {
        return agg_proto_const(e.elem_type, e.agg_ty);
    }
    if (e.is_string) {
        return str_empty_const();
    }
    if (e.is_handle) {
        return llvm::Constant::getNullValue(e.slot_ty);
    }
    llvm::Constant*              mm = e.four_state ? x_mm(e.width) : zero(e.width);
    std::vector<llvm::Constant*> fields{ mm };
    if (e.has_z) {
        fields.push_back(zero(e.width));
    }
    return llvm::ConstantStruct::get(e.slot_ty, fields);
}

// Must be in ascending offset order: rt_elem_copy raw-copies the POD gaps between consecutive leaves.
void Backend::collect_elem_leaves(Ref type, uint64_t base, llvm::Type* storage, std::vector<llvm::Constant*>& out) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray) {
        auto*          arr    = llvm::cast<llvm::ArrayType>(storage);
        const uint64_t stride = env_->llmod.getDataLayout().getTypeAllocSize(arr->getElementType());
        for (uint64_t k = 0; k < arr->getNumElements(); ++k) {
            collect_elem_leaves(t.element, base + k * stride, arr->getElementType(), out);
        }
        return;
    }
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        auto*       st = llvm::cast<llvm::StructType>(storage);
        const auto* sl = env_->llmod.getDataLayout().getStructLayout(st);
        uint32_t    f  = 0;
        for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
            collect_elem_leaves(fld.type, base + sl->getElementOffset(f), st->getElementType(f), out);
            ++f;
        }
        return;
    }
    if (t.kind != Type::Kind::String && t.kind != Type::Kind::DynArray && t.kind != Type::Kind::Queue &&
        t.kind != Type::Kind::Assoc && t.kind != Type::Kind::Event) {
        return;
    }
    out.push_back(llvm::ConstantStruct::get(elem_leaf_ty(), { b_.getInt64(base), elem_ops_for(type) }));
}

// Empty for a nested container element (its handles are reached through `inner`).
std::vector<uint32_t> Backend::elem_handle_offsets(Ref elem_type, const DynElem& e) {
    std::vector<uint32_t> out;
    collect_class_handles(elem_type, 0, e.is_agg ? e.agg_ty : e.slot_ty, out);
    assert((out.empty() || !e.is_handle) &&
           "a container element lists no inline handle; it is reached through inner");
    std::ranges::sort(out);
    assert(std::ranges::adjacent_find(out) == out.end() && "a handle word was listed twice");
    return out;
}

// Kind 0 is POD; kind 4 has managed string or container leaves.
llvm::ConstantStruct* Backend::elem_ops_init(Ref elem_type) {
    if (const auto it = env_->elem_ops_inits.find(static_cast<uint32_t>(elem_type)); it != env_->elem_ops_inits.end()) {
        return it->second;
    }
    const DynElem   e       = elem_desc(elem_type);
    uint32_t        kind    = 0;
    llvm::Constant* inner = llvm::Constant::getNullValue(raw_ptr_ty());
    llvm::Constant* leaves  = llvm::Constant::getNullValue(raw_ptr_ty());
    uint32_t        nleaves = 0;
    uint64_t        queue_bound = 0;
    std::vector<uint32_t> key_shape_words;
    if (std::get<Type>(mod_.pool.get(elem_type)).kind == Type::Kind::Event) {
        // LRM Table 6-7. Event elements need per-slot construction (its own kind, not POD).
        kind = 6;
    } else if (e.is_string) {
        kind = 1;
    } else if (e.is_handle) {
        // gc_container_kind feeds both rt_gc_container::kind and rt_elem_ops::kind so they match.
        const Type& et = std::get<Type>(mod_.pool.get(elem_type));
        kind           = gc_container_kind(elem_type);
        if (et.kind == Type::Kind::Queue) {
            queue_bound = et.left;
        }
        if (et.kind == Type::Kind::Assoc) {
            key_shape_words = assoc_key_shape(elem_type);
        }
        inner = elem_ops_global(elem_type);
    } else if (e.is_agg && (has_heap_leaf(elem_type) || types::has_ctor_leaf(mod_.pool, elem_type))) {
        std::vector<llvm::Constant*> table;
        collect_elem_leaves(elem_type, 0, e.agg_ty, table);
        auto* arr_ty = llvm::ArrayType::get(elem_leaf_ty(), table.size());
        leaves       = new llvm::GlobalVariable(env_->llmod,
                                                arr_ty,
                                                /*isConstant=*/true,
                                                llvm::GlobalValue::InternalLinkage,
                                                llvm::ConstantArray::get(arr_ty, table),
                                                "clotho.elem.leaves");
        nleaves      = static_cast<uint32_t>(table.size());
        kind         = 4;
    }
    const std::vector<uint32_t> handle_offs = elem_handle_offsets(elem_type, e);
    llvm::Type* proto_ty = e.is_agg ? e.agg_ty : e.slot_ty;
    auto* proto = new llvm::GlobalVariable(env_->llmod, proto_ty, /*isConstant=*/true,
                                           llvm::GlobalValue::InternalLinkage,
                                           elem_proto_const(e), "clotho.elem.proto");
    auto* init = llvm::cast<llvm::ConstantStruct>(llvm::ConstantStruct::get(
      elem_ops_ty(),
      { b_.getInt32(kind), b_.getInt32(nleaves), b_.getInt64(dynarr_stride(e)), proto, inner,
        leaves, b_.getInt32(static_cast<uint32_t>(handle_offs.size())),
        b_.getInt32(static_cast<uint32_t>(key_shape_words.size())),
        gc_offsets_global(handle_offs, "clotho.elem.handles"),
        gc_offsets_global(key_shape_words, "clotho.elem.keyshape"),
        llvm::Constant::getNullValue(raw_ptr_ty()), llvm::Constant::getNullValue(raw_ptr_ty()),
        b_.getInt64(queue_bound) }));
    env_->elem_ops_inits.emplace(static_cast<uint32_t>(elem_type), init);
    return init;
}

llvm::Constant* Backend::elem_ops_for(Ref elem_type) {
    if (const auto it = env_->elem_ops.find(static_cast<uint32_t>(elem_type)); it != env_->elem_ops.end()) {
        return it->second;
    }
    auto* gv = new llvm::GlobalVariable(env_->llmod, elem_ops_ty(), /*isConstant=*/true,
                                        llvm::GlobalValue::InternalLinkage, elem_ops_init(elem_type),
                                        "clotho.elem.ops");
    env_->elem_ops.emplace(static_cast<uint32_t>(elem_type), gv);
    return gv;
}

// Queues use queue_elem_ops (kernel-bearing); other containers use the plain descriptor.
llvm::Constant* Backend::elem_ops_global(Ref container_type) {
    const Ref element = std::get<Type>(mod_.pool.get(container_type)).element;
    return is_queue_type(container_type) ? queue_elem_ops(element) : elem_ops_for(element);
}

Backend::SortDesc Backend::dynarr_sort_desc(Ref array_type) const {
    const Ref     elem = std::get<Type>(mod_.pool.get(array_type)).element;
    const ValueType vt   = value_type_of(mod_.pool, elem);
    if (vt.is_real) {
        return { 2u, vt.width };
    }
    const bool is_signed = std::get<Type>(mod_.pool.get(array_type)).elem_signed;
    if (vt.four_state) {
        return { is_signed ? 4u : 3u, vt.width };
    }
    return { is_signed ? 1u : 0u, vt.width };
}

// LRM 7.10.
bool Backend::is_queue_type(Ref type) const {
    return types::is_queue(mod_.pool, type);
}

bool Backend::is_handle_type(Ref type) const {
    return types::is_container(mod_.pool, type);
}

llvm::StructType* Backend::handle_slot_ty(Ref type) {
    if (is_assoc_type(type)) {
        return assoc_slot_ty();
    }
    return is_queue_type(type) ? queue_slot_ty() : dynarr_slot_ty();
}

// `type` is the destination's; a queue destination's bound truncates the copy.
void Backend::emit_handle_assign(llvm::Value* dst, llvm::Value* src, Ref type, const SourceText& at,
                                 std::string_view name) {
    if (is_assoc_type(type)) {
        b_.CreateCall(
          RUNTIME_FN(rt_assoc_assign),
          { dst, src, elem_ops_global(type), alloc_site_global(at, "associative array") });
        return;
    }
    if (is_queue_type(type)) {
        const uint64_t bound = std::get<Type>(mod_.pool.get(type)).left;
        b_.CreateCall(RUNTIME_FN(rt_queue_assign), { dst, src, elem_ops_global(type), b_.getInt64(bound),
                                           alloc_site_global(at, "queue", bound != 0 ? name : std::string_view{}) });
        return;
    }
    b_.CreateCall(RUNTIME_FN(rt_dynarr_assign), { dst, src, elem_ops_global(type), alloc_site_global(at, "dynamic array") });
}

void Backend::emit_handle_delete(llvm::Value* handle, Ref type) {
    if (is_assoc_type(type)) {
        // Destroying drops the pattern default too; `a.delete()` keeps it (rt_assoc_delete_all).
        b_.CreateCall(RUNTIME_FN(rt_assoc_reset), { handle, elem_ops_global(type) });
        return;
    }
    b_.CreateCall(is_queue_type(type) ? RUNTIME_FN(rt_queue_delete_all) : RUNTIME_FN(rt_dynarr_delete),
                  { handle, elem_ops_global(type) });
}

// LRM 7.4.5, Table 7-1. Invalid nested-container accesses redirect to an emptied sink.
llvm::Value* Backend::handle_sink_global(Ref elem_type) {
    const auto key = static_cast<uint32_t>(elem_type);
    if (const auto it = env_->handle_sinks.find(key); it != env_->handle_sinks.end()) {
        return it->second;
    }
    auto* slot = handle_slot_ty(elem_type);
    auto* gv   = new llvm::GlobalVariable(env_->llmod,
                                          slot,
                                          /*isConstant=*/false,
                                          llvm::GlobalValue::InternalLinkage,
                                          llvm::ConstantAggregateZero::get(slot),
                                          "clotho.handle.sink");
    env_->handle_sinks.emplace(key, gv);
    return gv;
}

// LRM 7.10, 7.8.6, 9.4.3. `use` has no default so every mutation site is forced to
// fire the waited-on container's change notifier.
llvm::Value* Backend::lv_handle_ptr(const Guarded& g, HandleUse use) {
    if (g.is_assoc) {
        // Do not fire again after resolving a deferred assoc entry for write.
        const Guarded el = assoc_elem_lvalue(g, use != HandleUse::Read);
        return lv_handle_ptr(el, use == HandleUse::Mutate ? HandleUse::Place : use);
    }
    if (use == HandleUse::Mutate) {
        notify_container_mutation(g);
    }
    const auto form = [&](const LValue& lv) { return lv.is_agg ? agg_slot_ptr(lv) : lv.base; };
    const auto sink = [&]() -> llvm::Value* {
        llvm::Value* s = handle_sink_global(g.handle_type);
        emit_handle_delete(s, g.handle_type);
        return s;
    };
    if (g.valid() != nullptr && (!g.is_handle || g.handle_type == Ref::Invalid)) {
        throw BackendError{ "internal: bounds-checked handle lvalue with no element type" };
    }
    return g.pointer_or(b_, form, sink);
}

// LRM 9.4.3, 9.4.2. Unconditional because container value is its contents, not a word.
// Emitted before the mutation (no suspend between notify and mutate).
void Backend::notify_container_mutation(const LValueInfo& lv) {
    if (lv.ref_wake_fn != nullptr) {
        // Ref-bound containers wake via the call's thunk on each mutation.
        if (!silent_stores_) {
            emit_ref_wake_call(lv.ref_wake_fn, lv.ref_wake_ctx, b_.getTrue(), b_.getFalse(), b_.getFalse());
        }
        return;
    }
    if (lv.chg == nullptr) {
        // LRM 9.4.3. PreInit stores generate no events.
        if (!silent_stores_) {
            if (lv.is_signal) {
                CtxOverride ov(*this, lv.vif_ctx, lvalue_ctx_anchor(lv));
                service_signal_container_mutation(lv.sig);
            } else if (lv.mut_sig_valid) {
                CtxOverride ov(*this, lv.vif_ctx, slot_of(lv.mut_sig).anchor);
                service_signal_container_mutation(lv.mut_sig);
            }
        }
        return;
    }
    if (!lv.chg->wants(Edge::Any)) {
        throw BackendError{ "internal: container change notifier with no any-change field" };
    }
    fire_prop_notifier(lv, Edge::Any);
}

void Backend::service_signal_container_mutation(Signal sig) {
    const auto i = static_cast<uint32_t>(sig);
    const auto e = static_cast<uint32_t>(Edge::Any);
    if (trace_on()) {
        TraceSeen t;
        t.level = true;
        emit_trace_change(RT_TRACE_CHG_LEVEL, sig, storage_ptr(slot_of(sig)), t);
    }
    if (sched_state_.sta_has[i][e]) {
        service_static_queue(sig, e);
    }
    if (sched_state_.wait_dyn_gv[i][e] != nullptr) {
        service_dynamic_queue(sig, e);
    }
    if (vif_wait_[i][e]) {
        emit_event_wake_list(vif_head_ptr(sig, e), { .kind = RT_TRACE_VIF, .sig = sig, .fact = e });
    }
    fire_event_trigger(sig, e);
}

// Notifier is an `event` property initialized at `new`, so no null guard is needed.
void Backend::fire_prop_notifier(const LValueInfo& lv, Edge edge) {
    if (const uint32_t at = lv.chg->field[static_cast<uint32_t>(edge)]; at != kNoNotify) {
        llvm::Value* slot = b_.CreateStructGEP(lv.chg_body_ty, lv.chg_body, at + class_header_words(lv.chg->class_ref));
        llvm::Value* obj  = event_obj_live(b_.CreateLoad(b_.getInt64Ty(), slot));
        emit_event_wake_list(obj, { .kind = RT_TRACE_EVENT, .obj = obj });
    }
    if (edge == Edge::Any && lv.chg->shared != kNoNotify) {
        llvm::Value* obj = event_obj_live(b_.CreateLoad(b_.getInt64Ty(), chg_shared_slot(lv.chg->shared)));
        emit_event_wake_list(obj, { .kind = RT_TRACE_EVENT, .obj = obj });
    }
}

llvm::Constant* Backend::chg_shared_slot(uint32_t k) {
    if (sched_state_.chg_shared_gv == nullptr || k >= sched_state_.chg_shared_ty->getNumElements()) {
        throw BackendError{ "internal: a design-wide change notifier with no event signal" };
    }
    return llvm::ConstantExpr::getInBoundsGetElementPtr(
      sched_state_.chg_shared_ty, sym(sched_state_.chg_shared_gv), llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(k) });
}

bool Backend::str_signal_waited(const LValueInfo& lv) const {
    return !silent_stores_ && lv.is_signal && signal_has_waiters(lv.sig);
}

// LRM 9.4.2, 6.16. Copy content before the write so rt_string_cmp compares characters,
// not handles. Entry-block alloca so loops reuse one slot.
llvm::Value* Backend::str_chg_snapshot(const Guarded& lv) {
    if (lv.chg == nullptr && lv.ref_wake_fn == nullptr && !str_signal_waited(lv)) {
        return nullptr;
    }
    if (lv.chg != nullptr && !lv.chg->wants(Edge::Any)) {
        // Table 9-2. Strings have no edges, only the any-change notifier.
        throw BackendError{ "internal: string change notifier with no any-change field" };
    }
    auto* snap = entry_alloca(str_slot_ty(), "chg.str");
    snap->setAlignment(llvm::Align(alignof(rt_string)));
    ++str_chg_open_;
    emit_str_init(snap);
    b_.CreateCall(RUNTIME_FN(rt_string_assign),
                  { snap, lv_string_ptr(lv, StringUse::Read),
                    alloc_site_global(SourceText{ .where = "<change notifier>" }, "string") });
    return snap;
}

void Backend::str_chg_after(const Guarded& lv, llvm::Value* snap) {
    if (snap == nullptr) {
        return;
    }
    --str_chg_open_;
    llvm::Value* changed =
      b_.CreateICmpNE(b_.CreateCall(RUNTIME_FN(rt_string_cmp), { snap, lv_string_ptr(lv, StringUse::Read) }), b_.getInt32(0));
    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* body = llvm::BasicBlock::Create(ctx_, "chgs.body", fn);
    auto* cont = llvm::BasicBlock::Create(ctx_, "chgs.cont", fn);
    b_.CreateCondBr(changed, body, cont);
    b_.SetInsertPoint(body);
    if (lv.ref_wake_fn != nullptr) {
        emit_ref_wake_call(lv.ref_wake_fn, lv.ref_wake_ctx, b_.getTrue(), b_.getFalse(), b_.getFalse());
    } else if (lv.chg != nullptr) {
        fire_prop_notifier(lv, Edge::Any);
    } else {
        // Table 9-2.
        lv.when_valid(b_, [&](const LValue& v) {
            CtxOverride ov(*this, v.vif_ctx, lvalue_ctx_anchor(v));
            service_signal_container_mutation(v.sig);
        });
    }
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    b_.CreateCall(RUNTIME_FN(rt_string_deinit), { snap });
}

void Backend::build_dynarr_temps() {
    dynarr_temp_list_.clear();
    dynarr_ret_.assign(ir_->inst_count(), nullptr);
    for (size_t k = 0; k < ir_->inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        if (ir_->tag(i) != Inst::Tag::Call && ir_->tag(i) != Inst::Tag::CallVirtual) {
            continue;
        }
        const Ref rty = mod_.function(call_func_id(i)).return_type;
        if (!is_handle_type(rty)) {
            continue;
        }
        auto* slot = handle_slot_ty(rty);
        auto* temp = b_.CreateAlloca(slot, nullptr, "handle.ret");
        temp->setAlignment(llvm::Align(8));
        b_.CreateStore(llvm::Constant::getNullValue(slot), temp); // empty handle
        // Registered while empty at a fixed address; paired with Remove in deinit_body_strings.
        emit_gc_container_roots(GcRootOp::Add, rty, temp, slot);
        dynarr_ret_[k] = temp;
        dynarr_temp_list_.push_back({ temp, rty });
    }
}

// Body-lifetime buffer because rt_queue_pop_* relocates the element and transfers ownership.
void Backend::build_agg_elem_temps() {
    agg_elem_temp_list_.clear();
    agg_elem_ret_.assign(ir_->inst_count(), nullptr);
    for (size_t k = 0; k < ir_->inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        if (ir_->tag(i) != Inst::Tag::QueuePopBack && ir_->tag(i) != Inst::Tag::QueuePopFront) {
            continue;
        }
        const DynElem e = dynarr_elem(ir_->payload(i).op_type.type);
        if (e.is_agg) {
            auto* temp = b_.CreateAlloca(e.agg_ty, nullptr, "q.pop.agg");
            emit_agg_proto_fill(temp, e);
            // Registered once at a fixed address; not re-registered at pop sites.
            emit_gc_container_roots(GcRootOp::Add, e.elem_type, temp, e.agg_ty);
            agg_elem_ret_[k] = temp;
            agg_elem_temp_list_.push_back({ temp, e.elem_type });
            continue;
        }
        if (e.is_handle) {
            auto* temp = b_.CreateAlloca(e.slot_ty, nullptr, "q.pop.handle");
            b_.CreateStore(llvm::Constant::getNullValue(e.slot_ty), temp);
            emit_gc_container_roots(GcRootOp::Add, e.elem_type, temp, e.slot_ty);
            agg_elem_ret_[k] = temp;
            agg_elem_temp_list_.push_back({ temp, e.elem_type });
        }
    }
    // Needs constructed leaves for emit_agg_deep_copy and exit-time release.
    for (size_t k = 0; k < ir_->inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        if (ir_->tag(i) != Inst::Tag::Call && ir_->tag(i) != Inst::Tag::CallVirtual) {
            continue;
        }
        const Ref ret = call_return_type(i);
        if (ret == Ref::Invalid || !is_agg_abi(ret) || !has_heap_leaf(ret)) {
            continue;
        }
        llvm::Type*    st   = agg_storage_ty(ret);
        auto*          temp = b_.CreateAlloca(st, nullptr, "call.agg.ret");
        const uint64_t size = env_->llmod.getDataLayout().getTypeAllocSize(st);
        b_.CreateMemCpy(temp, llvm::MaybeAlign(), agg_proto_global(ret), llvm::MaybeAlign(), b_.getInt64(size));
        emit_gc_container_roots(GcRootOp::Add, ret, temp, st);
        agg_elem_ret_[k] = temp;
        agg_elem_temp_list_.push_back({ temp, ret });
    }
}

// LRM 7.5.
void Backend::lower_dyn_array_new(Index i) {
    const auto&   p  = ir_->payload(i).op_extra;
    const auto    da = ir_->extra_data<DynArrayArg>(p.extra);
    // LRM 7.5.1. Sign-extend signed counts so negative counts are rejected instead of wrapping.
    llvm::Value* n = cast(must_of(da.arg), 64, true);
    emit_gc_container_barrier(lvalue_of(p.op));
    b_.CreateCall(RUNTIME_FN(rt_dynarr_new),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    elem_ops_global(da.array_type),
                    n,
                    alloc_site_global(loc_text(i), "dynamic array") });
}

void Backend::lower_dyn_array_new_init(Index i) {
    const auto&   p  = ir_->payload(i).op_extra;
    const auto    da = ir_->extra_data<DynArrayNewInitInfo>(p.extra);
    llvm::Value* n = cast(must_of(da.size), 64, true);
    // Plain `new[n]` adds no reference; `new[n](src)` copies elements in and needs a barrier.
    emit_gc_container_barrier(lvalue_of(p.op));
    b_.CreateCall(RUNTIME_FN(rt_dynarr_new_copy),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    elem_ops_global(da.array_type),
                    n,
                    lv_handle_ptr(lvalue_of(da.src), HandleUse::Read),
                    alloc_site_global(loc_text(i), "dynamic array") });
}

void Backend::lower_dyn_array_size(Index i) {
    llvm::Value* handle = lv_handle_ptr(lvalue_of(ir_->payload(i).op_type.op), HandleUse::Read);
    llvm::Value* len =
      b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(dynarr_slot_ty(), handle, 1));
    set_value(i, two_val(cast(len, 32, false)));
}

void Backend::lower_dyn_array_copy(Index i) {
    const auto& p  = ir_->payload(i).op_extra;
    const auto  da = ir_->extra_data<DynArrayArg>(p.extra);
    emit_gc_container_barrier(lvalue_of(p.op));
    b_.CreateCall(RUNTIME_FN(rt_dynarr_assign),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    lv_handle_ptr(lvalue_of(da.arg), HandleUse::Read),
                    elem_ops_global(da.array_type),
                    alloc_site_global(loc_text(i), "dynamic array") });
}

void Backend::lower_dyn_array_copy_queue(Index i) {
    const auto& p  = ir_->payload(i).op_extra;
    const auto  da = ir_->extra_data<DynArrayArg>(p.extra);
    // LRM 7.5.1.
    emit_gc_container_barrier(lvalue_of(p.op));
    b_.CreateCall(RUNTIME_FN(rt_dynarr_assign_queue),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    lv_handle_ptr(lvalue_of(da.arg), HandleUse::Read),
                    elem_ops_global(da.array_type),
                    alloc_site_global(loc_text(i), "dynamic array") });
}

// LRM 7.12.2.
void Backend::lower_dyn_array_reverse(Index i) {
    const auto& p = ir_->payload(i).op_type;
    b_.CreateCall(RUNTIME_FN(rt_dynarr_reverse),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate), elem_ops_global(p.type) });
}

void Backend::lower_dyn_array_sort(Index i, bool reversed) {
    const auto&    p = ir_->payload(i).op_type;
    const SortDesc d = dynarr_sort_desc(p.type);
    b_.CreateCall(RUNTIME_FN(rt_dynarr_sort),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    elem_ops_global(p.type),
                    b_.getInt32(d.kind),
                    b_.getInt32(d.width),
                    b_.getInt32(reversed ? 1 : 0) });
}

void Backend::lower_dyn_array_shuffle(Index i) {
    const auto& p = ir_->payload(i).op_type;
    // rng_slot_ is non-null in every body.
    assert(rng_slot_ != nullptr && "shuffle needs an RNG");
    b_.CreateCall(RUNTIME_FN(rt_dynarr_shuffle),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate), elem_ops_global(p.type), rng_slot_ });
}

// LRM 7.4.5. `base` is advanced to the element itself (agg_slot_ptr ignores `elem_idx`).
LValue Backend::dyn_agg_elem_lvalue(const LValueInfo& container,
                                    const DynElem&    e,
                                    llvm::Value*      data,
                                    llvm::Value*      slot_index) {
    LValue sel;
    sel.base = b_.CreateInBoundsGEP(b_.getInt8Ty(), data, b_.CreateMul(slot_index, b_.getInt64(dynarr_stride(e))));
    if (e.is_handle) {
        sel.is_handle   = true;
        sel.handle_type = e.elem_type;
        sel.slot_ty     = e.slot_ty;
    } else {
        sel.is_agg  = true;
        sel.root_ty = e.agg_ty;
    }
    sel.is_signal     = container.is_signal;
    sel.sig           = container.sig;
    sel.bounds_checks = container.bounds_checks;
    carry_gc_place(sel, container);
    return sel;
}

Guarded Backend::element_select(const LValue& el, const LValueInfo& named, Index at, Index idx_expr,
                                llvm::Value* inrange, llvm::Value* unknown, llvm::Value* extent) {
    Guarded g(el);
    g.require(b_, inrange);
    add_elem_bounds_check(g, at, named, idx_expr, inrange, unknown, extent);
    return g;
}

LValue Backend::elem_scratch_lvalue(llvm::Value* ptr, const DynElem& e) {
    LValue lv;
    lv.base        = ptr;
    lv.slot_ty     = e.slot_ty;
    lv.has_z       = e.has_z;
    lv.four_state  = e.four_state;
    lv.array_ty    = llvm::ArrayType::get(e.slot_ty, 0);
    lv.elem_idx    = b_.getInt32(0);
    lv.store_width = e.width;
    lv.bit_off     = b_.getInt64(0);
    lv.width       = e.width;
    lv.is_signal   = false;
    return lv;
}

llvm::Constant* Backend::elem_default_const(const DynElem& e) {
    llvm::Constant*              mm = e.four_state ? x_mm(e.width) : zero(e.width);
    std::vector<llvm::Constant*> fields{ mm };
    if (e.has_z) {
        fields.push_back(zero(e.width));
    }
    return llvm::ConstantStruct::get(e.slot_ty, fields);
}

// LRM 7.10.2.
void Backend::lower_queue_size(Index i) {
    llvm::Value* handle = lv_handle_ptr(lvalue_of(ir_->payload(i).op_type.op), HandleUse::Read);
    llvm::Value* len =
      b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 2));
    set_value(i, two_val(cast(len, 32, false)));
}

void Backend::lower_queue_push(Index i, bool front) {
    const auto&   p     = ir_->payload(i).op_extra;
    const auto    qa    = ir_->extra_data<QueueArg>(p.extra);
    const DynElem e     = dynarr_elem(qa.queue_type);
    llvm::Value*  ops   = elem_ops_global(qa.queue_type);
    const uint64_t bound_v = std::get<Type>(mod_.pool.get(qa.queue_type)).left;
    llvm::Value*  bound = queue_bound_of(lvalue_of(p.op), bound_v);
    // Write barrier goes on the owning object (the container ABI carries no owner identity).
    // Only ops that add a reference are instrumented; relocations change no reference.
    emit_gc_container_barrier(lvalue_of(p.op));
    if (e.is_string) {
        queue_engine_call(front ? RUNTIME_FN(rt_queue_push_front) : RUNTIME_FN(rt_queue_push_back),
                          { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                            ops,
                            bound,
                            str_of(qa.arg),
                            alloc_site_global(loc_text(i), "queue", queue_site_name(lvalue_of(p.op), bound_v)) });
        return;
    }
    if (e.is_agg || e.is_handle) {
        llvm::Value* src = e.is_agg ? agg_read_ptr(lvalue_of(qa.arg), e.elem_type)
                                    : lv_handle_ptr(lvalue_of(qa.arg), HandleUse::Read);
        queue_engine_call(front ? RUNTIME_FN(rt_queue_push_front) : RUNTIME_FN(rt_queue_push_back),
                          { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                            ops,
                            bound,
                            src,
                            alloc_site_global(loc_text(i), "queue", queue_site_name(lvalue_of(p.op), bound_v)) });
        return;
    }
    auto* scratch = entry_alloca(e.slot_ty, "q.elem");
    lower_store(elem_scratch_lvalue(scratch, e), value_of(qa.arg));
    queue_engine_call(front ? RUNTIME_FN(rt_queue_push_front) : RUNTIME_FN(rt_queue_push_back),
                      { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                        ops,
                        bound,
                        scratch,
                        alloc_site_global(loc_text(i), "queue", queue_site_name(lvalue_of(p.op), bound_v)) });
}

void Backend::lower_queue_pop(Index i, bool front) {
    const auto&   p      = ir_->payload(i).op_type;
    const DynElem e      = dynarr_elem(p.type);
    llvm::Value*  ops    = elem_ops_global(p.type);
    const Guarded& qlv   = lvalue_of(p.op);
    llvm::Value*  handle = lv_handle_ptr(qlv, HandleUse::Mutate);
    emit_empty_pop_bounds_check(i, handle, qlv);
    if (e.is_string) {
        // LRM Table 7-1.
        llvm::Value* out = str_of(i);
        b_.CreateCall(RUNTIME_FN(rt_string_deinit), { out });
        emit_str_init(out);
        queue_engine_call(front ? RUNTIME_FN(rt_queue_pop_front) : RUNTIME_FN(rt_queue_pop_back), { handle, ops, out });
        return;
    }
    if (e.is_agg) {
        // LRM Table 7-1. Release previous contents before reusing the buffer; restore default for empty pops.
        llvm::Value* out = agg_elem_ret_[static_cast<uint32_t>(i)];
        if (has_heap_leaf(e.elem_type)) {
            std::vector<llvm::Value*> path;
            emit_agg_deinit(e.elem_type, out, path, e.agg_ty);
        }
        emit_agg_proto_fill(out, e);
        queue_engine_call(front ? RUNTIME_FN(rt_queue_pop_front) : RUNTIME_FN(rt_queue_pop_back), { handle, ops, out });
        LValue lv{};
        lv.base    = out;
        lv.root_ty = e.agg_ty;
        lv.is_agg  = true;
        set_lvalue(i, lv);
        return;
    }
    if (e.is_handle) {
        // LRM Table 7-1.
        llvm::Value* out = agg_elem_ret_[static_cast<uint32_t>(i)];
        emit_handle_delete(out, e.elem_type);
        queue_engine_call(front ? RUNTIME_FN(rt_queue_pop_front) : RUNTIME_FN(rt_queue_pop_back), { handle, ops, out });
        LValue lv{};
        lv.base        = out;
        lv.slot_ty     = e.slot_ty;
        lv.is_handle   = true;
        lv.handle_type = e.elem_type;
        set_lvalue(i, lv);
        return;
    }
    auto* scratch = entry_alloca(e.slot_ty, "q.elem");
    b_.CreateStore(elem_default_const(e), scratch);
    queue_engine_call(front ? RUNTIME_FN(rt_queue_pop_front) : RUNTIME_FN(rt_queue_pop_back), { handle, ops, scratch });
    Plane         v = lower_load(elem_scratch_lvalue(scratch, e));
    const ValueType t = type_of(i);
    if (t.is_real) {
        v = real_plane(planes_to_real(v, t.width));
    }
    set_value(i, v);
}

void Backend::lower_queue_insert(Index i) {
    const auto&   p     = ir_->payload(i).op_extra;
    const auto    qi    = ir_->extra_data<QueueInsertInfo>(p.extra);
    const DynElem e     = dynarr_elem(qi.queue_type);
    llvm::Value*  ops   = elem_ops_global(qi.queue_type);
    llvm::Value*  idx   = cast(must_of(qi.idx), 64, false);
    const uint64_t bound_v = std::get<Type>(mod_.pool.get(qi.queue_type)).left;
    const Guarded& qlv  = lvalue_of(p.op);
    llvm::Value*  bound = queue_bound_of(qlv, bound_v);
    llvm::Value*  handle = lv_handle_ptr(qlv, HandleUse::Mutate);
    emit_gc_container_barrier(qlv);
    // Inserting at `size` is an append, so `[0, size]` is legal.
    emit_queue_bounds_check(i, handle, qi.idx, qlv, /*allow_append=*/true);
    if (e.is_string) {
        queue_engine_call(RUNTIME_FN(rt_queue_insert), { handle, ops, bound, idx, str_of(qi.val),
                                               alloc_site_global(loc_text(i), "queue", queue_site_name(qlv, bound_v)) });
        return;
    }
    if (e.is_agg || e.is_handle) {
        llvm::Value* src = e.is_agg ? agg_read_ptr(lvalue_of(qi.val), e.elem_type)
                                    : lv_handle_ptr(lvalue_of(qi.val), HandleUse::Read);
        queue_engine_call(RUNTIME_FN(rt_queue_insert),
                          { handle, ops, bound, idx, src, alloc_site_global(loc_text(i), "queue", queue_site_name(qlv, bound_v)) });
        return;
    }
    auto* scratch = entry_alloca(e.slot_ty, "q.elem");
    lower_store(elem_scratch_lvalue(scratch, e), value_of(qi.val));
    queue_engine_call(RUNTIME_FN(rt_queue_insert),
                      { handle, ops, bound, idx, scratch, alloc_site_global(loc_text(i), "queue", queue_site_name(qlv, bound_v)) });
}

void Backend::lower_queue_delete_idx(Index i) {
    const auto&   p      = ir_->payload(i).op_extra;
    const auto    qa     = ir_->extra_data<QueueArg>(p.extra);
    llvm::Value*  idx    = cast(must_of(qa.arg), 64, false);
    const Guarded& qlv   = lvalue_of(p.op);
    llvm::Value*  handle = lv_handle_ptr(qlv, HandleUse::Mutate);
    emit_queue_bounds_check(i, handle, qa.arg, qlv, /*allow_append=*/false);
    queue_engine_call(RUNTIME_FN(rt_queue_delete_idx), { handle, elem_ops_global(qa.queue_type), idx });
}

void Backend::lower_queue_delete_all(Index i) {
    const auto& p = ir_->payload(i).op_type;
    emit_handle_delete(lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate), p.type);
}

void Backend::lower_queue_copy(Index i) {
    const auto& p  = ir_->payload(i).op_extra;
    const auto  qa = ir_->extra_data<QueueArg>(p.extra);
    emit_gc_container_barrier(lvalue_of(p.op));
    const uint64_t bound = std::get<Type>(mod_.pool.get(qa.queue_type)).left;
    b_.CreateCall(RUNTIME_FN(rt_queue_assign),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    lv_handle_ptr(lvalue_of(qa.arg), HandleUse::Read),
                    elem_ops_global(qa.queue_type),
                    queue_bound_of(lvalue_of(p.op), bound),
                    alloc_site_global(loc_text(i), "queue", queue_site_name(lvalue_of(p.op), bound)) });
}

void Backend::lower_queue_copy_dynarr(Index i) {
    const auto& p  = ir_->payload(i).op_extra;
    const auto  qa = ir_->extra_data<QueueArg>(p.extra);
    emit_gc_container_barrier(lvalue_of(p.op));
    const uint64_t bound = std::get<Type>(mod_.pool.get(qa.queue_type)).left;
    b_.CreateCall(RUNTIME_FN(rt_queue_assign_dynarr),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    lv_handle_ptr(lvalue_of(qa.arg), HandleUse::Read),
                    elem_ops_global(qa.queue_type),
                    queue_bound_of(lvalue_of(p.op), bound),
                    alloc_site_global(loc_text(i), "queue", queue_site_name(lvalue_of(p.op), bound)) });
}

void Backend::lower_queue_append_range(Index i) {
    const auto& p     = ir_->payload(i).op_extra;
    const auto  qs    = ir_->extra_data<QueueSliceInfo>(p.extra);
    const uint64_t bound_v = std::get<Type>(mod_.pool.get(qs.queue_type)).left;
    llvm::Value* bound = queue_bound_of(lvalue_of(p.op), bound_v);
    // LRM 7.10.1. An x or z bound makes the slice empty.
    llvm::Value* lo = select_index(value_of(qs.lo), type_of(qs.lo));
    llvm::Value* hi = select_index(value_of(qs.hi), type_of(qs.hi));
    llvm::Value* bad = b_.CreateOr(any_unknown(qs.lo), any_unknown(qs.hi));
    lo               = b_.CreateSelect(bad, b_.getInt64(1), lo);
    hi               = b_.CreateSelect(bad, b_.getInt64(0), hi);
    emit_gc_container_barrier(lvalue_of(p.op));
    queue_engine_call(RUNTIME_FN(rt_queue_append_range),
                      { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                        lv_handle_ptr(lvalue_of(qs.src), HandleUse::Read),
                        elem_ops_global(qs.queue_type),
                        bound,
                        lo,
                        hi,
                        alloc_site_global(loc_text(i), "queue", queue_site_name(lvalue_of(p.op), bound_v)) });
}

// LRM 7.12.2.
void Backend::lower_queue_reverse(Index i) {
    const auto& p = ir_->payload(i).op_type;
    b_.CreateCall(RUNTIME_FN(rt_queue_reverse),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate), elem_ops_global(p.type) });
}

void Backend::lower_queue_sort(Index i, bool reversed) {
    const auto&    p = ir_->payload(i).op_type;
    const SortDesc d = dynarr_sort_desc(p.type);
    b_.CreateCall(RUNTIME_FN(rt_queue_sort),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate),
                    elem_ops_global(p.type),
                    b_.getInt32(d.kind),
                    b_.getInt32(d.width),
                    b_.getInt32(reversed ? 1 : 0) });
}

void Backend::lower_queue_shuffle(Index i) {
    const auto& p = ir_->payload(i).op_type;
    assert(rng_slot_ != nullptr && "shuffle needs an RNG");
    b_.CreateCall(RUNTIME_FN(rt_queue_shuffle),
                  { lv_handle_ptr(lvalue_of(p.op), HandleUse::Mutate), elem_ops_global(p.type), rng_slot_ });
}

std::pair<llvm::Value*, llvm::Value*> Backend::container_len_base(llvm::Value* handle, Ref type) {
    if (is_queue_type(type)) {
        return { b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 2)),
                 b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 0)) };
    }
    return { b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(dynarr_slot_ty(), handle, 1)),
             b_.CreateLoad(raw_ptr_ty(), b_.CreateStructGEP(dynarr_slot_ty(), handle, 0)) };
}

// Requires `idx < len <= cap`. No nuw/nsw so out-of-range results stay defined.
llvm::Value* Backend::queue_ring_slot(llvm::Value* head, llvm::Value* idx, llvm::Value* cap) {
    llvm::Value* sum = b_.CreateAdd(head, idx);
    return b_.CreateSelect(b_.CreateICmpUGE(sum, cap), b_.CreateSub(sum, cap), sum);
}

LValue Backend::container_elem_lvalue(llvm::Value*   handle,
                                      llvm::Value*   data,
                                      Ref            type,
                                      const DynElem& e,
                                      llvm::Value*   idx) {
    llvm::Value* phys = idx;
    if (is_queue_type(type)) {
        llvm::Value* head = b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 1));
        llvm::Value* cap  = b_.CreateLoad(b_.getInt64Ty(), b_.CreateStructGEP(queue_slot_ty(), handle, 3));
        phys              = queue_ring_slot(head, idx, cap);
    }
    if (e.is_agg || e.is_handle) {
        return dyn_agg_elem_lvalue(LValueInfo{}, e, data, phys);
    }
    LValue el;
    el.base        = data;
    el.slot_ty     = e.slot_ty;
    el.has_z       = e.has_z;
    el.four_state  = e.four_state;
    el.array_ty    = llvm::ArrayType::get(e.slot_ty, 0);
    el.elem_idx    = cast(phys, 32, false);
    el.store_width = e.width;
    el.bit_off     = b_.getInt64(0);
    el.width       = e.width;
    return el;
}

// Always linear (no ring wrap), even when the destination key leaf is a queue.
LValue Backend::tmp_elem_lvalue(llvm::Value* data, const DynElem& e, llvm::Value* idx) {
    if (e.is_agg || e.is_handle) {
        return dyn_agg_elem_lvalue(LValueInfo{}, e, data, idx);
    }
    LValue el;
    el.base        = data;
    el.slot_ty     = e.slot_ty;
    el.has_z       = e.has_z;
    el.four_state  = e.four_state;
    el.array_ty    = llvm::ArrayType::get(e.slot_ty, 0);
    el.elem_idx    = cast(idx, 32, false);
    el.store_width = e.width;
    el.bit_off     = b_.getInt64(0);
    el.width       = e.width;
    return el;
}

// LRM 11.4.5, 7.10.
Plane Backend::emit_container_eq_loop(const Guarded& lhs, const Guarded& rhs, Ref type, const DynElem& e,
                                      AggEqMode mode) {
    llvm::Value* ha      = lv_handle_ptr(lhs, HandleUse::Read);
    llvm::Value* hb      = lv_handle_ptr(rhs, HandleUse::Read);
    const auto [la, ba]  = container_len_base(ha, type);
    const auto [lb, bb]  = container_len_base(hb, type);
    llvm::Value* size_eq = b_.CreateICmpEQ(la, lb);

    auto* i1   = b_.getInt1Ty();
    auto* must = entry_alloca(i1, "ceq.must");
    auto* may  = entry_alloca(i1, "ceq.may");
    auto* idx  = entry_alloca(b_.getInt64Ty(), "ceq.idx");
    b_.CreateStore(size_eq, must);
    b_.CreateStore(size_eq, may);
    b_.CreateStore(b_.getInt64(0), idx);

    auto* fn   = b_.GetInsertBlock()->getParent();
    auto* head = llvm::BasicBlock::Create(ctx_, "ceq.head", fn);
    auto* body = llvm::BasicBlock::Create(ctx_, "ceq.body", fn);
    auto* done = llvm::BasicBlock::Create(ctx_, "ceq.done", fn);
    b_.CreateCondBr(size_eq, head, done);

    b_.SetInsertPoint(head);
    llvm::Value* i = b_.CreateLoad(b_.getInt64Ty(), idx);
    b_.CreateCondBr(b_.CreateICmpULT(i, la), body, done);

    b_.SetInsertPoint(body);
    llvm::Value* k    = b_.CreateLoad(b_.getInt64Ty(), idx);
    const Plane  e_eq = lower_agg_eq(
      container_elem_lvalue(ha, ba, type, e, k), container_elem_lvalue(hb, bb, type, e, k), e.elem_type, mode);
    const Plane acc = lower_logical(Inst::Tag::Land, bit_plane(b_.CreateLoad(i1, must), b_.CreateLoad(i1, may)), true,
                                    e_eq, agg_eq_four(e.elem_type, mode));
    b_.CreateStore(b_.CreateTrunc(must_of(acc, true), i1), must);
    b_.CreateStore(b_.CreateTrunc(may_of(acc, true), i1), may);
    b_.CreateStore(b_.CreateAdd(k, b_.getInt64(1)), idx);
    b_.CreateBr(head);

    b_.SetInsertPoint(done);
    return bit_plane(b_.CreateLoad(i1, must), b_.CreateLoad(i1, may));
}

} // namespace clotho::ir::backend
