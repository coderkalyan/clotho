// What the backend knows about the body it is lowering: one LLVM function, from its first
// instruction to its last. Backend::BodyScope makes it anew for each body.

#pragma once

#include <cassert>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include <ankerl/unordered_dense.h>

#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Value.h>

#include "ir/InternPool.h"
#include "ir/Ir.h"
#include "ir/Typing.h"
#include "ir/llvm/Frame.h"
#include "ir/llvm/LValue.h"
#include "ir/llvm/Plane.h"
#include "ir/llvm/StateLayout.h"

namespace clotho::ir::backend {

enum class BodyKind : uint8_t {
    None,    // no body: a dispatcher, a commit function, main
    Process, // a group of processes, as a coroutine (BodyState::coro_) or a thunk
    Function,
    Task, // a task or a fork branch, always a coroutine
};

// What only a coroutine has. The nodes and slots live in its frame: they are placed after
// `handle`, so CoroSplit moves them there. One made on first use is null until then.
struct Coroutine {
    llvm::Instruction* handle     = nullptr; // the llvm.coro.begin
    llvm::BasicBlock*  cleanup_bb = nullptr;
    llvm::BasicBlock*  ret_bb     = nullptr;
    // Where a process ends, and a task's copy-out and wake of its caller.
    llvm::BasicBlock* final_bb    = nullptr;
    llvm::BasicBlock* epilogue_bb = nullptr;
    // Where a program `initial` runs LRM 24.3's end-of-`initial` rules (emit_program_end).
    llvm::BasicBlock* program_end_bb = nullptr;
    // Null when the frame is not registered with the collector.
    llvm::Value* gc_frame_node = nullptr;
    // This activation's node on its thread's activation stack (LRM 9.7), or null in a
    // body that is not part of a thread.
    llvm::Value* acts_node = nullptr;
    // This activation's node on its task's `disable` list, or null when the task is not a target.
    llvm::Value* disable_node = nullptr;
    // A fork branch's nodes on the lists of the blocks and tasks around its fork, by target.
    std::vector<std::pair<uint32_t, llvm::Value*>> fork_disable_nodes;
    // Per targeted named block: its list node.
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> block_nodes;
    // Event waiter nodes, by event index within a wait (event_wait_node).
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> event_wait_nodes;
    ankerl::unordered_dense::map<uint32_t, llvm::Value*> sync_nodes;
    llvm::AllocaInst*                                    awaiter = nullptr;
    // The record of the task call it is blocked in (record_slot).
    llvm::AllocaInst* record = nullptr;
    // Reused across `join` sites; join_any and join_none heap-allocate per site.
    llvm::AllocaInst* fork_record = nullptr;
    // The heap join record it is parked on (fork_live_slot).
    llvm::Value* fork_live = nullptr;
    llvm::Value* home_ptr  = nullptr;
};

// What only a function has: its one way out.
struct FunctionExit {
    llvm::BasicBlock* copyout_bb  = nullptr;
    llvm::BasicBlock* teardown_bb = nullptr;
    llvm::AllocaInst* result      = nullptr; // null for a void function
};

// What the instructions of one member have lowered to. A fused group lowers several processes
// into one LLVM function, each with its own; every other body has one member.
struct MemberState {
    std::vector<Plane>                  values;
    std::vector<std::optional<Guarded>> lvals;
    // The type of every instruction (ir/Typing.h).
    std::vector<ValueType> types;
    // rt_string handle pointers of string-valued instructions, parallel to
    // `values` (a string never flows as a Plane).
    std::vector<llvm::Value*> strs;
    // The storage a container-valued call or an aggregate element read returns into.
    std::vector<llvm::Value*> dynarr_rets;
    std::vector<llvm::Value*> agg_elem_rets;
    // The temporaries, released at the body's exits.
    std::vector<llvm::Value*>                 str_temps;
    std::vector<std::pair<llvm::Value*, Ref>> dynarr_temps;
    std::vector<std::pair<llvm::Value*, Ref>> agg_elem_temps;
    // In a thunk, the block its $finish exits share, built by the first of them
    // (emit_finish_exit). It releases this member's temporaries.
    llvm::BasicBlock* finish_bb = nullptr;
};

// `remote` is kNoDisableTarget for purely lexical targets.
struct OpenNamedBlock {
    uint32_t          label;
    uint32_t          remote;
    llvm::Value*      node;
    llvm::BasicBlock* end;
    struct Landing {
        llvm::BasicBlock* to;
        size_t            floor;
        llvm::BasicBlock* landing;
    };
    std::vector<Landing> leave = {};
    // LRM 9.7.
    bool              ends_thread = false;
    llvm::BasicBlock* kill        = nullptr;
};

// The dump-var touch of the store being serviced, while service_wait_queue
// offers it to the Any bucket's scan; `taken` once a scan carries it.
struct VcdFold {
    Signal  sig;
    int32_t base  = -1;
    bool    taken = false;
};

// Backend derives from it, so the members read as Backend's own.
struct BodyState {
    // -- What is being lowered --

    BodyKind                    kind_ = BodyKind::None;
    std::optional<Coroutine>    coro_;    // a task, and a process that is not a thunk
    std::optional<FunctionExit> fn_exit_; // a function
    MemberState                 member_;

    const Ir* ir_ = nullptr;
    // The instruction being lowered, for reports that name it.
    Index cur_inst_ = Index{ 0 };
    // The function or task (in_subroutine).
    const Function* cur_fn_         = nullptr;
    uint32_t        cur_proc_scope_ = Process::no_scope;
    // Set while lowering a PreInit process: its stores apply variable declaration
    // initializers and must generate no events, so wait-queue servicing is skipped.
    bool silent_stores_ = false;
    bool runs_once_     = false;
    // LRM 24.3.
    bool in_program_body_ = false;
    // LRM 24.3.1. Kept separate from in_program_body_ (only `initial` counts toward implicit finish).
    bool in_reactive_home_body_ = false;
    bool in_reactive_home_fn_   = false;
    // LRM 24.3.1, 24.5, 16.17.
    bool body_home_is_runtime_ = false;
    // LRM 24.3.
    static constexpr uint32_t kNoProgramInst    = ~0u;
    uint32_t                  cur_program_inst_ = kNoProgramInst;
    // The deferred-assertion generation counter's group (-1 = none).
    int32_t cur_defer_group_ = -1;
    // Whether the body is subscribed statically (subscribed_statically).
    // emit_arm_wake_word asserts it is not: its entry would wake the body at the park.
    bool static_sub_body_ = false;

    // -- The LLVM function and what it is passed --

    llvm::Function* fn_    = nullptr;
    llvm::Value*    state_ = nullptr;
    llvm::Value*    wheel_ = nullptr;
    // The instance whose code it is, its record, and the process's ordinal in the unit.
    uint32_t     own_anchor_  = SignalSlot::no_anchor;
    llvm::Value* own_ctx_     = nullptr;
    uint32_t     own_ordinal_ = 0;
    // LRM 18.13. Never null while a body lowers.
    llvm::Value* rng_slot_ = nullptr;
    // LRM 9.7. Null in designs without `process`.
    llvm::Value* pcb_ = nullptr;
    // LRM 24.3.1.
    llvm::Value* home_arg_ = nullptr;
    // The scheduled flag: the wake word of its slot in clotho.wake
    // for a process, or a frame-resident alloca for a task.
    llvm::Value* sched_ptr_ = nullptr;
    // In a task or function that needs the generation: the frame slot
    // holding the pointer read at entry (a fork child's own cell), else null.
    llvm::Value* gen_slot_ = nullptr;
    // LLVM arg index of each formal (see param_indices) -- string formals make
    // the stride non-uniform.
    std::vector<uint32_t> param_llvm_index_;
    // The subroutine's locals: one field of frame_ty_ each, in order.
    llvm::StructType*       frame_ty_ = nullptr;
    llvm::Value*            frame_    = nullptr;
    std::vector<FrameSlot>  frame_slots_;
    std::vector<RefBinding> ref_ptr_;
    // In a thunk: the nets no other group reads, which have no state slot.
    std::unordered_map<uint32_t, llvm::Value*> local_alloca_;
    // Keyed on its llvm::Function: one emitted from within a body (emit_ref_wake_thunk) makes its own.
    llvm::Value* gc_mutator_cur_ = nullptr;

    // -- Where in the body lowering is --

    // Innermost-first stack of the enclosing loops' (step, exit) blocks; a
    // `continue` branches to `.first`, a `break` to `.second`.
    std::vector<std::pair<llvm::BasicBlock*, llvm::BasicBlock*>> loop_targets_;
    // block_targets_.size() when each loop of loop_targets_ was entered: a `break` or
    // `continue` leaves every targeted block opened inside the loop (leave_blocks).
    std::vector<size_t>         loop_block_depth_;
    std::vector<OpenNamedBlock> block_targets_;
    // Another instance's record that place accesses go through (CtxOverride).
    llvm::Value*           ctx_override_        = nullptr;
    uint32_t               ctx_override_anchor_ = SignalSlot::no_anchor;
    std::optional<VcdFold> vcd_fold_;
    // Missing a bracket around a waited-on string write fails the build instead of hanging waiters.
    uint32_t str_chg_open_ = 0;
    // The instruction lower_region is lowering and how many GenSites it has added
    // so far; gen_inst_ is kNoGenInst outside one (a commit function, a dispatcher).
    static constexpr uint32_t kNoGenInst = UINT32_MAX;
    uint32_t                  gen_inst_  = kNoGenInst;
    uint32_t                  gen_seq_   = 0;

    // -- The NBA blocks it opens --

    // Keyed on source-IR segment epoch, not LLVM basic block (4-state ops split blocks mid-statement).
    uint32_t cur_seg_epoch_   = 0;
    int64_t  cur_block_epoch_ = -1; // epoch cur_block_id_ was opened at (-1: none)
    uint32_t cur_block_id_    = 0;
    // The first of them (-1 until one opens); block_register keys its ctx-relative ids off it.
    int64_t group_first_block_ = -1;
    // The subroutine's ordinal in its unit, whose first NBA block
    // id is the record field at Anchor::ctx_subblk_base + it.
    uint32_t cur_sub_ordinal_ = 0;

    bool in_subroutine() const {
        return kind_ == BodyKind::Function || kind_ == BodyKind::Task;
    }

    Coroutine& coro() {
        assert(coro_.has_value() && "only a coroutine parks or has a frame");
        return *coro_;
    }
    const Coroutine& coro() const {
        assert(coro_.has_value() && "only a coroutine parks or has a frame");
        return *coro_;
    }
};

} // namespace clotho::ir::backend
