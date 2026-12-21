
#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

namespace {

constexpr uint32_t kSeedFlag      = 1; // set the group's wake word before it is queued
constexpr uint32_t kSeedRingShift = 1; // the ring it is queued on, two bits (SeedRing)
constexpr uint32_t kSeedRingMask  = 3;
constexpr uint32_t kSeedLate      = 8;  // queued after every other group, not in its turn
constexpr uint32_t kSeedTag       = 16; // its subscription carries the reactive continuous tag

enum SeedRing : uint32_t { RingNone, RingActive, RingReactive, RingCont };

} // namespace

void Backend::fill_instance_records(const std::vector<llvm::Function*>& procs) {
    auto* const ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto* const null   = llvm::ConstantPointerNull::get(ptr_ty);
    for (const SchedGroup& sg : sched_) {
        const uint32_t ua = group_unit_anchor_[sg.rows.front()];
        if (sg.thunk && sg.rows.size() == 1 && ua != SignalSlot::no_anchor) {
            ensure_ctx(anchors_[ua]);
        }
    }
    // Ensure owner records exist before filling bindings.
    for (bool grew = true; grew;) {
        grew = false;
        for (Anchor& a : anchors_) {
            if (a.ctx_gv == nullptr) {
                continue;
            }
            for (uint32_t k = 0; k < a.bind_used.size(); ++k) {
                const SignalSlot& s = slot_of(a.externs[k]);
                if (a.bind_used[k] != 0 && s.anchor != SignalSlot::no_anchor && anchors_[s.anchor].ctx_gv == nullptr) {
                    ensure_ctx(anchors_[s.anchor]);
                    grew = true;
                }
            }
            for (uint32_t k = 0; k < a.fbind_used.size(); ++k) {
                const uint32_t owner = subroutine_anchor(mod_.function(a.fn_externs[k]));
                if (a.fbind_used[k] != 0 && owner != SignalSlot::no_anchor && anchors_[owner].ctx_gv == nullptr) {
                    ensure_ctx(anchors_[owner]);
                    grew = true;
                }
            }
        }
    }

    struct Record {
        std::vector<llvm::Constant*>              fields;
        std::vector<std::vector<llvm::Constant*>> ports;
    };
    std::vector<Record> records(anchors_.size());
    for (uint32_t ai = 0; ai < anchors_.size(); ++ai) {
        const Anchor& a = anchors_[ai];
        if (a.ctx_gv == nullptr) {
            continue;
        }
        Record& r = records[ai];
        for (uint32_t f = 0; f < a.ctx_ty->getNumElements(); ++f) {
            r.fields.push_back(llvm::Constant::getNullValue(a.ctx_ty->getElementType(f)));
        }
        for (uint32_t p = 0; p < a.n_port; ++p) {
            auto* const pty  = llvm::cast<llvm::StructType>(a.ctx_ty->getElementType(a.ctx_port_base + p));
            auto&       port = r.ports.emplace_back();
            for (uint32_t e = 0; e < pty->getNumElements(); ++e) {
                port.push_back(llvm::Constant::getNullValue(pty->getElementType(e)));
            }
        }
    }
    const auto set = [&](uint32_t ai, uint32_t field, llvm::Constant* v) {
        assert(records[ai].fields[field]->getType() == v->getType() && "a record field takes a value of its own type");
        records[ai].fields[field] = v;
    };
    const auto set_port = [&](uint32_t ai, uint32_t rank, uint32_t elem, llvm::Constant* v) {
        assert(records[ai].ports[rank][elem]->getType() == v->getType() && "a port element takes a value of its own type");
        records[ai].ports[rank][elem] = v;
    };
    const auto anchor_index = [&](const Anchor& a) { return static_cast<uint32_t>(&a - anchors_.data()); };
    const auto gep   = [&](llvm::Type* ty, llvm::Constant* base, std::initializer_list<uint32_t> idx) {
        std::vector<llvm::Constant*> v;
        for (const uint32_t i : idx) {
            v.push_back(b_.getInt32(i));
        }
        return llvm::ConstantExpr::getInBoundsGetElementPtr(ty, base, v);
    };

    for (Anchor& a : anchors_) {
        if (a.ctx_gv == nullptr) {
            continue;
        }
        const uint32_t ai = anchor_index(a);
        set(ai, kCtxState, sym(a.state_gv));
        if (a.shadow_ty != nullptr) {
            set(ai, kCtxShadow, sym(a.shadow_gv));
        }
        if (a.first_vcd >= 0) {
            set(ai, kCtxFirstVcd, b_.getInt32(static_cast<uint32_t>(a.first_vcd)));
        }
        set(ai, a.ctx_name_base, sym(inst_path_global(ai)));
        for (uint32_t k = 0; k < a.disable_locals.size(); ++k) {
            set(ai, a.ctx_dis_base + k, b_.getInt32(a.disable_locals[k]));
        }
        for (uint32_t k = 0; k < a.cover_locals.size(); ++k) {
            set(ai, a.ctx_cov_base + k, b_.getInt32(a.cover_locals[k]));
        }
        for (uint32_t k = 0; k < a.expect_locals.size(); ++k) {
            set(ai, a.ctx_expect_base + k, sym(expect_queue(a.expect_locals[k])));
        }
        for (uint32_t k = 0; k < a.dpi_ctx_locals.size(); ++k) {
            const Function& fn = mod_.function(a.dpi_ctx_locals[k]);
            set(ai, a.ctx_dpi_base + k, b_.getInt32(dpi_scope_of(fn, fn.dpi_scope)));
        }
        for (uint32_t k = 0; k < a.bind_used.size(); ++k) {
            if (a.bind_used[k] == 0) {
                continue;
            }
            const SignalSlot& s = slot_of(a.externs[k]);
            set(ai, a.ctx_bind_base + 3 * k, storage_address(s));
            set(ai, a.ctx_bind_base + 3 * k + 1,
                s.anchor != SignalSlot::no_anchor ? static_cast<llvm::Constant*>(sym(anchors_[s.anchor].ctx_gv)) : null);
            set(ai, a.ctx_bind_base + 3 * k + 2, port_of(s) != nullptr ? port_address(s) : null);
        }
        for (uint32_t k = 0; k < a.fbind_used.size(); ++k) {
            if (a.fbind_used[k] == 0) {
                continue;
            }
            set(ai, a.ctx_fbind_base + k, sym(anchors_[subroutine_anchor(mod_.function(a.fn_externs[k]))].ctx_gv));
        }
        for (const Signal sj : anchor_signals_[ai]) {
            if (sj == Signal{ ~0u }) {
                continue;
            }
            const auto        si = static_cast<uint32_t>(sj);
            const SignalSlot& s  = slots_[si];
            const PortLayout* pl = port_of(s);
            if (pl == nullptr) {
                continue;
            }
            const uint32_t rank = port_field_[si];
            const auto     put  = [&](uint32_t elem, llvm::Constant* v) { set_port(ai, rank, elem, v); };
            const bool canon = uniform(sj);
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
            if (pl->mask != no_port_elem) {
                const uint32_t mask = wake_mask(si, *pl);
                assert((mask & ~pl->need) == 0 && (pl->all & ~mask) == 0 &&
                       "an instance's wake mask lies within its port's joined bits");
                put(pl->mask, b_.getInt32(mask));
            }
            for (uint32_t k = 0; k < s.sh_count && k < pl->n_shadow; ++k) {
                put(pl->shadow + k, gep(a.shadow_ty, sym(a.shadow_gv), { 0, s.sh_first + k }));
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
                if (pl->vif[e] != no_port_elem && vif_head_ord_[si][e] != ~0u) {
                    put(pl->vif[e], gep(a.ty, sym(a.state_gv), { 0, a.vif_head_base + vif_head_ord_[si][e] }));
                }
            }
        }
    }
    for (const auto& [aid, field, first_id] : ctx_blk_fills_) {
        assert(anchors_[aid].ctx_gv != nullptr && "a block id is filled into a record that exists");
        set(aid, field, b_.getInt32(first_id));
    }
    for (uint32_t k = 0; k < mod_.processes().size(); ++k) {
        const uint32_t pa = proc_sched_anchor_[k];
        if (pa != SignalSlot::no_anchor && anchors_[pa].ctx_gv != nullptr && anchors_[pa].n_proc != 0) {
            set(pa, anchors_[pa].ctx_proc_base + proc_sched_ord_[k], b_.getInt32(k));
        }
    }
    for (uint32_t inst = 0; inst < sched_state_.program_inst_procs.size(); ++inst) {
        const uint32_t pa = program_inst_anchor(inst);
        if (pa != SignalSlot::no_anchor && anchors_[pa].ctx_gv != nullptr) {
            set(pa, anchors_[pa].ctx_prog_base, b_.getInt32(inst));
        }
    }
    for (uint32_t ai = 0; ai < anchors_.size(); ++ai) {
        if (anchors_[ai].ctx_gv != nullptr) {
            set(ai, anchors_[ai].ctx_wake_base, b_.getInt32(anchors_[ai].wake_base));
        }
    }
    auto* const                  wty = wake_ty();
    auto* const                  word0 = llvm::ConstantInt::get(sched_word_ty(), 0);
    std::vector<llvm::Constant*> slots(sched_state_.n_wake, llvm::ConstantAggregateZero::get(wty));
    for (uint32_t g = 0; g < procs.size(); ++g) {
        if (!sched_[g].thunk) {
            continue;
        }
        const uint32_t  row = sched_[g].rows.front();
        const uint32_t  ua  = group_unit_anchor_[row];
        llvm::Constant* rec = null;
        if (sched_[g].rows.size() == 1 && ua != SignalSlot::no_anchor) {
            assert(anchors_[ua].ctx_gv != nullptr && "a unit entry's record exists: its rows address it");
            rec = sym(anchors_[ua].ctx_gv);
        }
        slots[sched_state_.wake_slot[sched_[g].front]] = llvm::ConstantStruct::get(wty, { word0, null, sym(procs[g]), rec });
    }
    sched_state_.wake_gv->setInitializer(llvm::ConstantArray::get(llvm::cast<llvm::ArrayType>(sched_state_.wake_gv->getValueType()), slots));
    if (config_.tier_up_after.has_value()) {
        auto* const ty  = llvm::StructType::get(ctx_, { llvm::PointerType::getUnqual(ctx_), b_.getInt64Ty() });
        auto* const tab = new llvm::GlobalVariable(root_env_->llmod,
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
    for (uint32_t ai = 0; ai < anchors_.size(); ++ai) {
        Anchor& a = anchors_[ai];
        if (a.ctx_gv == nullptr) {
            continue;
        }
        Record& r = records[ai];
        for (uint32_t p = 0; p < a.n_port; ++p) {
            auto* const pty = llvm::cast<llvm::StructType>(a.ctx_ty->getElementType(a.ctx_port_base + p));
            r.fields[a.ctx_port_base + p] = llvm::ConstantStruct::get(pty, r.ports[p]);
        }
        a.ctx_gv->setInitializer(llvm::ConstantStruct::get(a.ctx_ty, r.fields));
    }
}

llvm::Function* Backend::run_once_fn() {
    if (decls_.run_once_fn != nullptr) {
        return decls_.run_once_fn;
    }
    InRoot in_root(*this);
    auto* const ptr  = llvm::PointerType::getUnqual(ctx_);
    auto* const i32  = b_.getInt32Ty();
    auto* const ramp = llvm::FunctionType::get(ptr, { ptr, ptr }, false);
    decls_.run_once_fn =
      llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), { ptr, i32, ptr, b_.getInt1Ty() }, false),
                             llvm::Function::InternalLinkage,
                             "clotho.run_once",
                             env_->llmod);
    decls_.run_once_fn->addFnAttr(llvm::Attribute::NoInline);
    llvm::Value* const table = decls_.run_once_fn->getArg(0);
    llvm::Value* const count = decls_.run_once_fn->getArg(1);
    llvm::Value* const wheel = decls_.run_once_fn->getArg(2);
    llvm::Value* const stops = decls_.run_once_fn->getArg(3);
    table->setName("table");
    count->setName("count");
    wheel->setName("wheel");
    stops->setName("stops");

    llvm::IRBuilder<> tb(ctx_);
    auto* const       entry = llvm::BasicBlock::Create(ctx_, "entry", decls_.run_once_fn);
    auto* const       head  = llvm::BasicBlock::Create(ctx_, "once.head", decls_.run_once_fn);
    auto* const       body  = llvm::BasicBlock::Create(ctx_, "once.body", decls_.run_once_fn);
    auto* const       done  = llvm::BasicBlock::Create(ctx_, "once.done", decls_.run_once_fn);
    auto* const       live  = queries_.design_has_finish() ? llvm::BasicBlock::Create(ctx_, "once.live", decls_.run_once_fn) : body;
    tb.SetInsertPoint(entry);
    tb.CreateBr(head);
    tb.SetInsertPoint(head);
    auto* const i = tb.CreatePHI(i32, 2);
    i->addIncoming(tb.getInt32(0), entry);
    tb.CreateCondBr(tb.CreateICmpULT(i, count), live, done);
    if (live != body) {
        tb.SetInsertPoint(live);
        llvm::Value* const finishing = tb.CreateICmpNE(tb.CreateLoad(tb.getInt8Ty(), finishing_gv()), tb.getInt8(0));
        tb.CreateCondBr(tb.CreateAnd(stops, finishing), done, body);
    }
    tb.SetInsertPoint(body);
    auto* const  row = wait_elem_ty();
    llvm::Value* r   = tb.CreateInBoundsGEP(row, table, i);
    llvm::Value* fn  = tb.CreateLoad(ptr, tb.CreateStructGEP(row, r, 0));
    llvm::Value* arg = tb.CreateLoad(ptr, tb.CreateStructGEP(row, r, 1));
    llvm::Value* hdl = tb.CreateCall(ramp, fn, { arg, wheel });
    emit_trace_spawn(tb, hdl, RT_TRACE_ORG_PROCESS, "<run-once process>", nullptr);
    emit_trace_dispatch(tb, hdl, RT_TRACE_RUN_ONCE);
    tb.CreateCall(coro_intr(llvm::Intrinsic::coro_resume), { hdl });
    tb.CreateCall(coro_intr(llvm::Intrinsic::coro_destroy), { hdl });
    i->addIncoming(tb.CreateAdd(i, tb.getInt32(1)), body);
    tb.CreateBr(head);
    tb.SetInsertPoint(done);
    tb.CreateRetVoid();
    return decls_.run_once_fn;
}

void Backend::emit_run_once(Activation which, llvm::Value* wheel, const std::vector<llvm::Function*>& procs) {
    auto it = sched_state_.run_tables.find(which);
    if (it == sched_state_.run_tables.end()) {
        const auto                   all = mod_.processes();
        std::vector<llvm::Constant*> rows;
        for (uint32_t g = 0; g < procs.size(); ++g) {
            if (all[sched_[g].front].activation != which) {
                continue;
            }
            rows.push_back(llvm::ConstantStruct::get(wait_elem_ty(), { sym(procs[g]), ramp_arg(g) }));
        }
        llvm::GlobalVariable* table = nullptr;
        if (!rows.empty()) {
            auto* const arr = llvm::ArrayType::get(wait_elem_ty(), rows.size());
            table           = new llvm::GlobalVariable(root_env_->llmod, arr, /*isConstant=*/true,
                                                       llvm::GlobalValue::PrivateLinkage, llvm::ConstantArray::get(arr, rows),
                                                       "clotho.run." + std::to_string(static_cast<unsigned>(which)));
        }
        it = sched_state_.run_tables.emplace(which, std::make_pair(table, static_cast<uint32_t>(rows.size()))).first;
    }
    const auto& [table, count] = it->second;
    if (table == nullptr) {
        return;
    }
    uint32_t once = 0;
    switch (which) {
        case Activation::PreInit: once = RT_TRACE_ORG_PREINIT; break;
        case Activation::Preponed: once = RT_TRACE_ORG_PREPONED; break;
        case Activation::Observed: once = RT_TRACE_ORG_OBSERVED; break;
        case Activation::ReNba: once = RT_TRACE_ORG_RE_NBA; break;
        case Activation::Final: once = RT_TRACE_ORG_FINAL; break;
        case Activation::Initial:
        case Activation::Reactive:
        case Activation::Always: break;
    }
    emit_trace_once(once);
    b_.CreateCall(run_once_fn(), { table, b_.getInt32(count), wheel, b_.getInt1(which != Activation::Final) });
    emit_trace_once(0);
}

// LRM 9.2.2.2. `waits_at_head` groups lead `clotho.seed.rows`.
void Backend::emit_seed(llvm::Value* wheel, const std::vector<llvm::Function*>& procs) {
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
    auto* const                               trace_entry_ty = llvm::StructType::get(ctx_, { ptr_ty, ptr_ty, i64, ptr_ty });

    // LRM 4.9.1, 4.7. One late row defers the entire schedule group.
    const auto starts_late = [&](uint32_t g) {
        return std::any_of(sched_[g].rows.begin(), sched_[g].rows.end(), [&](uint32_t row) {
            return std::any_of(groups_[row].begin(), groups_[row].end(),
                               [&](uint32_t m) { return all[m].starts_after_procedures; });
        });
    };
    // `waits_at_head` groups must run first so they are listening before other bodies execute.
    std::vector<uint32_t> order;
    order.reserve(procs.size());
    for (const bool head : { true, false }) {
        for (uint32_t g = 0; g < procs.size(); ++g) {
            if (waits_at_head(sched_[g].front) == head) {
                order.push_back(g);
            }
        }
    }
    for (const uint32_t g : order) {
        const uint32_t k = sched_[g].front;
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
        Row row;
        row.wake = sched_flag_ptr(k);
        if (!sched_[g].thunk) {
            row.ramp = sym(procs[g]);
            row.arg  = ramp_arg(g);
        }
        uint32_t ring = RingNone;
        if (subscribed_statically(k)) {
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
        if (p.reactive_home && design_uses_reactive_) {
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
                return std::any_of(sched_[g].rows.begin(), sched_[g].rows.end(), [&](uint32_t row) {
                    return std::any_of(groups_[row].begin(), groups_[row].end(), [&](uint32_t m) { return pred(all[m]); });
                });
            };
            uint32_t org = RT_TRACE_ORG_PROCESS;
            if (any_member([](const Process& q) { return q.starts_after_procedures; })) {
                org |= RT_TRACE_ORG_LATE;
            } else if (p.activation != Activation::Reactive && any_member([](const Process& q) { return q.spawn_root; })) {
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
            llvm::Module& root = root_env_->llmod;
            TraceRow      trow{ trace_control(root, org, at.where),
                                subscribed_statically(k) ? trace_control(root, RT_TRACE_CTL_STATIC, at.where) : null_ptr };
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
    for (const uint32_t k : sub_order_) {
        const uint32_t g = sched_of_[group_of_[k]];
        const uint32_t f = sched_[g].front;
        if (subscribed[g] || !subscribed_statically(f)) {
            continue;
        }
        subscribed[g] = true;
        assert(row_of[g] != ~0u && "a group that subscribes is seeded");
        assert((!all[f].reactive_home || !design_uses_reactive_ || design_uses_reactive_cont_) &&
               "a continuous tag needs the continuous ring's strip");
        for (const WaitEvent& w : sched_[g].events) {
            const uint32_t  trig = trigger_mask(sched_[g].rows.front(), w.signal);
            StaticSub       s    = plan_static_subscribe(w.signal, static_cast<uint32_t>(w.edge), sched_state_.wake_slot[f], trig);
            llvm::Constant* name = trace_on() ? trace_string(root_env_->llmod, mod_.signal(w.signal).name) : nullptr;
            if (s.is_event) {
                event_subs.push_back({ row_of[g], s, name });
            } else {
                ++rows[row_of[g]].subs;
                any_listed = true;
                if (trace_on()) {
                    trace_entries[g].push_back(llvm::ConstantStruct::get(
                      trace_entry_ty,
                      { storage_address(slot_of(w.signal)), name, b_.getInt64(static_cast<uint32_t>(w.edge)),
                        trace_shape(root_env_->llmod, w.signal) }));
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
              new llvm::GlobalVariable(root_env_->llmod, arr, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage,
                                       llvm::ConstantArray::get(arr, trace_entries[g]), "clotho.trace.list");
            trace_rows[row_of[g]].n = static_cast<uint32_t>(trace_entries[g].size());
        }
        std::vector<llvm::Constant*> v;
        for (const TraceRow& r : trace_rows) {
            v.push_back(llvm::ConstantStruct::get(
              trace_row_ty, { r.origin, r.ctl, r.list != nullptr ? r.list : null_ptr, b_.getInt32(r.n) }));
        }
        auto* const arr = llvm::ArrayType::get(trace_row_ty, v.size());
        trace_rows_gv   = new llvm::GlobalVariable(root_env_->llmod, arr, /*isConstant=*/true,
                                                   llvm::GlobalValue::PrivateLinkage, llvm::ConstantArray::get(arr, v),
                                                   "clotho.trace.rows");
        if (!event_subs.empty()) {
            std::vector<llvm::Constant*> names;
            for (const EventSub& e : event_subs) {
                names.push_back(e.name != nullptr ? e.name : null_ptr);
            }
            auto* const narr = llvm::ArrayType::get(ptr_ty, names.size());
            trace_names_gv   = new llvm::GlobalVariable(root_env_->llmod, narr, /*isConstant=*/true,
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
        return new llvm::GlobalVariable(root_env_->llmod, arr, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage,
                                        llvm::ConstantArray::get(arr, v), "clotho.seed.rows");
    }();
    auto* const handles_ty = llvm::ArrayType::get(ptr_ty, rows.size());
    auto* const handles_gv = new llvm::GlobalVariable(root_env_->llmod, handles_ty, /*isConstant=*/false,
                                                      llvm::GlobalValue::PrivateLinkage,
                                                      llvm::ConstantAggregateZero::get(handles_ty), "clotho.seed.handles");
    const auto table = [&](llvm::Type* elem, const std::vector<llvm::Constant*>& v, const char* name) {
        auto* const arr = llvm::ArrayType::get(elem, v.size());
        return new llvm::GlobalVariable(root_env_->llmod, arr, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage,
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
                                              llvm::Function::InternalLinkage, "clotho.seed", root_env_->llmod);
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
        const auto seeded = [&](llvm::IRBuilder<>& b, llvm::Value* v, uint32_t queue) {
            emit_trace_wake(b, v, { .kind = RT_TRACE_SEED, .ring = b.getInt32(queue) });
        };
        arm(RingActive, "seed.active", [&](llvm::IRBuilder<>& b, llvm::Value* v) { seeded(b, v, RT_TRACE_QUEUE_ACTIVE); emit_active_push(b, v); });
        arm(RingReactive, "seed.reactive", [&](llvm::IRBuilder<>& b, llvm::Value* v) { seeded(b, v, RT_TRACE_QUEUE_REACTIVE); emit_reactive_push(b, v); });
        arm(RingCont, "seed.cont", [&](llvm::IRBuilder<>& b, llvm::Value* v) { seeded(b, v, RT_TRACE_QUEUE_CONT); emit_reactive_cont_push(b, v); });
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
