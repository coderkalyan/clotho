// What the backend knows about the body it is lowering: one LLVM function, from its first
// instruction to its last. A BodyEmitter holds it.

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
#include "ir/Module.h"
#include "ir/Typing.h"
#include "ir/llvm/Frame.h"
#include "ir/llvm/LValue.h"
#include "ir/llvm/Plane.h"
#include "ir/llvm/StateLayout.h"

namespace clotho::ir::backend {

enum class BodyKind : uint8_t {
    None,    // no body: a dispatcher, a commit function, main
    Process, // a group of processes, as a coroutine (BodyEmitter::coro_) or a thunk
    Function,
    Task, // a task or a fork branch, always a coroutine
};

// What only a coroutine has. The nodes and slots live in its frame: they are placed after
// `handle`, so CoroSplit moves them there. One made on first use is null until then.
struct Coroutine {
    llvm::Instruction* id         = nullptr; // the llvm.coro.id
    llvm::Instruction* handle     = nullptr; // the llvm.coro.begin
    llvm::BasicBlock*  cleanup_bb = nullptr;
    llvm::BasicBlock*  ret_bb     = nullptr;
    llvm::BasicBlock*  trap_bb    = nullptr; // a resume after the final suspend
    // Every way out of the body ends here: a process's last steps, or a task's epilogue.
    llvm::BasicBlock* exit_bb = nullptr;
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
    // LRM 13.4.4: the thread to name around the calls of this body (Allowed: none), and
    // whether its statements that schedule test the running thread.
    CallerKind caller          = CallerKind::Allowed;
    bool       checks_schedule = false;
};

// A randomize() session open in the body (RandOp::Begin to RandOp::End), which an
// exit ends. `token` holds 0 where the Begin was not reached.
struct OpenSession {
    llvm::AllocaInst* token;
    struct Landing {
        llvm::BasicBlock* to;
        llvm::BasicBlock* landing;
    };
    std::vector<Landing> leave = {};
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

} // namespace clotho::ir::backend
