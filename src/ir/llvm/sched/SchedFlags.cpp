#include "ir/llvm/BodyEmitter.h"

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
void DesignEmitter::build_sched_flags() {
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

llvm::IntegerType* Emitter::sched_word_ty() {
    return llvm::Type::getInt64Ty(ctx_);
}

llvm::StructType* Emitter::wake_ty() {
    auto* const ptr = llvm::PointerType::getUnqual(ctx_);
    return llvm::StructType::get(ctx_, { sched_word_ty(), ptr, ptr, ptr });
}

llvm::Value* BodyEmitter::wake_slot_value(uint32_t m) {
    const uint32_t aid = design_.sched_state_.proc_sched_anchor[m];
    if (aid != SignalSlot::no_anchor && aid == own_anchor_) {
        Anchor&            a    = design_.anchors_[aid];
        llvm::Value* const base = ctx_field(a, a.ctx_wake_base, b_.getInt32Ty());
        return b_.CreateAdd(base, b_.getInt32(design_.sched_state_.proc_sched_ord[m]));
    }
    if (aid != SignalSlot::no_anchor) {
        design_.taint("names the wake slot of a process of one instance");
    }
    return b_.getInt32(design_.sched_state_.wake_slot[m]);
}

llvm::Constant* DesignEmitter::sched_wake_ptr(uint32_t k, uint32_t member) {
    if (sched_state_.proc_sched_anchor[k] != SignalSlot::no_anchor) {
        taint("names the wake slot of a process of one instance");
    }
    return llvm::ConstantExpr::getInBoundsGetElementPtr(
      sched_state_.wake_gv->getValueType(), sym(sched_state_.wake_gv),
      llvm::ArrayRef<llvm::Constant*>{ b_.getInt32(0), b_.getInt32(sched_state_.wake_slot[k]), b_.getInt32(member) });
}

llvm::Constant* DesignEmitter::sched_flag_ptr(uint32_t k) {
    return sched_wake_ptr(k, 0);
}

void DesignEmitter::relayout_local_nets() {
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

} // namespace clotho::ir::backend
