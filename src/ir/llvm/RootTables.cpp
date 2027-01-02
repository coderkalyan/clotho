
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

namespace {

constexpr uint32_t kSeedFlag      = 1; // set the group's wake word before it is queued
constexpr uint32_t kSeedRingShift = 1; // the ring it is queued on, two bits (SeedRing)
constexpr uint32_t kSeedRingMask  = 3;
constexpr uint32_t kSeedLate      = 8;  // queued after every other group, not in its turn
constexpr uint32_t kSeedTag       = 16; // its subscription carries the reactive continuous tag

enum SeedRing : uint32_t { RingNone, RingActive, RingReactive, RingCont };

} // namespace

void DesignEmitter::fill_instance_records(const std::vector<llvm::Function*>& procs) {
    auto* const ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto* const null   = llvm::ConstantPointerNull::get(ptr_ty);
    for (const SchedGroup& sg : sched_state_.sched) {
        const uint32_t ua = sched_state_.group_unit_anchor[sg.rows.front()];
        if (sg.thunk && sg.rows.size() == 1 && ua != SignalSlot::no_anchor) {
            ensure_ctx(ua);
        }
    }
    // Ensure owner records exist before filling bindings.
    for (bool grew = true; grew;) {
        grew = false;
        for (uint32_t a = 0; a < tree_.size(); ++a) {
            if (record_gvs_[a] == nullptr) {
                continue;
            }
            const auto& [signals, functions] = used_imports_[a];
            for (uint32_t k = 0; k < signals.size(); ++k) {
                const SignalSlot& s = slot_of(tree_[a].externs[k]);
                if (signals[k] != 0 && s.anchor != SignalSlot::no_anchor && record_gvs_[s.anchor] == nullptr) {
                    ensure_ctx(s.anchor);
                    grew = true;
                }
            }
            for (uint32_t k = 0; k < functions.size(); ++k) {
                const uint32_t owner = subroutine_anchor(mod_.function(tree_[a].decl.fn_externs[k]));
                if (functions[k] != 0 && owner != SignalSlot::no_anchor && record_gvs_[owner] == nullptr) {
                    ensure_ctx(owner);
                    grew = true;
                }
            }
        }
    }

    // The instances whose members a handle reaches in another one, and those.
    for (uint32_t k = 0; k < mod_.vif_slots.size(); ++k) {
        if (member_field_[k] == no_member) {
            continue;
        }
        for (const VifSlot::Target& t : mod_.vif_slots[k].targets) {
            const uint32_t    at = tree_.of_scope(t.scope);
            const SignalSlot& s  = slot_of(t.signal);
            if (at != InstanceTree::none && record_gvs_[at] != nullptr) {
                if (s.anchor != SignalSlot::no_anchor) {
                    ensure_ctx(s.anchor);
                }
                port_address(s);
            }
        }
    }

    struct Record {
        std::vector<llvm::Constant*>              fields;
        std::vector<std::vector<llvm::Constant*>> ports;
    };
    std::vector<Record> records(tree_.size());
    for (uint32_t ai = 0; ai < tree_.size(); ++ai) {
        if (record_gvs_[ai] == nullptr) {
            continue;
        }
        Record& r = records[ai];
        for (llvm::Type* const field : record_ty(ai)->elements()) {
            r.fields.push_back(llvm::Constant::getNullValue(field));
        }
        for (const uint32_t layout : record_layout(ai).ports()) {
            auto* const pty  = record_tys_.ports[layout];
            auto&       port = r.ports.emplace_back();
            for (uint32_t e = 0; e < pty->getNumElements(); ++e) {
                port.push_back(llvm::Constant::getNullValue(pty->getElementType(e)));
            }
        }
    }
    const auto set_field = [&](uint32_t ai, uint32_t field, llvm::Constant* v) {
        assert(records[ai].fields[field]->getType() == v->getType() && "a record field takes a value of its own type");
        records[ai].fields[field] = v;
    };
    const auto set = [&](uint32_t ai, RecordPart part, uint32_t k, llvm::Constant* v) {
        set_field(ai, record_layout(ai).field(part, k), v);
    };
    const auto set_port = [&](uint32_t ai, uint32_t rank, uint32_t elem, llvm::Constant* v) {
        assert(records[ai].ports[rank][elem]->getType() == v->getType() && "a port element takes a value of its own type");
        records[ai].ports[rank][elem] = v;
    };
    const auto gep   = [&](llvm::Type* ty, llvm::Constant* base, std::initializer_list<uint32_t> idx) {
        std::vector<llvm::Constant*> v;
        for (const uint32_t i : idx) {
            v.push_back(b_.getInt32(i));
        }
        return llvm::ConstantExpr::getInBoundsGetElementPtr(ty, base, v);
    };

    // LRM 25.9. Each instance a handle can name has its own body of each method, or, of a
    // context import, its own scope.
    for (uint32_t m = 0; m < mod_.vif_methods.size(); ++m) {
        for (const FunctionId f : mod_.vif_methods[m]) {
            const Function& fn = mod_.function(f);
            const uint32_t  ai = subroutine_anchor(fn);
            if (record_gvs_[ai] == nullptr) {
                continue;
            }
            if (!fn.is_dpi) {
                set(ai, RecordPart::IfaceMethod, method_fields_[m], sym(fn_decls_[static_cast<uint32_t>(f)]));
            } else if (fn.dpi_context) {
                set(ai,
                    RecordPart::IfaceMethod,
                    method_fields_[m],
                    llvm::ConstantExpr::getIntToPtr(b_.getInt32(dpi_scope_of(fn, fn.dpi_scope)), ptr_ty));
            }
        }
    }

    // The cells of the port of `sj`, handed to `put`.
    const auto fill_port = [&](Signal sj, llvm::function_ref<void(uint32_t, llvm::Constant*)> put) {
        const auto        si    = static_cast<uint32_t>(sj);
        const SignalSlot& s     = slots_[si];
        const PortLayout* pl    = port_of(s);
        const bool        canon = full_port(sj);
        for (uint32_t f = 0; f < kIdFamilies; ++f) {
            if (pl->id[f] != no_port_elem && id_val_[si][f] != no_id) {
                put(pl->id[f], b_.getInt32(id_val_[si][f]));
            } else if (pl->id[f] != no_port_elem && canon) {
                put(pl->id[f], b_.getInt32(no_id));
            }
        }
        if (pl->vcd != no_port_elem && vcd_index_[si] >= 0) {
            put(pl->vcd, b_.getInt32(static_cast<uint32_t>(vcd_index_[si])));
        } else if (pl->vcd != no_port_elem && canon) {
            put(pl->vcd, b_.getInt32(~0u));
        }
        if (pl->card != no_port_elem && queries_->reaches_class_handle(s.ir_type)) {
            const StateRegion& region = region_of(s.anchor);
            const uint64_t     card =
              region.fields.offset(region.cards) + (region.fields.offset(s.field) >> kGcCardShift);
            put(pl->card,
                llvm::ConstantExpr::getInBoundsGetElementPtr(b_.getInt8Ty(), sym(state_gv(s.anchor)), b_.getInt64(card)));
        }
        if (pl->flag != no_port_elem && s.cflag_base != StateLayout::none) {
            const StateRegion& region = region_of(s.anchor);
            put(pl->flag,
                llvm::ConstantExpr::getInBoundsGetElementPtr(
                  b_.getInt8Ty(), sym(state_gv(s.anchor)), b_.getInt64(region.fields.offset(region.flags) + s.cflag_base)));
        }
        if (pl->mask != no_port_elem) {
            const uint32_t mask = wake_mask(si);
            assert((mask & ~pl->need) == 0 && (pl->all & ~mask) == 0 &&
                   "an instance's wake mask lies within its port's joined bits");
            put(pl->mask, b_.getInt32(mask));
        }
        if (s.sh_count != 0 && pl->n_shadow != 0) {
            llvm::StructType* const     ty = s.anchor == SignalSlot::no_anchor ? shadow_ty_ : shadows_[s.anchor].ty;
            llvm::GlobalVariable* const gv = s.anchor == SignalSlot::no_anchor ? shadow_global_ : shadows_[s.anchor].gv;
            for (uint32_t k = 0; k < s.sh_count && k < pl->n_shadow; ++k) {
                put(pl->shadow + k, gep(ty, sym(gv), { 0, s.sh_first + k }));
            }
        }
        for (uint32_t e = 0; e < 3; ++e) {
            if (pl->sta[e] != no_port_elem) {
                put(pl->sta[e], gep(sched_state_.sta_table_gv->getValueType(), sym(sched_state_.sta_table_gv), { 0, sched_state_.sta_list[si][e] }));
            }
            if (pl->dyn[e].base != no_port_elem && sched_state_.wait_dyn_gv[si][e] != nullptr) {
                put(pl->dyn[e].base, sym(sched_state_.wait_dyn_gv[si][e]));
                put(pl->dyn[e].len, sym(sched_state_.wait_dyn_len_gv[si][e]));
                put(pl->dyn[e].cap, b_.getInt32(static_cast<uint32_t>(sched_state_.wait_dyn_ty[si][e]->getNumElements())));
            }
            if (pl->vif[e] != no_port_elem && layout_->head(sj, e) != StateLayout::none) {
                llvm::StructType* const ty = state_ty(s.anchor);
                put(pl->vif[e], gep(ty, sym(state_gv(s.anchor)), { 0, element_of(ty, layout_->head(sj, e)) }));
            }
        }
    };

    for (uint32_t k = 0; k < mod_.vif_slots.size(); ++k) {
        if (member_field_[k] == no_member) {
            continue;
        }
        for (const VifSlot::Target& t : mod_.vif_slots[k].targets) {
            const uint32_t at = tree_.of_scope(t.scope);
            if (at == InstanceTree::none || record_gvs_[at] == nullptr) {
                continue;
            }
            const SignalSlot& s = slot_of(t.signal);
            const auto        put = [&](BindField f, llvm::Constant* v) {
                set(at, RecordPart::MemberBind, bind_field(member_field_[k], f), v);
            };
            put(BindField::Storage, storage_address(s));
            put(BindField::Record,
                s.anchor != SignalSlot::no_anchor ? static_cast<llvm::Constant*>(sym(record_gvs_[s.anchor])) : null);
            put(BindField::Port, port_address(s));
        }
    }

    for (uint32_t ai = 0; ai < tree_.size(); ++ai) {
        if (record_gvs_[ai] == nullptr) {
            continue;
        }
        const Instance& inst   = tree_[ai];
        const Shadow&   shadow = shadows_[ai];
        set(ai, RecordPart::State, 0, sym(state_gvs_[ai]));
        if (shadow.ty != nullptr) {
            set(ai, RecordPart::Shadow, 0, sym(shadow.gv));
        }
        if (first_vcd_[ai] >= 0) {
            set(ai, RecordPart::FirstDump, 0, b_.getInt32(static_cast<uint32_t>(first_vcd_[ai])));
        }
        set(ai, RecordPart::Name, 0, sym(inst_path_global(ai)));
        for (uint32_t k = 0; k < inst.decl.disable_locals.size(); ++k) {
            set(ai, RecordPart::Disable, k, b_.getInt32(inst.decl.disable_locals[k]));
        }
        for (uint32_t k = 0; k < inst.decl.cover_locals.size(); ++k) {
            set(ai, RecordPart::Cover, k, b_.getInt32(inst.decl.cover_locals[k]));
        }
        for (uint32_t k = 0; k < inst.expects.size(); ++k) {
            set(ai, RecordPart::Expect, k, sym(expect_queue(inst.expects[k])));
        }
        for (uint32_t k = 0; k < inst.dpi_context_imports.size(); ++k) {
            const Function& fn = mod_.function(inst.dpi_context_imports[k]);
            set(ai, RecordPart::DpiScope, k, b_.getInt32(dpi_scope_of(fn, fn.dpi_scope)));
        }
        const auto& [signals, functions] = used_imports_[ai];
        for (uint32_t k = 0; k < signals.size(); ++k) {
            if (signals[k] == 0) {
                continue;
            }
            const SignalSlot& s = slot_of(inst.externs[k]);
            set(ai, RecordPart::Bind, bind_field(k, BindField::Storage), storage_address(s));
            set(ai,
                RecordPart::Bind,
                bind_field(k, BindField::Record),
                s.anchor != SignalSlot::no_anchor ? static_cast<llvm::Constant*>(sym(record_gvs_[s.anchor])) : null);
            set(ai, RecordPart::Bind, bind_field(k, BindField::Port), port_of(s) != nullptr ? port_address(s) : null);
        }
        for (uint32_t k = 0; k < functions.size(); ++k) {
            if (functions[k] == 0) {
                continue;
            }
            const uint32_t owner = subroutine_anchor(mod_.function(inst.decl.fn_externs[k]));
            set(ai, RecordPart::FunctionRecord, k, sym(record_gvs_[owner]));
        }
        for (const Signal sj : anchor_signals_[ai]) {
            if (sj == Signal{ ~0u } || port_of(slot_of(sj)) == nullptr) {
                continue;
            }
            const uint32_t rank = ports_->position(sj);
            fill_port(sj, [&](uint32_t elem, llvm::Constant* v) { set_port(ai, rank, elem, v); });
        }
    }
    // A signal of no instance that a handle reaches has its port in a global of its own.
    for (const auto& [si, port] : root_ports_) {
        llvm::StructType* const     ty = llvm::cast<llvm::StructType>(port->getValueType());
        std::vector<llvm::Constant*> cells;
        for (llvm::Type* const t : ty->elements()) {
            cells.push_back(llvm::Constant::getNullValue(t));
        }
        fill_port(Signal{ si }, [&](uint32_t elem, llvm::Constant* v) { cells[elem] = v; });
        port->setInitializer(llvm::ConstantStruct::get(ty, cells));
    }
    for (const auto& [aid, field, first_id] : ctx_blk_fills_) {
        assert(record_gvs_[aid] != nullptr && "a block id is filled into a record that exists");
        set_field(aid, field, b_.getInt32(first_id));
    }
    for (uint32_t k = 0; k < mod_.processes().size(); ++k) {
        const uint32_t pa = sched_state_.proc_sched_anchor[k];
        if (pa != SignalSlot::no_anchor && record_gvs_[pa] != nullptr &&
            record_layout(pa).count(RecordPart::ProcessIndex) != 0) {
            set(pa, RecordPart::ProcessIndex, sched_state_.proc_sched_ord[k], b_.getInt32(k));
        }
    }
    for (uint32_t inst = 0; inst < sched_state_.program_inst_procs.size(); ++inst) {
        const uint32_t pa = program_inst_anchor(inst);
        if (pa != SignalSlot::no_anchor && record_gvs_[pa] != nullptr) {
            set(pa, RecordPart::Program, 0, b_.getInt32(inst));
        }
    }
    for (uint32_t ai = 0; ai < tree_.size(); ++ai) {
        if (record_gvs_[ai] != nullptr) {
            set(ai, RecordPart::WakeBase, 0, b_.getInt32(sched_state_.wake_base[ai]));
        }
    }
    auto* const                  wty = wake_ty();
    auto* const                  word0 = llvm::ConstantInt::get(sched_word_ty(), 0);
    std::vector<llvm::Constant*> slots(sched_state_.n_wake, llvm::ConstantAggregateZero::get(wty));
    for (uint32_t g = 0; g < procs.size(); ++g) {
        if (!sched_state_.sched[g].thunk) {
            continue;
        }
        const uint32_t  row = sched_state_.sched[g].rows.front();
        const uint32_t  ua  = sched_state_.group_unit_anchor[row];
        llvm::Constant* rec = null;
        if (sched_state_.sched[g].rows.size() == 1 && ua != SignalSlot::no_anchor) {
            assert(record_gvs_[ua] != nullptr && "a unit entry's record exists: its rows address it");
            rec = sym(record_gvs_[ua]);
        }
        slots[sched_state_.wake_slot[sched_state_.sched[g].front]] = llvm::ConstantStruct::get(wty, { word0, null, sym(procs[g]), rec });
    }
    sched_state_.wake_gv->setInitializer(llvm::ConstantArray::get(llvm::cast<llvm::ArrayType>(sched_state_.wake_gv->getValueType()), slots));
    if (config_.tier_up_after.has_value()) {
        auto* const ty  = llvm::StructType::get(ctx_, { llvm::PointerType::getUnqual(ctx_), b_.getInt64Ty() });
        auto* const tab = new llvm::GlobalVariable(root_env_.llmod,
                                                   ty,
                                                   true,
                                                   llvm::GlobalValue::ExternalLinkage,
                                                   llvm::ConstantStruct::get(ty, { sched_state_.wake_gv, b_.getInt64(sched_state_.n_wake) }),
                                                   kSwapWakeSymbol);
        tab->setDSOLocal(true);
    }
    for (uint32_t si = 0; si < sched_state_.sta_list.size(); ++si) {
        for (uint32_t e = 0; e < 3; ++e) {
            assert((sched_state_.sta_list[si][e] == 0 || sched_state_.sta_next[si][e] == sched_state_.sta_table[sched_state_.sta_list[si][e]]) &&
                   "every entry of a static list is a planned subscription");
        }
    }
    {
        std::vector<llvm::Constant*> words;
        words.reserve(sched_state_.sta_table.size());
        for (const uint64_t w : sched_state_.sta_table) {
            words.push_back(llvm::ConstantInt::get(sta_word_ty(), w));
        }
        sched_state_.sta_table_gv->setInitializer(
          llvm::ConstantArray::get(llvm::cast<llvm::ArrayType>(sched_state_.sta_table_gv->getValueType()), words));
    }
    for (uint32_t ai = 0; ai < tree_.size(); ++ai) {
        if (record_gvs_[ai] == nullptr) {
            continue;
        }
        Record&             r      = records[ai];
        const RecordLayout& layout = record_layout(ai);
        for (uint32_t p = 0; p < layout.ports().size(); ++p) {
            r.fields[layout.field(RecordPart::Port, p)] =
              llvm::ConstantStruct::get(record_tys_.ports[layout.ports()[p]], r.ports[p]);
        }
        record_gvs_[ai]->setInitializer(llvm::ConstantStruct::get(record_ty(ai), r.fields));
    }
}

// LRM 9.2.2.2. `waits_at_head` groups lead `clotho.seed.rows`.
void BodyEmitter::emit_seed(llvm::Value* wheel, const std::vector<llvm::Function*>& procs) {
    const auto all      = mod_.processes();
    auto* const ptr_ty  = llvm::PointerType::getUnqual(ctx_);
    auto* const i32     = b_.getInt32Ty();
    auto* const i64     = b_.getInt64Ty();
    auto* const null_ptr = llvm::ConstantPointerNull::get(ptr_ty);

    struct Row {
        llvm::Constant* ramp = nullptr;
        llvm::Constant* arg  = nullptr;
        llvm::Constant* wake = nullptr;
        uint32_t        kind = 0;
        uint32_t        subs = 0;
    };
    std::vector<Row>      rows;
    std::vector<std::pair<uint32_t, llvm::Constant*>> event_nets;
    std::vector<uint32_t> row_of(procs.size(), ~0u);
    std::vector<uint32_t> late;
    std::array<bool, 4>   rings{};
    struct TraceRow {
        llvm::Constant* origin = nullptr;
        llvm::Constant* ctl    = nullptr;
        llvm::Constant* list   = nullptr;
        uint32_t        n      = 0;
    };
    std::vector<TraceRow>                     trace_rows;
    std::vector<std::vector<llvm::Constant*>> trace_entries(procs.size());
    auto* const                               trace_entry_ty = rt_mirror_literal<rt_trace_entry>();

    // LRM 4.9.1, 4.7. One late row defers the entire schedule group.
    const auto starts_late = [&](uint32_t g) {
        return std::any_of(design_.sched_state_.sched[g].rows.begin(), design_.sched_state_.sched[g].rows.end(), [&](uint32_t row) {
            return std::any_of(design_.sched_state_.groups[row].begin(), design_.sched_state_.groups[row].end(),
                               [&](uint32_t m) { return all[m].starts_after_procedures; });
        });
    };
    // `waits_at_head` groups must run first so they are listening before other bodies execute.
    std::vector<uint32_t> order;
    order.reserve(procs.size());
    for (const bool head : { true, false }) {
        for (uint32_t g = 0; g < procs.size(); ++g) {
            if (design_.waits_at_head(design_.sched_state_.sched[g].front) == head) {
                order.push_back(g);
            }
        }
    }
    for (const uint32_t g : order) {
        const uint32_t k = design_.sched_state_.sched[g].front;
        const Process& p = all[k];
        switch (p.activation) {
            case Activation::PreInit:   // run once, before the seed
            case Activation::Preponed:  // run once per timestep from the post-tick block
            case Activation::Observed:  // run explicitly at each settled point
            case Activation::ReNba:     // run explicitly in the Re-NBA region
            case Activation::Final:     // deferred to the end of simulation
                continue;
            default:
                break;
        }
        if (design_.sched_state_.event_net[k]) {
            event_nets.emplace_back(k, design_.sched_flag_ptr(k));
            continue;
        }
        Row row;
        row.wake = design_.sched_flag_ptr(k);
        if (!design_.sched_state_.sched[g].thunk) {
            row.ramp = design_.sym(procs[g]);
            row.arg  = design_.ramp_arg(g);
        }
        uint32_t ring = RingNone;
        if (design_.subscribed_statically(k)) {
            // Mark scheduled when enqueued so an early seed-time store cannot double-queue it.
            if (p.self_start) {
                row.kind |= kSeedFlag;
                if (starts_late(g)) {
                    // LRM 9.2.2.2.
                    row.kind |= kSeedLate;
                    ring = p.reactive_home ? RingCont : RingActive;
                } else if (p.reactive_home) {
                    // LRM 24.3.1, 4.4.2. Reactive-home continuous groups start on the reactive continuous ring.
                    ring = RingCont;
                } else {
                    ring = RingActive;
                }
            }
        } else if (p.activation == Activation::Reactive) {
            // LRM 24.3, 24.7. Marked scheduled so a force-wake cannot double-queue it.
            row.kind |= kSeedFlag;
            ring = RingReactive;
        } else if (starts_late(g)) {
            row.kind |= kSeedLate;
            ring = p.reactive_home ? RingCont : RingActive;
        } else {
            ring = RingActive;
        }
        row.kind |= ring << kSeedRingShift;
        rings[ring] = true;
        if (p.reactive_home && design_.design_uses_reactive_) {
            row.kind |= kSeedTag;
        }
        if ((row.kind & kSeedLate) != 0) {
            late.push_back(static_cast<uint32_t>(rows.size()));
        }
        row_of[g] = static_cast<uint32_t>(rows.size());
        rows.push_back(row);
        if (trace_on()) {
            SourceText at = trace_process_text(p);
            if (!resolve_) {
                at.where = procs[g]->getName().str();
            }
            const auto any_member = [&](auto&& pred) {
                return std::any_of(design_.sched_state_.sched[g].rows.begin(), design_.sched_state_.sched[g].rows.end(), [&](uint32_t row) {
                    return std::any_of(design_.sched_state_.groups[row].begin(), design_.sched_state_.groups[row].end(), [&](uint32_t m) { return pred(all[m]); });
                });
            };
            uint32_t org = RT_TRACE_ORG_PROCESS;
            if (any_member([](const Process& q) { return q.starts_after_procedures; })) {
                org |= RT_TRACE_ORG_LATE;
            } else if (p.activation != Activation::Reactive &&
                       any_member([](const Process& q) { return q.caller_kind == CallerKind::Allowed; })) {
                org |= RT_TRACE_ORG_PROCEDURE;
            }
            if (p.self_start) {
                org |= RT_TRACE_ORG_SELF_START;
            }
            if (p.activation == Activation::Reactive) {
                org |= RT_TRACE_ORG_PROGRAM;
            }
            if (p.reactive_home) {
                org |= RT_TRACE_ORG_REACTIVE_CONT;
            }
            llvm::Module& root = root_env_.llmod;
            TraceRow      trow{ trace_control(root, org, at.where),
                                design_.subscribed_statically(k) ? trace_control(root, RT_TRACE_CTL_STATIC, at.where) : null_ptr };
            trace_rows.push_back(trow);
        }
    }
    if (rows.empty()) {
        return;
    }

    // Static subscriptions are emitted in topological order.
    std::vector<bool> subscribed(procs.size(), false);
    struct EventSub {
        uint32_t        row;
        StaticSub       sub;
        llvm::Constant* name = nullptr;
    };
    std::vector<EventSub> event_subs;
    bool                  any_listed = false;
    for (const uint32_t k : design_.sched_state_.sub_order) {
        const uint32_t g = design_.sched_state_.sched_of[design_.sched_state_.group_of[k]];
        const uint32_t f = design_.sched_state_.sched[g].front;
        if (subscribed[g] || !design_.subscribed_statically(f)) {
            continue;
        }
        subscribed[g] = true;
        if (design_.sched_state_.event_net[f]) {
            for (const WaitEvent& w : design_.sched_state_.sched[g].events) {
                design_.plan_static_subscribe(
                  w.signal, static_cast<uint32_t>(w.edge), design_.sched_state_.wake_slot[f], 0);
            }
            continue;
        }
        assert(row_of[g] != ~0u && "a group that subscribes is seeded");
        assert((!all[f].reactive_home || !design_.design_uses_reactive_ || design_.design_uses_reactive_cont_) &&
               "a continuous tag needs the continuous ring's strip");
        for (const WaitEvent& w : design_.sched_state_.sched[g].events) {
            const uint32_t  trig = design_.trigger_mask(design_.sched_state_.sched[g].rows.front(), w.signal);
            StaticSub       s    = design_.plan_static_subscribe(w.signal, static_cast<uint32_t>(w.edge), design_.sched_state_.wake_slot[f], trig);
            llvm::Constant* name = trace_on() ? trace_string(root_env_.llmod, mod_.signal(w.signal).name) : nullptr;
            if (s.is_event) {
                event_subs.push_back({ row_of[g], s, name });
            } else {
                ++rows[row_of[g]].subs;
                any_listed = true;
                if (trace_on()) {
                    trace_entries[g].push_back(llvm::ConstantStruct::get(
                      trace_entry_ty,
                      { design_.storage_address(design_.slot_of(w.signal)), name, b_.getInt64(static_cast<uint32_t>(w.edge)),
                        design_.trace_shape(root_env_.llmod, w.signal) }));
                }
            }
        }
    }

    auto* const           trace_row_ty   = llvm::StructType::get(ctx_, { ptr_ty, ptr_ty, ptr_ty, i32 });
    llvm::GlobalVariable* trace_rows_gv  = nullptr;
    llvm::GlobalVariable* trace_names_gv = nullptr;
    if (trace_on()) {
        for (const uint32_t g : order) {
            if (row_of[g] == ~0u || trace_entries[g].empty()) {
                continue;
            }
            auto* const arr = llvm::ArrayType::get(trace_entry_ty, trace_entries[g].size());
            trace_rows[row_of[g]].list =
              new llvm::GlobalVariable(root_env_.llmod, arr, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage,
                                       llvm::ConstantArray::get(arr, trace_entries[g]), "clotho.trace.list");
            trace_rows[row_of[g]].n = static_cast<uint32_t>(trace_entries[g].size());
        }
        std::vector<llvm::Constant*> v;
        for (const TraceRow& r : trace_rows) {
            v.push_back(llvm::ConstantStruct::get(
              trace_row_ty, { r.origin, r.ctl, r.list != nullptr ? r.list : null_ptr, b_.getInt32(r.n) }));
        }
        auto* const arr = llvm::ArrayType::get(trace_row_ty, v.size());
        trace_rows_gv   = new llvm::GlobalVariable(root_env_.llmod, arr, /*isConstant=*/true,
                                                   llvm::GlobalValue::PrivateLinkage, llvm::ConstantArray::get(arr, v),
                                                   "clotho.trace.rows");
        if (!event_subs.empty()) {
            std::vector<llvm::Constant*> names;
            for (const EventSub& e : event_subs) {
                names.push_back(e.name != nullptr ? e.name : null_ptr);
            }
            auto* const narr = llvm::ArrayType::get(ptr_ty, names.size());
            trace_names_gv   = new llvm::GlobalVariable(root_env_.llmod, narr, /*isConstant=*/true,
                                                        llvm::GlobalValue::PrivateLinkage,
                                                        llvm::ConstantArray::get(narr, names), "clotho.trace.names");
        }
    }

    auto* const row_ty = llvm::StructType::get(ctx_, { ptr_ty, ptr_ty, ptr_ty, i32, i32 });
    llvm::GlobalVariable* const row_gv = [&] {
        std::vector<llvm::Constant*> v;
        for (const Row& r : rows) {
            v.push_back(llvm::ConstantStruct::get(
              row_ty, { r.ramp != nullptr ? r.ramp : null_ptr, r.arg != nullptr ? r.arg : null_ptr,
                        r.wake, b_.getInt32(r.kind), b_.getInt32(r.subs) }));
        }
        auto* const arr = llvm::ArrayType::get(row_ty, v.size());
        return new llvm::GlobalVariable(root_env_.llmod, arr, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage,
                                        llvm::ConstantArray::get(arr, v), "clotho.seed.rows");
    }();
    auto* const handles_ty = llvm::ArrayType::get(ptr_ty, rows.size());
    auto* const handles_gv = new llvm::GlobalVariable(root_env_.llmod, handles_ty, /*isConstant=*/false,
                                                      llvm::GlobalValue::PrivateLinkage,
                                                      llvm::ConstantAggregateZero::get(handles_ty), "clotho.seed.handles");
    const auto table = [&](llvm::Type* elem, const std::vector<llvm::Constant*>& v, const char* name) {
        auto* const arr = llvm::ArrayType::get(elem, v.size());
        return new llvm::GlobalVariable(root_env_.llmod, arr, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage,
                                        llvm::ConstantArray::get(arr, v), name);
    };
    llvm::GlobalVariable* late_gv  = nullptr;
    if (!late.empty()) {
        std::vector<llvm::Constant*> v;
        for (const uint32_t r : late) {
            v.push_back(b_.getInt32(r));
        }
        late_gv = table(i32, v, "clotho.seed.late");
    }
    auto* const           event_ty = llvm::StructType::get(ctx_, { ptr_ty, ptr_ty, i32 });
    llvm::GlobalVariable* events_gv = nullptr;
    if (!event_subs.empty()) {
        std::vector<llvm::Constant*> v;
        for (const EventSub& e : event_subs) {
            v.push_back(
              llvm::ConstantStruct::get(event_ty, { e.sub.slot, e.sub.handle, b_.getInt32(e.row) }));
        }
        events_gv = table(event_ty, v, "clotho.seed.events");
    }
    const bool any_tag = std::any_of(rows.begin(), rows.end(), [](const Row& r) { return (r.kind & kSeedTag) != 0; });

    InRoot in_root(*this);
    const auto ip = b_.saveIP();
    auto* const seed = llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty }, false),
                                              llvm::Function::InternalLinkage, "clotho.seed", root_env_.llmod);
    seed->addFnAttr(llvm::Attribute::NoInline);
    llvm::Value* const w = seed->getArg(0);
    w->setName("wheel");
    const auto block = [&](const char* name) { return llvm::BasicBlock::Create(ctx_, name, seed); };
    b_.SetInsertPoint(block("entry"));

    const auto push = [&](llvm::Value* ring, llvm::Value* h) {
        auto* const done = block("seed.queued");
        auto* const sw   = b_.CreateSwitch(ring, done, 3);
        const auto  arm  = [&](SeedRing r, const char* name, auto&& emit) {
            if (!rings[r]) {
                return;
            }
            auto* const bb = block(name);
            sw->addCase(b_.getInt32(r), bb);
            b_.SetInsertPoint(bb);
            emit(b_, h);
            b_.CreateBr(done);
        };
        const auto seeded = [&](LlvmBuilder& b, llvm::Value* v, uint32_t queue) {
            emit_trace_wake(b, v, { .kind = RT_TRACE_SEED, .ring = b.getInt32(queue) });
        };
        arm(RingActive, "seed.active", [&](LlvmBuilder& b, llvm::Value* v) {
            seeded(b, v, RT_TRACE_QUEUE_ACTIVE);
            emit_active_push(b, v);
        });
        arm(RingReactive, "seed.reactive", [&](LlvmBuilder& b, llvm::Value* v) {
            seeded(b, v, RT_TRACE_QUEUE_REACTIVE);
            emit_reactive_push(b, v);
        });
        arm(RingCont, "seed.cont", [&](LlvmBuilder& b, llvm::Value* v) {
            seeded(b, v, RT_TRACE_QUEUE_CONT);
            emit_reactive_cont_push(b, v);
        });
        b_.SetInsertPoint(done);
    };
    const auto ring_of = [&](llvm::Value* kind) {
        return b_.CreateAnd(b_.CreateLShr(kind, b_.getInt32(kSeedRingShift)), b_.getInt32(kSeedRingMask));
    };
    const auto row_field = [&](llvm::Value* i, uint32_t f) {
        return b_.CreateStructGEP(row_ty, b_.CreateInBoundsGEP(row_ty, row_gv, i), f);
    };
    const auto handle_slot = [&](llvm::Value* i) { return b_.CreateInBoundsGEP(handles_ty, handles_gv, { b_.getInt32(0), i }); };
    const auto count_loop = [&](uint32_t n, const char* name, auto&& body) {
        auto* const pre  = b_.GetInsertBlock();
        auto* const head = block((std::string(name) + ".head").c_str());
        auto* const bb   = block((std::string(name) + ".body").c_str());
        auto* const done = block((std::string(name) + ".done").c_str());
        b_.CreateBr(head);
        b_.SetInsertPoint(head);
        auto* const i = b_.CreatePHI(i32, 2);
        i->addIncoming(b_.getInt32(0), pre);
        b_.CreateCondBr(b_.CreateICmpULT(i, b_.getInt32(n)), bb, done);
        b_.SetInsertPoint(bb);
        body(static_cast<llvm::Value*>(i));
        i->addIncoming(b_.CreateAdd(i, b_.getInt32(1)), b_.GetInsertBlock());
        b_.CreateBr(head);
        b_.SetInsertPoint(done);
    };
    const auto sub_handle = [&](llvm::Value* i, llvm::Value* kind) -> llvm::Value* {
        llvm::Value* h = b_.CreateLoad(ptr_ty, handle_slot(i));
        if (!any_tag) {
            return h;
        }
        llvm::Value* tag = b_.CreateSelect(b_.CreateICmpNE(b_.CreateAnd(kind, b_.getInt32(kSeedTag)), b_.getInt32(0)),
                                           b_.getInt64(kReactiveContTag), b_.getInt64(0));
        return b_.CreateIntToPtr(b_.CreateOr(b_.CreatePtrToInt(h, i64), tag), ptr_ty);
    };

    emit_event_net_seed(event_nets);
    count_loop(static_cast<uint32_t>(rows.size()), "seed", [&](llvm::Value* i) {
        llvm::Value* ramp = b_.CreateLoad(ptr_ty, row_field(i, 0));
        llvm::Value* wake = b_.CreateLoad(ptr_ty, row_field(i, 2));
        llvm::Value* kind = b_.CreateLoad(i32, row_field(i, 3));
        auto* const  thunk = block("seed.thunk");
        auto* const  coro  = block("seed.coro");
        auto* const  join  = block("seed.join");
        b_.CreateCondBr(b_.CreateICmpEQ(ramp, llvm::ConstantPointerNull::get(ptr_ty)), thunk, coro);
        // Bit 0 marks a thunk handle (the aligned wake-slot address).
        b_.SetInsertPoint(thunk);
        llvm::Value* tagged = b_.CreateIntToPtr(b_.CreateOr(b_.CreatePtrToInt(wake, i64), b_.getInt64(1)), ptr_ty);
        b_.CreateBr(join);
        b_.SetInsertPoint(coro);
        llvm::Value* arg  = b_.CreateLoad(ptr_ty, row_field(i, 1));
        llvm::Value* made = b_.CreateCall(llvm::FunctionType::get(ptr_ty, { ptr_ty, ptr_ty }, false), ramp, { arg, w });
        b_.CreateBr(join);
        b_.SetInsertPoint(join);
        auto* const h = b_.CreatePHI(ptr_ty, 2);
        h->addIncoming(tagged, thunk);
        h->addIncoming(made, coro);
        b_.CreateStore(h, handle_slot(i));
        if (trace_rows_gv != nullptr) {
            auto* const trow   = b_.CreateInBoundsGEP(trace_row_ty, trace_rows_gv, i);
            const auto  tfield = [&](uint32_t f, llvm::Type* ty) {
                return b_.CreateLoad(ty, b_.CreateStructGEP(trace_row_ty, trow, f));
            };
            emit_trace_seed_row(h, tfield(0, ptr_ty), tfield(1, ptr_ty), tfield(2, ptr_ty), tfield(3, i32),
                                b_.CreateICmpEQ(ring_of(kind), b_.getInt32(RingNone)));
        }
        // Set all trigger bits for the time-zero settle run.
        auto* const flag = block("seed.flag");
        auto* const next = block("seed.next");
        b_.CreateCondBr(b_.CreateICmpNE(b_.CreateAnd(kind, b_.getInt32(kSeedFlag)), b_.getInt32(0)), flag, next);
        b_.SetInsertPoint(flag);
        b_.CreateStore(b_.getInt64(~uint64_t{ 0 }), wake);
        b_.CreateBr(next);
        b_.SetInsertPoint(next);
        llvm::Value* in_turn = b_.CreateSelect(b_.CreateICmpNE(b_.CreateAnd(kind, b_.getInt32(kSeedLate)), b_.getInt32(0)),
                                               b_.getInt32(RingNone), ring_of(kind));
        push(in_turn, h);
    });

    // LRM 9.2.2.2, 9.2.2.3.
    if (late_gv != nullptr) {
        count_loop(static_cast<uint32_t>(late.size()), "late", [&](llvm::Value* j) {
            llvm::Value* i = b_.CreateLoad(i32, b_.CreateInBoundsGEP(late_gv->getValueType(), late_gv, { b_.getInt32(0), j }));
            push(ring_of(b_.CreateLoad(i32, row_field(i, 3))), b_.CreateLoad(ptr_ty, handle_slot(i)));
        });
    }

    if (any_listed) {
        count_loop(static_cast<uint32_t>(rows.size()), "sub", [&](llvm::Value* i) {
            auto* const  listed = block("sub.listed");
            auto* const  next   = block("sub.next");
            llvm::Value* kind   = b_.CreateLoad(i32, row_field(i, 3));
            llvm::Value* subs   = b_.CreateLoad(i32, row_field(i, 4));
            b_.CreateCondBr(b_.CreateICmpNE(subs, b_.getInt32(0)), listed, next);
            b_.SetInsertPoint(listed);
            llvm::Value* wake = b_.CreateLoad(ptr_ty, row_field(i, 2));
            b_.CreateStore(sub_handle(i, kind), b_.CreateStructGEP(wake_ty(), wake, 1));
            b_.CreateBr(next);
            b_.SetInsertPoint(next);
        });
    }

    // Linked after declaration initializers run (they may reassign the event variable).
    if (events_gv != nullptr) {
        count_loop(static_cast<uint32_t>(event_subs.size()), "evsub", [&](llvm::Value* t) {
            llvm::Value* e = b_.CreateInBoundsGEP(event_ty, events_gv, t);
            const auto   field = [&](uint32_t f, llvm::Type* ty) { return b_.CreateLoad(ty, b_.CreateStructGEP(event_ty, e, f)); };
            llvm::Value* node = field(0, ptr_ty);
            llvm::Value* obj  = event_obj_of(b_.CreateLoad(i64, field(1, ptr_ty)));
            llvm::Value* row  = field(2, i32);
            llvm::Value* kind = b_.CreateLoad(i32, row_field(row, 3));
            llvm::Value* wake = b_.CreateLoad(ptr_ty, row_field(row, 2));
            // Persistent subscriptions are never unlinked, so no owner is recorded.
            emit_event_link(obj, node, sub_handle(row, kind), wake, /*record_owner=*/false);
            if (trace_names_gv != nullptr) {
                llvm::Value* group = b_.CreateLoad(ptr_ty, handle_slot(row));
                llvm::Value* name  = b_.CreateLoad(
                  ptr_ty, b_.CreateInBoundsGEP(trace_names_gv->getValueType(), trace_names_gv, { b_.getInt32(0), t }));
                emit_trace_subscribe_event(group, obj, name);
            }
        });
    }
    b_.CreateRetVoid();

    b_.restoreIP(ip);
    b_.CreateCall(seed, { wheel });
}

} // namespace clotho::ir::backend
