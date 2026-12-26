// The v1 scheduler's codegen state: ring and queue globals, wait-queue and
// event-queue tables, wake table, program-instance exit tables, timing-wheel
// global, and run-once tables.

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/GlobalVariable.h>
#include <llvm/IR/Value.h>

#include "ir/Module.h"

namespace clotho::ir::backend {

struct SchedGroup {
    std::vector<uint32_t>  rows;
    std::vector<WaitEvent> events;
    uint32_t               front = 0;
    bool                   thunk = false;
};

struct SchedState {
    // The timing wheel's storage (clotho.wheel). A global so a function body, which
    // has no wheel parameter, can still read the clock.
    llvm::GlobalVariable*   wheel_gv     = nullptr;

    std::vector<std::vector<uint32_t>> program_inst_procs;

    std::vector<uint32_t>              program_inst_of_proc;

    // Per FunctionId: the program instance whose `initial`s reach that subroutine,
    // kNoProgramInst for none, kAmbiguousProgramInst for more than one owner.
    std::vector<uint32_t> program_exit_owner;

    llvm::GlobalVariable*               active_gv         = nullptr;

    llvm::GlobalVariable*               active_head_gv    = nullptr;

    llvm::GlobalVariable*               active_tail_gv    = nullptr;

    llvm::GlobalVariable*               osc_count_gv      = nullptr;

    // Set by the active drain around a thunk call: only then may a thunk's return
    // pop the active queue (emit_thunk_return); other callers see it clear.
    llvm::GlobalVariable*               active_chain_gv   = nullptr;

    llvm::GlobalVariable*               inactive_gv       = nullptr;

    llvm::GlobalVariable*               inactive_top_gv   = nullptr;

    // LRM 4.4.2.6, 4.4.2.7.
    llvm::GlobalVariable*               reactive_gv       = nullptr;

    llvm::GlobalVariable*               reactive_head_gv  = nullptr;

    llvm::GlobalVariable*               reactive_tail_gv  = nullptr;

    llvm::GlobalVariable*               re_inactive_gv    = nullptr;

    llvm::GlobalVariable*               re_inactive_top_gv = nullptr;

    llvm::GlobalVariable*               reactive_cont_gv      = nullptr;

    llvm::GlobalVariable*               reactive_cont_head_gv = nullptr;

    llvm::GlobalVariable*               reactive_cont_tail_gv = nullptr;

    llvm::ArrayType*                    queue_arr_ty      = nullptr;

    uint32_t                            active_mask       = 0;

    llvm::GlobalVariable*               ring_mask_gv      = nullptr; // active_mask as a constant global

    // Indexed [signal][edge] (0=pos, 1=neg, 2=any). `sta_list` index 0 is the shared empty list.
    std::vector<std::array<uint32_t, 3>>               sta_list;

    std::vector<uint64_t>                              sta_table;

    llvm::GlobalVariable*                              sta_table_gv = nullptr;

    // Next free entry per (signal, edge) list, handed out by the seed's
    // subscriptions (plan_static_subscribe).
    std::vector<std::array<uint32_t, 3>>               sta_next;

    // Must stay uniform across twins and virtual interface instances.
    std::vector<std::array<bool, 3>>                   sta_has;

    std::vector<std::array<llvm::GlobalVariable*, 3>>  wait_dyn_gv;

    std::vector<std::array<llvm::ArrayType*, 3>>       wait_dyn_ty;

    std::vector<std::array<llvm::GlobalVariable*, 3>>  wait_dyn_len_gv;

    // Sentinel object so waits and `.triggered` on a null event handle need no branch.
    llvm::GlobalVariable*                              event_null_gv = nullptr;

    llvm::GlobalVariable*                              event_nodes_gv = nullptr;

    llvm::ArrayType*                                   event_nodes_arr_ty = nullptr;

    uint32_t                                           event_node_next = 0;

    // Head of the chain of events a collection triggers (clotho.event_pend_head).
    llvm::GlobalVariable*                              event_pend_head_gv = nullptr;

    llvm::GlobalVariable* chg_shared_gv = nullptr;

    llvm::ArrayType*      chg_shared_ty = nullptr;

    std::vector<uint32_t>               wake_slot;

    // By instance: its first wake slot, and how many processes it has.
    std::vector<uint32_t> wake_base;
    std::vector<uint32_t> n_owned;

    // The wake slots of every process (clotho.wake), indexed by wake slot.
    llvm::GlobalVariable*               wake_gv      = nullptr;

    uint32_t                            n_wake       = 0;

    // The table of each activation emit_run_once has built, with its row count:
    // the Preponed table is walked from two sites and built once.
    std::map<Activation, std::pair<llvm::GlobalVariable*, uint32_t>> run_tables;

    std::vector<uint32_t> group_unit_anchor;

    std::vector<uint32_t> group_unit_ordinal;

    // Process indices in static-subscription order (compute_subscription_order).
    std::vector<uint32_t>               sub_order;

    std::vector<std::vector<uint32_t>>  wake_adj;

    std::vector<uint8_t>                scc_nontrivial;

    // Sizes of the groups the comb-fusion pass formed (measurement only, for
    // the `--stat=comb-fuse` probe).
    std::vector<uint32_t>               comb_group_sizes;

    // Gated comb members (trig_bit) and members left out of their comb group for
    // want of a trigger bit, counted per unit (measurement only, `--stat=comb-fuse`).
    uint32_t comb_gated   = 0;

    uint32_t comb_evicted = 0;

    std::vector<std::vector<uint32_t>>  groups;

    std::vector<uint32_t>               group_of;

    std::vector<std::vector<WaitEvent>> group_events;

    std::vector<bool>                   thunk_group;

    // Per process: an event net (Process::event_net) that is evaluated in place (EventNets.cpp).
    // It is never queued.
    std::vector<bool> event_net;

    // Per process: such a net that releases an update or triggers an event, so that the NBA region
    // does not hold its evaluation.
    std::vector<bool> event_net_in_pass;

    // Per signal: written by such a process.
    std::vector<bool> event_net_target;

    uint32_t n_event_nets = 0;

    // Some event net releases something, so each change of a signal is a moment of its own.
    bool event_net_triggers = false;

    // BodyEmitter::NetHold in force.
    llvm::GlobalVariable* event_net_hold_gv = nullptr;

    // Never shares a schedule group with other rows.
    std::vector<bool>                   group_comb;

    // LRM 4.3, 9.4.2.
    std::vector<uint32_t> trig_bit;

    // Some comb member of the design is gated: only then do static list entries
    // carry trigger bits, so a design without one pays nothing for them.
    bool triggers = false;

    llvm::Value*                               group_trig = nullptr;

    std::unordered_map<uint32_t, llvm::Value*> chg_track;

    std::vector<SchedGroup>             sched;

    std::vector<uint32_t>               sched_of;

    std::vector<uint32_t>               proc_sched_anchor;

    std::vector<uint32_t>               proc_sched_ord;
};

} // namespace clotho::ir::backend
