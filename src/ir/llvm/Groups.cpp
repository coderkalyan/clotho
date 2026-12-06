// Fusion groups, formed per unit, and the schedule groups that let the groups of
// several instances share one subscription.

#include "ir/llvm/Backend.h"

#include <functional>
#include <map>
#include <queue>
#include <set>
#include <tuple>

#include <llvm/Analysis/CaptureTracking.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/MDBuilder.h>
#include <llvm/IR/Operator.h>

namespace clotho::ir::backend {

namespace {

// A process's (signal, edge) events as a sorted, deduplicated list: what two
// processes must agree on to share a wake set.
using EventSet = std::vector<std::pair<uint32_t, uint32_t>>;

EventSet canonical_events(const std::vector<WaitEvent>& evs) {
    EventSet key;
    key.reserve(evs.size());
    for (const WaitEvent& w : evs) {
        key.emplace_back(static_cast<uint32_t>(w.signal), static_cast<uint32_t>(w.edge));
    }
    std::sort(key.begin(), key.end());
    key.erase(std::unique(key.begin(), key.end()), key.end());
    return key;
}

// Whether one run of a body may store some signal more than once: two stores with
// one root, or any store in a body with a loop, which may repeat it. Coarse on
// purpose, since a false yes only gates a member that did not need it; a store of
// a frame local is no event and does not count.
bool may_store_twice(const Ir& ir) {
    bool                  loop = false;
    std::vector<uint32_t> roots;
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        switch (ir.tag(i)) {
            case Inst::Tag::Loop:
                loop = true;
                break;
            case Inst::Tag::Store: {
                const Index root = lvalue_root(ir, ir.payload(i).binary.l).root;
                if (ir.tag(root) == Inst::Tag::Signal) {
                    roots.push_back(static_cast<uint32_t>(ir.payload(root).signal));
                }
                break;
            }
            default:
                break;
        }
    }
    if (loop && !roots.empty()) {
        return true;
    }
    std::sort(roots.begin(), roots.end());
    return std::adjacent_find(roots.begin(), roots.end()) != roots.end();
}

// A fusion group of a unit: def-local process ordinals in the order the group
// runs them. The same list instantiates in every instance of the unit.
struct UnitGroup {
    std::vector<uint32_t> ords;
    // Formed by comb fusion (more than one member, different sensitivities).
    bool comb = false;
    // Parallel to `ords` in a comb group: each member's trigger bit in the group's
    // wake word, 0 for a member that is not gated (Backend::trig_bit_).
    std::vector<uint32_t> bits;
};

// The processes of one unit's instances, by def-local ordinal, and what the
// groups of the unit are. A process that belongs to no instance forms a unit of
// one pseudo-instance (anchor no_anchor).
struct Unit {
    std::vector<uint32_t>              anchors;
    std::vector<std::vector<uint32_t>> procs; // [instance][ordinal] -> flat process index
    std::vector<UnitGroup>             ug;
    std::vector<uint32_t>              ug_of;  // ordinal -> index into ug
    std::vector<uint8_t>               thunk;  // ordinal -> lowers into a thunk
    std::vector<uint8_t>               cand;   // ordinal -> may join a comb group
    std::vector<std::vector<uint32_t>> adj;    // wake edges between ordinals, over every instance
};

// The nodes of `adj` (over 0..n-1, restricted to `live`) that sit on a cycle: a
// strongly connected component of more than one node. Iterative Tarjan.
std::vector<uint8_t> cyclic_nodes(uint32_t n, const std::vector<std::vector<uint32_t>>& adj,
                                  const std::vector<uint8_t>& live) {
    constexpr uint32_t    none = UINT32_MAX;
    std::vector<uint32_t> index(n, none);
    std::vector<uint32_t> low(n, 0);
    std::vector<uint8_t>  on_stack(n, 0);
    std::vector<uint8_t>  cyclic(n, 0);
    std::vector<uint32_t> stack;
    uint32_t              next_index = 0;
    struct Frame {
        uint32_t v;
        uint32_t child;
    };
    std::vector<Frame> dfs;
    for (uint32_t root = 0; root < n; ++root) {
        if (live[root] == 0 || index[root] != none) {
            continue;
        }
        dfs.push_back({ root, 0 });
        index[root] = low[root] = next_index++;
        stack.push_back(root);
        on_stack[root] = 1;
        while (!dfs.empty()) {
            Frame& f = dfs.back();
            if (f.child < adj[f.v].size()) {
                const uint32_t w = adj[f.v][f.child++];
                if (live[w] == 0) {
                    continue;
                }
                if (index[w] == none) {
                    index[w] = low[w] = next_index++;
                    stack.push_back(w);
                    on_stack[w] = 1;
                    dfs.push_back({ w, 0 });
                }
                else if (on_stack[w] != 0) {
                    low[f.v] = std::min(low[f.v], index[w]);
                }
                continue;
            }
            const uint32_t v = f.v;
            dfs.pop_back();
            if (!dfs.empty()) {
                low[dfs.back().v] = std::min(low[dfs.back().v], low[v]);
            }
            if (low[v] == index[v]) {
                size_t from = stack.size();
                while (stack[from - 1] != v) {
                    --from;
                }
                --from;
                const bool multi = stack.size() - from > 1;
                for (size_t i = from; i < stack.size(); ++i) {
                    on_stack[stack[i]] = 0;
                    cyclic[stack[i]]   = multi ? 1 : 0;
                }
                stack.resize(from);
            }
        }
    }
    return cyclic;
}

// The longest-path level of each live node of the DAG `adj`: how many producers
// deep it sits, so running nodes by ascending level (ties by ordinal) runs every
// producer before its consumers.
std::vector<uint32_t> dag_levels(uint32_t n, const std::vector<std::vector<uint32_t>>& adj,
                                 const std::vector<uint8_t>& live) {
    std::vector<uint32_t> indeg(n, 0);
    std::vector<uint32_t> level(n, 0);
    for (uint32_t v = 0; v < n; ++v) {
        if (live[v] == 0) {
            continue;
        }
        for (const uint32_t w : adj[v]) {
            indeg[w] += live[w] != 0 ? 1 : 0;
        }
    }
    std::priority_queue<uint32_t, std::vector<uint32_t>, std::greater<>> ready;
    for (uint32_t v = 0; v < n; ++v) {
        if (live[v] != 0 && indeg[v] == 0) {
            ready.push(v);
        }
    }
    while (!ready.empty()) {
        const uint32_t v = ready.top();
        ready.pop();
        for (const uint32_t w : adj[v]) {
            if (live[w] == 0) {
                continue;
            }
            level[w] = std::max(level[w], level[v] + 1);
            if (--indeg[w] == 0) {
                ready.push(w);
            }
        }
    }
    return level;
}

// Whether every address `ptr` can be is based on `actual`, none is, or the walk cannot
// tell: followed back through GEPs, phis and selects to `actual` or to a value that is
// not based on it -- a global, an alloca, an argument of the merged function, or a
// loaded pointer, which is never based on an argument the body does not capture.
enum class Based : uint8_t { Yes, No, Unknown };

Based based_on(llvm::Value* ptr, const llvm::Value* actual) {
    constexpr size_t                    kMaxWalk = 64;
    llvm::SmallVector<llvm::Value*, 8>  work{ ptr };
    llvm::SmallPtrSet<llvm::Value*, 16> seen;
    bool                                yes = false;
    bool                                no  = false;
    while (!work.empty()) {
        llvm::Value* const v = work.pop_back_val();
        if (!seen.insert(v).second) {
            continue;
        }
        if (seen.size() > kMaxWalk) {
            return Based::Unknown;
        }
        if (v == actual) {
            yes = true;
        } else if (auto* gep = llvm::dyn_cast<llvm::GEPOperator>(v)) {
            work.push_back(gep->getPointerOperand());
        } else if (auto* phi = llvm::dyn_cast<llvm::PHINode>(v)) {
            work.append(phi->incoming_values().begin(), phi->incoming_values().end());
        } else if (auto* sel = llvm::dyn_cast<llvm::SelectInst>(v)) {
            work.push_back(sel->getTrueValue());
            work.push_back(sel->getFalseValue());
        } else if (llvm::isa<llvm::GlobalValue, llvm::AllocaInst, llvm::Argument, llvm::LoadInst>(v)) {
            no = true;
        } else {
            return Based::Unknown;
        }
    }
    return yes && !no ? Based::Yes : !yes && no ? Based::No : Based::Unknown;
}

// The address operands of a memory access, or none for anything else.
llvm::SmallVector<llvm::Value*, 2> access_pointers(llvm::Instruction& inst) {
    if (auto* load = llvm::dyn_cast<llvm::LoadInst>(&inst)) {
        return { load->getPointerOperand() };
    }
    if (auto* store = llvm::dyn_cast<llvm::StoreInst>(&inst)) {
        return { store->getPointerOperand() };
    }
    if (auto* copy = llvm::dyn_cast<llvm::MemTransferInst>(&inst)) {
        return { copy->getRawDest(), copy->getRawSource() };
    }
    if (auto* set = llvm::dyn_cast<llvm::MemSetInst>(&inst)) {
        return { set->getRawDest() };
    }
    return {};
}

// Put the body of `call`'s callee in place of the call and delete the callee, which
// nothing else calls. The blocks move rather than being copied, the arguments become
// the call's operands, each return continues after the call, and the callee's static
// allocas join the caller's entry block, where SROA promotes them. This is what LLVM's
// inliner would do to the call, without its per-call-site cost model and without
// running the baseline function passes over the callee once on its own and again in
// the caller.
//
// A noalias argument becomes what the inliner keeps of it: a scope that every access
// based on the argument is in and every access that cannot be based on it is
// `!noalias` to, declared where the body starts. Only for an argument the body does not
// capture, so that no pointer it loads can be one based on the argument; the inliner
// asks the same question instruction by instruction.
void absorb_sole_callee(llvm::CallInst* call) {
    llvm::Function* const callee = call->getCalledFunction();
    llvm::Function* const caller = call->getFunction();
    assert(callee != nullptr && callee->hasOneUse() && callee->hasLocalLinkage() && !callee->isDeclaration() &&
           callee->getReturnType()->isVoidTy() && "a body is merged only into its one caller");
    llvm::LLVMContext& ctx = callee->getContext();
    struct Scoped {
        llvm::Value*  actual;
        llvm::MDNode* scopes;
    };
    llvm::SmallVector<Scoped, 1> scoped;
    llvm::MDBuilder              mdb(ctx);
    for (llvm::Argument& arg : callee->args()) {
        if (arg.hasNoAliasAttr() && !llvm::PointerMayBeCaptured(&arg, /*ReturnCaptures=*/false)) {
            llvm::MDNode* const domain = mdb.createAnonymousAliasScopeDomain(callee->getName());
            llvm::MDNode* const scope  = mdb.createAnonymousAliasScope(domain, arg.getName());
            scoped.push_back({ call->getArgOperand(arg.getArgNo()), llvm::MDNode::get(ctx, { scope }) });
        }
    }
    llvm::BasicBlock* const before = call->getParent();
    llvm::BasicBlock* const after  = before->splitBasicBlock(call->getIterator(), "row.done");
    for (unsigned i = 0; i < callee->arg_size(); ++i) {
        callee->getArg(i)->replaceAllUsesWith(call->getArgOperand(i));
    }
    llvm::BasicBlock* const body = &callee->getEntryBlock();
    for (auto it = body->begin(); it != body->end();) {
        llvm::Instruction& inst = *it++;
        if (auto* slot = llvm::dyn_cast<llvm::AllocaInst>(&inst); slot != nullptr && slot->isStaticAlloca()) {
            slot->moveBefore(caller->getEntryBlock().getFirstInsertionPt());
        }
    }
    llvm::SmallVector<llvm::BasicBlock*, 32> blocks;
    for (llvm::BasicBlock& bb : *callee) {
        blocks.push_back(&bb);
    }
    caller->splice(after->getIterator(), callee);
    before->getTerminator()->setSuccessor(0, body);
    for (llvm::BasicBlock* bb : blocks) {
        if (auto* ret = llvm::dyn_cast<llvm::ReturnInst>(bb->getTerminator())) {
            llvm::BranchInst::Create(after, ret->getIterator());
            ret->eraseFromParent();
        }
    }
    call->eraseFromParent();
    callee->eraseFromParent();

    for (const Scoped& s : scoped) {
        for (llvm::BasicBlock* bb : blocks) {
            for (llvm::Instruction& inst : *bb) {
                const llvm::SmallVector<llvm::Value*, 2> ptrs = access_pointers(inst);
                if (ptrs.empty()) {
                    continue;
                }
                Based all = based_on(ptrs.front(), s.actual);
                for (size_t k = 1; k < ptrs.size(); ++k) {
                    if (based_on(ptrs[k], s.actual) != all) {
                        all = Based::Unknown;
                    }
                }
                if (all == Based::Unknown) {
                    continue;
                }
                const unsigned kind = all == Based::Yes ? llvm::LLVMContext::MD_alias_scope : llvm::LLVMContext::MD_noalias;
                inst.setMetadata(kind, llvm::MDNode::concatenate(inst.getMetadata(kind), s.scopes));
            }
        }
        llvm::IRBuilder<> decl(body, body->getFirstInsertionPt());
        decl.CreateCall(
          llvm::Intrinsic::getOrInsertDeclaration(caller->getParent(), llvm::Intrinsic::experimental_noalias_scope_decl),
          { llvm::MetadataAsValue::get(ctx, s.scopes) });
    }
}

} // namespace

// S1: how an always process waits for its leading list. The list is a wait at the top of
// the process's forever loop (LRM 9.2.2, 9.4.2). A process whose body cannot arm its wake
// word (TagInfo::arms_wake) has that wait done once by the seed, as entries in the buckets
// and on the event objects of the list (subscribed_statically): the entries stay live, and
// they are inert whenever the process is elsewhere, because the word is held set from the
// wake to the re-arm before the next park (S2). A body that does arm it parks at a wait
// where the word reads "not queued", so there the entries are not inert, and the process
// waits at the top of its loop as a dynamic waiter instead (waits_at_head).
bool Backend::subscribed_statically(uint32_t k) const {
    const Process& p = mod_.processes()[k];

    return p.activation == Activation::Always && !p.wait_events.empty() && !facts_.processes[k].arms_wake;
}

bool Backend::waits_at_head(uint32_t k) const {
    const Process& p = mod_.processes()[k];

    return p.activation == Activation::Always && !p.wait_events.empty() && facts_.processes[k].arms_wake;
}

// Fusion groups. A group is ONE function lowered from a unit's code and run
// with an instance's record, so which processes fuse, in what order, and whether
// the group is a thunk are decided on the unit, never on an instance's context:
// every instance of a unit gets the same groups, in the same order, from the
// same ordinals. A group never mixes instances. What differs between instances
// (which global signal a port is bound to, what drives it, what sits in a cycle
// through the parent) enters as a fact joined over them: processes fuse only if
// they would in EVERY instance, and are left alone if they should not in ANY.
// With one instance that is exactly the decision of the instance's own context.
//
// V1 static process fusion: processes with an identical canonical sensitivity set
// and self_start flag run as one group, so the fused wake set equals every
// member's own wake set -- each body still runs exactly when its own trigger
// fires, and activation counts are unchanged by construction (no
// over-evaluation possible). Running members back-to-back fixes one of the
// LRM-allowed same-instant orders (members run in the unit's order: by ordinal).
//
// A process is fusable only when:
//  - it is an Always with a static sensitivity list;
//  - its body has no suspension point (no #delay, no intra-body @/wait, no
//    task call — a suspended fused body would stall its siblings);
//  - it does not blocking-write a signal in its own sensitivity set (the
//    write would re-wake an already-ran sibling in the unfused schedule,
//    but lands mid-body under the group's held sched flag when fused).
//
// Comb fusion merges dependent comb-eligible singletons within an instance, in
// producer-before-consumer order, to run in one activation on the union
// sensitivity (docs/design/comb-fusion.md has the LRM as-if argument). Two
// facts carry the legality: the sched flag is held across the fused body, so an
// intra-group store cannot re-enqueue the group (the downstream member already
// runs later in the same activation with final values); and change detection
// makes a spuriously-run member (pure, reads unchanged) write no changes and wake
// nobody. Groups are connected components of the wake graph so independent cones
// are never yoked together (a union sensitivity across unrelated cones would
// run every body per trigger); nontrivial SCCs (comb loops) keep re-wake fixpoint
// iteration. The wake graph is the union, over the instances, of the edges
// between processes of one instance (a wake edge to another instance's process
// is an ordinary wake: the groups are scheduled normally), so a member order
// that is topological for it is topological in every instance.
//
// Then the groups of different instances that wait on the same events become
// the rows of one schedule group (build_sched_groups).
void Backend::compute_fusion_groups() {
    const auto all    = mod_.processes();
    const auto nprocs = static_cast<uint32_t>(all.size());
    groups_.clear();
    group_of_.assign(nprocs, 0);
    group_events_.clear();
    group_comb_.clear();
    group_unit_.clear();
    group_unit_ordinal_.clear();
    group_unit_anchor_.clear();
    thunk_group_.clear();
    comb_group_sizes_.clear();
    trig_bit_.assign(nprocs, 0);
    comb_gated_   = 0;
    comb_evicted_ = 0;

    // Position of each process in sub_order_ (its scheduled rank).
    std::vector<uint32_t> pos(nprocs, 0);
    for (uint32_t i = 0; i < nprocs; ++i) {
        pos[sub_order_[i]] = i;
    }

    // Whether process k can lower into a thunk group: a suspension-free
    // always-with-sensitivity (is_simple_always) the thunk lowering may take.
    //
    // A member that can reach a $urandom draw is excluded whatever its shape:
    // a thunk has no frame to keep the xoshiro state in, so its stream would
    // restart on every activation. is_simple_always already rejects a body
    // holding a draw ITSELF (tag_info().blocks_thunk); this covers the ones
    // that reach one through a call.
    //
    // A reactive-home process is excluded too, for a tagged-pointer reason: its
    // static subscription has to carry kReactiveHomeTag (bit 1) so the wake
    // path picks the reactive ring, and a thunk "handle" is a function pointer
    // carrying the thunk tag (bit 0). The two tags are mutually exclusive by
    // construction -- see kReactiveHomeTag -- so a pointer holding both would
    // read as neither reactive (the test is bit 1 set AND bit 0 clear) nor as a
    // maskable thunk, and the drain would call two bytes past the function.
    // Costs a coroutine frame for each of a program's continuous assigns, a
    // handful of processes in a testbench; the thunk path exists for wide
    // combinational designs, which are Active-home by definition.
    //
    // The verdict is part of every fusion key below, so a group is a thunk
    // exactly when its members are.
    const auto thunkable = [&](uint32_t k) {
        return config_.thunk && facts_.processes[k].simple_always && !all[k].reactive_home && !rng_procs_[k];
    };

    // Group size is capped so one fused function cannot grow arbitrarily large
    // (function size / frame size / compile time). Rows of a schedule group are
    // not capped: they are calls, not code.
    constexpr size_t group_cap = 256;

    // -- The units: which processes are the same process in each instance.
    //
    // Flatten expands a unit's processes into every instance in the unit's own
    // order, so a process is named by its def-local ordinal (the index in the
    // instance's list, which is also its flag's index in the instance's sched
    // array). The processes of no instance are one pseudo-instance.
    std::vector<Unit> units;
    {
        std::vector<std::vector<uint32_t>> by_anchor(anchors_.size());
        std::vector<uint32_t>              of_none;
        for (uint32_t k = 0; k < nprocs; ++k) {
            const uint32_t a = proc_sched_anchor_[k];
            (a == SignalSlot::no_anchor ? of_none : by_anchor[a]).push_back(k);
        }
        ankerl::unordered_dense::map<uint32_t, uint32_t> of_design_unit;
        for (uint32_t a = 0; a < anchors_.size(); ++a) {
            if (by_anchor[a].empty()) {
                continue;
            }
            const uint32_t du = anchors_[a].unit;
            uint32_t       idx;
            if (du == InstanceScope::no_unit) {
                idx = static_cast<uint32_t>(units.size());
                units.emplace_back();
            }
            else {
                const auto [it, fresh] = of_design_unit.try_emplace(du, static_cast<uint32_t>(units.size()));
                if (fresh) {
                    units.emplace_back();
                }
                idx = it->second;
            }
            units[idx].anchors.push_back(a);
            units[idx].procs.push_back(std::move(by_anchor[a]));
        }
        if (!of_none.empty()) {
            units.emplace_back();
            units.back().anchors.push_back(SignalSlot::no_anchor);
            units.back().procs.push_back(std::move(of_none));
        }
    }
    // Instances of one unit own the same processes, shaped alike (partition
    // merges them only when their IR is identical). A unit whose instances
    // disagree anyway -- which nothing should produce -- is formed instance by
    // instance instead of trusting its ordinals.
    {
        const auto same_shape = [&](uint32_t p, uint32_t q) {
            const Process& a = all[p];
            const Process& b = all[q];
            return a.activation == b.activation && a.self_start == b.self_start &&
                   a.reactive_home == b.reactive_home && a.wait_events.size() == b.wait_events.size() &&
                   a.ir.inst_count() == b.ir.inst_count();
        };
        std::vector<Unit> checked;
        for (Unit& u : units) {
            bool uniform = true;
            for (size_t j = 1; j < u.procs.size() && uniform; ++j) {
                uniform = u.procs[j].size() == u.procs[0].size();
                for (size_t o = 0; o < u.procs[j].size() && uniform; ++o) {
                    uniform = same_shape(u.procs[0][o], u.procs[j][o]);
                }
            }
            if (uniform) {
                checked.push_back(std::move(u));
                continue;
            }
            for (size_t j = 0; j < u.procs.size(); ++j) {
                Unit one;
                one.anchors.push_back(u.anchors[j]);
                one.procs.push_back(std::move(u.procs[j]));
                checked.push_back(std::move(one));
            }
        }
        units = std::move(checked);
    }

    // -- V1: bucket fusable processes by (the canonical events in every
    // instance, self_start, reactive_home, thunkable), in ordinal order;
    // everything else is its own group.
    //
    // The events are part of the key per instance, because two ports bound to
    // one signal in one instance and to two in another are one sensitivity in
    // the first and two in the second: they fuse only if they are one in all.
    //
    // reactive_home is part of the key because a group is ONE function pushed
    // onto ONE ring: the seed loop makes a single push decision for it and its
    // static subscription records a single home tag, so fusing a program's
    // continuous assign (LRM 24.3.1, reactive-home) with a design one would
    // run half the group in the wrong region.
    for (Unit& u : units) {
        const auto m = static_cast<uint32_t>(u.procs.front().size());
        u.thunk.assign(m, 0);
        u.cand.assign(m, 0);
        u.ug_of.assign(m, 0);
        std::map<std::tuple<std::vector<uint32_t>, bool, bool, bool>, uint32_t> by_key;
        for (uint32_t o = 0; o < m; ++o) {
            const Process& p0     = all[u.procs.front()[o]];
            bool           simple = config_.fuse;
            bool           thunk  = true;
            for (const auto& pj : u.procs) {
                simple = simple && facts_.processes[pj[o]].simple_always && !facts_.processes[pj[o]].gen_counter;
                thunk  = thunk && thunkable(pj[o]);
            }
            u.thunk[o] = thunk ? 1 : 0;
            if (simple) {
                std::vector<uint32_t> events;
                for (const auto& pj : u.procs) {
                    for (const auto& [s, e] : canonical_events(all[pj[o]].wait_events)) {
                        events.push_back(s);
                        events.push_back(e);
                    }
                    events.push_back(UINT32_MAX);
                }
                auto       key = std::make_tuple(std::move(events), p0.self_start, p0.reactive_home, thunk);
                const auto it  = by_key.find(key);
                if (it != by_key.end() && u.ug[it->second].ords.size() < group_cap) {
                    u.ug[it->second].ords.push_back(o);
                    u.ug_of[o] = it->second;
                    continue;
                }
                by_key[std::move(key)] = static_cast<uint32_t>(u.ug.size());
            }
            u.ug_of[o] = static_cast<uint32_t>(u.ug.size());
            u.ug.push_back({ { o }, false });
        }
    }

    // -- Comb fusion: every comb-eligible process of an instance joins one group,
    // run in producer-before-consumer order (docs/design/comb-fusion.md).
    if (config_.fuse && config_.comb_fuse && nprocs >= 2) {
        // Candidates: comb-eligible, joined over the instances (eligible in all,
        // on no cycle in any). The wake graph over ordinals is the union, over
        // the instances, of the edges between two processes of one instance; a
        // cycle only the union closes (one instance wires A before B, another B
        // before A) leaves no order that works for both, so those processes stay
        // on the re-wake path too.
        // Writers of each signal, for the segment keys below.
        std::vector<std::vector<uint32_t>> writers(mod_.signals().size());
        for (uint32_t k = 0; k < nprocs; ++k) {
            for (const Signal s : facts_.processes[k].body.writes) {
                writers[static_cast<uint32_t>(s)].push_back(k);
            }
        }
        for (Unit& u : units) {
            const auto m = static_cast<uint32_t>(u.procs.front().size());
            for (uint32_t o = 0; o < m; ++o) {
                bool ok = true;
                for (const auto& pj : u.procs) {
                    ok = ok && scc_nontrivial_[pj[o]] == 0 && facts_.processes[pj[o]].comb_fuse == CombFuse::Eligible;
                }
                u.cand[o] = ok ? 1 : 0;
            }
            u.adj.assign(m, {});
            for (size_t j = 0; j < u.procs.size(); ++j) {
                for (uint32_t o = 0; o < m; ++o) {
                    if (u.cand[o] == 0) {
                        continue;
                    }
                    for (const uint32_t q : wake_adj_[u.procs[j][o]]) {
                        if (proc_sched_anchor_[q] == u.anchors[j] && u.cand[proc_sched_ord_[q]] != 0) {
                            u.adj[o].push_back(proc_sched_ord_[q]);
                        }
                    }
                }
            }
            for (auto& a : u.adj) {
                std::sort(a.begin(), a.end());
                a.erase(std::unique(a.begin(), a.end()), a.end());
            }
            const std::vector<uint8_t> cyclic = cyclic_nodes(m, u.adj, u.cand);
            for (uint32_t o = 0; o < m; ++o) {
                u.cand[o] = cyclic[o] != 0 ? 0 : u.cand[o];
            }

            // One group per segment (docs/design/comb-fusion.md, "Eligibility and grouping"): a
            // candidate's key is the set of the instance's comb inputs it reaches
            // backward through candidates. A comb input is a signal it waits on that
            // another instance writes, or that a comb process of its own instance
            // left out of the group writes (one on a cycle); a register (written by
            // a clocked or initial process of the instance) ends the walk. Splitting
            // by exact key is what lets a parent's logic before and after a child
            // run in separate groups, so the scheduler can run the child between
            // them instead of the whole instance twice.
            //
            // A signal is named in a key by where the unit first reads it, (ordinal,
            // position in its wait list): unit code, so the same in every instance.
            // The keys are joined over the instances, as the candidates are.
            const std::vector<uint32_t> level = dag_levels(m, u.adj, u.cand);
            std::vector<uint32_t>       topo;
            for (uint32_t o = 0; o < m; ++o) {
                if (u.cand[o] != 0) {
                    topo.push_back(o);
                }
            }
            std::sort(topo.begin(), topo.end(), [&](uint32_t a, uint32_t b) {
                return level[a] != level[b] ? level[a] < level[b] : a < b;
            });
            std::vector<std::vector<uint64_t>> key(m);
            for (size_t j = 0; j < u.procs.size(); ++j) {
                const uint32_t anchor   = u.anchors[j];
                const auto     is_input = [&](uint32_t s) {
                    for (const uint32_t w : writers[s]) {
                        if (proc_sched_anchor_[w] != anchor) {
                            return true;
                        }
                        if (u.cand[proc_sched_ord_[w]] == 0 && facts_.processes[w].comb_fuse == CombFuse::Eligible) {
                            return true;
                        }
                    }
                    return false;
                };
                std::map<uint32_t, uint64_t>       name;
                std::vector<std::vector<uint64_t>> k_j(m);
                for (const uint32_t o : topo) {
                    const auto& evs = all[u.procs[j][o]].wait_events;
                    for (uint32_t p = 0; p < evs.size(); ++p) {
                        const auto s = static_cast<uint32_t>(evs[p].signal);
                        if (is_input(s)) {
                            const auto [it, fresh] = name.emplace(s, (static_cast<uint64_t>(o) << 32) | p);
                            k_j[o].push_back(it->second);
                        }
                    }
                }
                for (const uint32_t o : topo) {
                    std::sort(k_j[o].begin(), k_j[o].end());
                    k_j[o].erase(std::unique(k_j[o].begin(), k_j[o].end()), k_j[o].end());
                    for (const uint32_t q : u.adj[o]) {
                        if (u.cand[q] != 0) {
                            k_j[q].insert(k_j[q].end(), k_j[o].begin(), k_j[o].end());
                        }
                    }
                    key[o].insert(key[o].end(), k_j[o].begin(), k_j[o].end());
                }
            }
            using Class = std::tuple<bool, bool, uint8_t, std::vector<uint64_t>>;
            std::map<Class, std::vector<uint32_t>> classes;
            for (const uint32_t o : topo) {
                std::sort(key[o].begin(), key[o].end());
                key[o].erase(std::unique(key[o].begin(), key[o].end()), key[o].end());
                const Process& p = all[u.procs.front()[o]];
                classes[{ p.self_start, p.reactive_home, u.thunk[o], std::move(key[o]) }].push_back(o);
            }
            bool merged = false;
            for (auto& [cls, c] : classes) {
                if (c.size() < 2) {
                    continue;
                }
                std::sort(c.begin(), c.end(), [&](uint32_t a, uint32_t b) {
                    return level[a] != level[b] ? level[a] < level[b] : a < b;
                });
                // Gated members: one whose body may store a signal twice in a run runs
                // only when its own trigger fired, and holds one bit of the group's wake
                // word for it (trig_bit_). A member past the word's bits leaves the group
                // and runs on its own subscription, as it would unfused.
                UnitGroup g;
                g.comb         = true;
                uint32_t gated = 0;
                for (const uint32_t o : c) {
                    bool twice = false;
                    for (const auto& pj : u.procs) {
                        twice = twice || may_store_twice(all[pj[o]].ir);
                    }
                    std::erase(u.ug[u.ug_of[o]].ords, o);
                    if (twice && gated == kTriggerBits) {
                        ++comb_evicted_;
                        u.ug.push_back({ { o }, false, {} });
                        continue;
                    }
                    gated += twice ? 1 : 0;
                    g.ords.push_back(o);
                    g.bits.push_back(twice ? 1u << gated : 0u);
                }
                comb_gated_ += gated;
                u.ug.push_back(std::move(g));
                merged = true;
            }
            if (merged) {
                std::erase_if(u.ug, [](const UnitGroup& g) { return g.ords.empty(); });
            }
        }
    }

    // -- Instantiate: every instance of a unit gets the unit's groups. Groups are
    // numbered by their first process (declaration order, as the seed loop and
    // the subscription order expect), and a group's number in its unit -- the
    // key the unit-code statistic compares by -- is its position among the unit's
    // groups by first ordinal.
    struct Placed {
        uint32_t              unit;
        uint32_t              ordinal;
        uint32_t              anchor;
        bool                  comb;
        bool                  thunk;
        std::vector<uint32_t> procs;
        std::vector<uint32_t> bits;
    };
    std::vector<Placed> placed;
    for (uint32_t ui = 0; ui < units.size(); ++ui) {
        Unit& u = units[ui];
        const auto first_ord = [](const UnitGroup& g) { return *std::min_element(g.ords.begin(), g.ords.end()); };
        std::sort(u.ug.begin(), u.ug.end(),
                  [&](const UnitGroup& a, const UnitGroup& b) { return first_ord(a) < first_ord(b); });
        for (size_t j = 0; j < u.procs.size(); ++j) {
            for (uint32_t t = 0; t < u.ug.size(); ++t) {
                Placed p{ .unit    = ui,
                          .ordinal = t,
                          .anchor  = u.anchors[j],
                          .comb    = u.ug[t].comb,
                          .thunk   = u.thunk[u.ug[t].ords.front()] != 0,
                          .procs   = {},
                          .bits    = u.ug[t].bits };
                for (const uint32_t o : u.ug[t].ords) {
                    p.procs.push_back(u.procs[j][o]);
                }
                placed.push_back(std::move(p));
            }
        }
    }
    const auto first_proc = [](const Placed& p) { return *std::min_element(p.procs.begin(), p.procs.end()); };
    std::stable_sort(placed.begin(), placed.end(),
                     [&](const Placed& a, const Placed& b) { return first_proc(a) < first_proc(b); });

    groups_.reserve(placed.size());
    for (Placed& p : placed) {
        const auto g = static_cast<uint32_t>(groups_.size());
        for (size_t i = 0; i < p.procs.size(); ++i) {
            group_of_[p.procs[i]] = g;
            trig_bit_[p.procs[i]] = p.bits.empty() ? 0 : p.bits[i];
        }
        group_unit_.push_back(p.unit);
        group_unit_ordinal_.push_back(p.ordinal);
        group_unit_anchor_.push_back(p.anchor);
        group_comb_.push_back(p.comb);
        thunk_group_.push_back(p.thunk);
        if (p.comb) {
            comb_group_sizes_.push_back(static_cast<uint32_t>(p.procs.size()));
        }
        groups_.push_back(std::move(p.procs));
    }
    triggers_ = std::any_of(trig_bit_.begin(), trig_bit_.end(), [](uint32_t b) { return b != 0; });

    // A group subscribes the events of its members: the canonical deduped union
    // for a fused group, the member's raw list for a singleton (V1 groups: the
    // union equals the front member's set). A comb group runs every member in
    // producer-before-consumer order on each activation, so a signal only its own
    // members write never needs to wake it: its subscription is the union less
    // those. Writers are direct stores; comb members make no calls
    // (CombFuse::HasCall).
    group_events_.resize(groups_.size());
    std::vector<std::vector<uint32_t>> writers_of(mod_.signals().size());
    for (uint32_t k = 0; k < all.size(); ++k) {
        for (const Signal s : facts_.processes[k].body.writes) {
            auto& ws = writers_of[static_cast<uint32_t>(s)];
            if (std::find(ws.begin(), ws.end(), k) == ws.end()) {
                ws.push_back(k);
            }
        }
    }
    for (uint32_t g = 0; g < groups_.size(); ++g) {
        if (groups_[g].size() == 1) {
            // Only a statically subscribed group subscribes (the seed loop in
            // emit_active_run). A Preponed or Observed process may still carry
            // wait_events naming the edge its own body tests for, but it is run
            // explicitly and never woken; a process that waits at its head is woken
            // through the dynamic buckets (wait_counts). wait_counts sizes the
            // static lists from this list, and a list's scan walks every entry up
            // to that count, so leaving those events here would reserve an entry
            // nothing ever fills.
            if (subscribed_statically(groups_[g].front())) {
                group_events_[g] = all[groups_[g].front()].wait_events;
            }
            continue;
        }
        std::vector<WaitEvent> evs;
        for (const uint32_t m : groups_[g]) {
            evs.insert(evs.end(), all[m].wait_events.begin(), all[m].wait_events.end());
        }
        std::set<uint32_t> own;
        if (group_comb_[g]) {
            const std::set<uint32_t> members(groups_[g].begin(), groups_[g].end());
            for (const uint32_t m : groups_[g]) {
                for (const Signal s : facts_.processes[m].body.writes) {
                    const auto& ws = writers_of[static_cast<uint32_t>(s)];
                    if (std::all_of(ws.begin(), ws.end(), [&](uint32_t w) { return members.contains(w); })) {
                        own.insert(static_cast<uint32_t>(s));
                    }
                }
            }
        }
        for (const auto& [s, e] : canonical_events(evs)) {
            if (!own.contains(static_cast<uint32_t>(s))) {
                group_events_[g].push_back(WaitEvent{ static_cast<Signal>(s), static_cast<Edge>(e) });
            }
        }
    }
    build_sched_groups(pos);
}

// The schedule groups: what the seed loop creates one handle for and subscribes
// once. Fusion groups of one or several instances that wait on the very same
// (signal, edge) set (every instance's clocked group on one shared clock) are
// the ROWS of one schedule group: one subscription, one scheduled flag, one
// dispatcher running each row's group function with that row's instance record.
// Every instance of a unit forms the same rows, so which schedule group a unit's
// group lands in is the only thing that varies, and it is link glue.
//
// Only thunk groups share, and only the ones whose members all wait on the same
// events (everything but a comb group): a member of such a group never writes a
// signal of that set, so no row can be woken by another's store, whatever order
// they run in. A comb group's members wake each other by design and are ordered
// for it, within their instance only. It is its own schedule group.
void Backend::build_sched_groups(const std::vector<uint32_t>& pos) {
    const auto all = mod_.processes();
    sched_.clear();
    sched_of_.assign(groups_.size(), 0);
    std::map<std::tuple<EventSet, bool, bool>, uint32_t> shared;
    // Speculation proof of concept (CLOTHO_SPEC_NO_SHARE): every group its own
    // schedule group, so each row gets a unit entry the tier-up can swap.
    const bool share = std::getenv("CLOTHO_SPEC_NO_SHARE") == nullptr;
    for (uint32_t g = 0; g < groups_.size(); ++g) {
        const Process& front = all[groups_[g].front()];
        if (share && thunk_group_[g] && !group_comb_[g] && !group_events_[g].empty()) {
            auto       key = std::make_tuple(canonical_events(group_events_[g]), front.self_start, front.reactive_home);
            const auto [it, fresh] = shared.try_emplace(std::move(key), static_cast<uint32_t>(sched_.size()));
            if (!fresh) {
                sched_[it->second].rows.push_back(g);
                sched_of_[g] = it->second;
                continue;
            }
        }
        sched_of_[g] = static_cast<uint32_t>(sched_.size());
        sched_.push_back(SchedGroup{ .rows = { g } });
    }
    // Rows run in scheduled-rank order (the order the unfused FIFO would have
    // popped them); the group subscribes at its earliest member's rank.
    const auto rank = [&](uint32_t g) {
        uint32_t r = UINT32_MAX;
        for (const uint32_t k : groups_[g]) {
            r = std::min(r, pos[k]);
        }
        return r;
    };
    for (SchedGroup& sg : sched_) {
        std::stable_sort(sg.rows.begin(), sg.rows.end(), [&](uint32_t a, uint32_t b) { return rank(a) < rank(b); });
        sg.front = groups_[sg.rows.front()].front();
        sg.thunk = thunk_group_[sg.rows.front()];
        if (sg.rows.size() == 1) {
            sg.events = group_events_[sg.rows.front()];
            continue;
        }
        for (const auto& [s, e] : canonical_events(group_events_[sg.rows.front()])) {
            sg.events.push_back(WaitEvent{ static_cast<Signal>(s), static_cast<Edge>(e) });
        }
    }
}
// The function the scheduler holds for each schedule group: the coroutine ramp
// of a coroutine group, and for a thunk group the entry that runs its rows.
//
//   entry(wake, record, wheel):
//     row_1(record_1, wheel) ... row_n(record_n, wheel)
//     wake word = 0                             re-arm: ready to be woken
//
// A thunk group's handle is the address of its wake slot in clotho.wake (the wake
// word, the handle itself, the entry and the record: StateLayout.cpp,
// build_sched_flags), and the drain hands the entry that slot and the record it
// finds there. So the entry owns the group's scheduled flag, held across
// every row: a store of any row finds the group queued and cannot re-enqueue it;
// that is the timeline a fused body has always had. A row is a group function
// taking its instance's record, which addresses everything of its own instance
// through it, and the wake word through the pointer it is passed.
//
// A group of one row is the unit's code: its entry sits in the row's unit
// module, once per row function however many instances run it, and runs the row
// with the record it is handed. A row that only its entry runs is moved into it
// once every entry exists (absorb_sole_callee), so the baseline pipeline sees one
// function per group, not a body and a wrapper for its inliner to merge. No code
// of root is per instance. Several rows span units: the dispatcher is link glue
// in root, which names each row's record itself, and its calls are the cost of
// having no code of one unit inline in another.
//
// No entry is noalias on its slot: wakers write the wake word through pointers
// of their own. A row's `ctx` is noalias all the same, because the word reaches
// the row as a parameter of its own and never through `ctx`.
std::vector<llvm::Function*> Backend::emit_sched_entries(const std::vector<llvm::Function*>& group_fns) {
    auto*                        ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*                        fnty   = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty, ptr_ty, ptr_ty }, false);
    std::vector<llvm::Function*> fns(sched_.size(), nullptr);
    // The entry of each row function that has one.
    std::map<llvm::Function*, llvm::Function*> unit_entry;
    for (uint32_t s = 0; s < sched_.size(); ++s) {
        const SchedGroup& sg = sched_[s];
        if (!sg.thunk) {
            fns[s] = group_fns[sg.rows.front()];
            continue;
        }
        const uint32_t g0  = sg.rows.front();
        const uint32_t ua  = group_unit_anchor_[g0];
        const bool     one = sg.rows.size() == 1;
        if (one && ua != SignalSlot::no_anchor) {
            // Census (experiment): the members of a group a recompile can swap.
            for (const uint32_t m : groups_[g0]) {
                if (const auto cit = census_of_.find(&mod_.processes()[m].ir); cit != census_of_.end()) {
                    census_.bodies[cit->second].swap = true;
                }
            }
            llvm::Function*& entry = unit_entry[group_fns[g0]];
            if (entry == nullptr) {
                entry = emit_unit_entry(group_fns[g0], g0);
            }
            fns[s] = entry;
            continue;
        }
        size_t procs = 0;
        for (const uint32_t r : sg.rows) {
            procs += groups_[r].size();
        }
        std::string name = std::string(kRootSymbol) + ".p" + std::to_string(sg.front);
        if (procs > 1) {
            name += ".f" + std::to_string(procs);
        }
        env_   = root_env_.get();
        fn_    = llvm::Function::Create(fnty, llvm::Function::ExternalLinkage, name + ".thunk", env_->llmod);
        state_ = sym(state_global_);
        fn_->getArg(0)->setName("wake");
        fn_->getArg(1)->setName("ctx");
        wheel_ = fn_->getArg(2);
        wheel_->setName("wheel");
        b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn_));
        own_anchor_ = SignalSlot::no_anchor;
        own_ctx_    = nullptr;
        llvm::Value* const flag = sched_flag_ptr(sg.front);
        sched_ptr_              = flag;

        for (const uint32_t r : sg.rows) {
            const uint32_t aid = group_unit_anchor_[r];
            llvm::Value*   rec = aid != SignalSlot::no_anchor ? static_cast<llvm::Value*>(ensure_ctx(anchors_[aid]))
                                                              : llvm::ConstantPointerNull::get(ptr_ty);
            std::vector<llvm::Value*> args{ rec, wheel_ };
            // One function serves every row of its unit: called from here once per
            // instance, it stays a call (inlined it would be copied into each).
            if (!one) {
                group_fns[r]->addFnAttr(llvm::Attribute::NoInline);
            }
            b_.CreateCall(group_fns[r]->getFunctionType(), sym(group_fns[r]), args);
        }
        // Parked again at its static control: the trace sees it before the word that lets a waker
        // push it reads "not queued".
        if (trace_on()) {
            const SourceText at = trace_process_text(mod_.processes()[sg.front]);
            emit_trace_thunk_park(flag, resolve_ ? at.where : fn_->getName().str());
        }
        b_.CreateStore(b_.getInt64(0), flag); // re-arm: ready to be woken
        emit_thunk_return();
        fns[s] = fn_;
        // Swapped as one: the dispatcher, whose slot holds it, and each row it calls
        // that its unit's copy must define for the recompiled calls to bind to (a row
        // local to root is copied with the dispatcher anyway).
        swap_entries_.push_back(
          SwapEntry{ .module = fn_->getParent()->getModuleIdentifier(), .symbol = fn_->getName().str() });
        for (const uint32_t r : sg.rows) {
            if (!group_fns[r]->hasLocalLinkage()) {
                swap_entries_.push_back(SwapEntry{ .module = group_fns[r]->getParent()->getModuleIdentifier(),
                                                   .symbol = group_fns[r]->getName().str() });
            }
        }
    }
    // A row that only its own entry runs becomes that entry's body. A dispatcher in
    // root calls a row through a declaration, which gave the row external linkage.
    for (const auto& [row, entry] : unit_entry) {
        if (row->hasOneUse() && row->hasLocalLinkage()) {
            absorb_sole_callee(llvm::cast<llvm::CallInst>(row->user_back()));
        }
        swap_entries_.push_back(
          SwapEntry{ .module = entry->getParent()->getModuleIdentifier(), .symbol = entry->getName().str() });
    }
    // A row of several instances' dispatchers is listed once.
    const auto key = [](const SwapEntry& e) { return std::tie(e.module, e.symbol); };
    std::ranges::sort(swap_entries_, {}, key);
    const auto dup = std::ranges::unique(swap_entries_, {}, key);
    swap_entries_.erase(dup.begin(), dup.end());
    env_ = root_env_.get();
    return fns;
}

// The entry of a group of one row, in the row's unit module: `entry(wake, record,
// wheel)` for the instance `record` names, whose wake slot `wake` is. The entry
// is the same code for every instance of the unit and names none.
llvm::Function* Backend::emit_unit_entry(llvm::Function* row, uint32_t g0) {
    const uint32_t ua   = group_unit_anchor_[g0];
    auto*          ptr  = llvm::PointerType::getUnqual(ctx_);
    auto*          fnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr, ptr }, false);
    env_   = home_env(ua);
    fn_    = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, row->getName() + ".entry", env_->llmod);
    wheel_ = fn_->getArg(2);
    wheel_->setName("wheel");
    llvm::Value* const flag = fn_->getArg(0);
    flag->setName("wake");
    fn_->getArg(1)->setName("ctx");
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn_));
    own_anchor_  = ua;
    own_ordinal_ = proc_sched_ord_[groups_[g0].front()];
    own_ctx_     = fn_->getArg(1);
    sched_ptr_   = flag;
    std::vector<llvm::Value*> args{ own_ctx_, wheel_ };
    b_.CreateCall(row->getFunctionType(), row, args);
    if (trace_on()) {
        const SourceText at = trace_process_text(mod_.processes()[groups_[g0].front()]);
        emit_trace_thunk_park(flag, resolve_ ? at.where : fn_->getName().str());
    }
    b_.CreateStore(b_.getInt64(0), flag); // re-arm: ready to be woken
    emit_thunk_return();
    llvm::Function* const entry = fn_;
    own_anchor_ = SignalSlot::no_anchor;
    own_ctx_    = nullptr;
    sched_ptr_  = nullptr;
    env_        = root_env_.get();
    return entry;
}

// A signal is local to its comb group when the group's activation is its whole
// life, so the group keeps it in an alloca and instance state has no slot for it:
//  - every process that reads, writes or waits on it is a member of that group,
//    and no function names it;
//  - one process writes it, with a whole-signal store at the top level of its
//    body that comes before every load of it there (so, members running in
//    producer-before-consumer order, no read ever sees a value from an earlier
//    activation);
//  - nothing else can reach it: no waiters (a comb group does not subscribe to
//    what only it writes), no port, no binding or virtual-interface access, no
//    event, packed storage only, and no VCD in the design ($dumpvars is decided
//    at run time);
//  - the same holds for that signal in every instance of the unit, whose code is
//    shared.
// Declaration initializers (PreInit) do not count: they write instance state,
// which a local net's readers never look at.
//
// Runs before the wait queues and the ports exist, so "only its group names it"
// stands in for "no waiter, no port"; lower_group checks that against them.
void Backend::classify_local_nets() {
    const auto all  = mod_.processes();
    const auto sigs = mod_.signals();
    local_net_.assign(sigs.size(), 0);
    if (facts_.uses.vcd || config_.as_written) {
        return;
    }
    std::vector<int64_t> group(all.size(), -1);
    for (uint32_t g = 0; g < groups_.size(); ++g) {
        if (group_comb_[g]) {
            for (const uint32_t m : groups_[g]) {
                group[m] = g;
            }
        }
    }
    constexpr int64_t none = -2, many = -1;
    std::vector<int64_t>  owner(sigs.size(), none);
    std::vector<uint32_t> writers(sigs.size(), 0);
    std::vector<uint8_t>  first_full(sigs.size(), 0);
    const auto touch = [&](uint32_t s, int64_t g) {
        owner[s] = owner[s] == none ? g : (owner[s] == g ? g : many);
    };
    // Every signal an IR body names at all: a Signal instruction or a handle in a
    // side table (a wait's event list, a $readmem target, a virtual interface
    // member), which Ir::rebased visits whatever tag carries it. Runs before the
    // wait queues and ports exist, so "only its group names it" stands in for
    // "no waiter, no port, no other reader".
    struct Names final : HandleMapper {
        std::function<void(uint32_t)> on;
        uint32_t map(HandleFamily family, uint32_t handle) override {
            if (family == HandleFamily::Signal || family == HandleFamily::Layout) {
                on(handle);
            }
            return handle;
        }
    };
    const auto touch_all = [&](const Ir& ir, int64_t g) {
        Names names;
        names.on = [&](uint32_t s) { touch(s, g); };
        (void)ir.rebased(names);
    };
    // A gated member may skip an activation (trig_bit_), so a net it writes keeps its
    // value across activations, and one it reads must be the stored value: either
    // way the net needs its state slot.
    std::vector<uint8_t> gated(sigs.size(), 0);
    for (uint32_t k = 0; k < all.size(); ++k) {
        if (all[k].activation == Activation::PreInit) {
            continue;
        }
        const int64_t g = group[k];
        std::set<uint32_t> wrote;
        for (const Signal s : facts_.processes[k].body.writes) {
            wrote.insert(static_cast<uint32_t>(s));
        }
        for (const uint32_t s : wrote) {
            ++writers[s];
        }
        touch_all(all[k].ir, g);
        for (const WaitEvent& w : all[k].wait_events) {
            touch(static_cast<uint32_t>(w.signal), g);
        }
        if (trig_bit_[k] != 0) {
            Names names;
            names.on = [&](uint32_t s) { gated[s] = 1; };
            (void)all[k].ir.rebased(names);
            for (const WaitEvent& w : all[k].wait_events) {
                gated[static_cast<uint32_t>(w.signal)] = 1;
            }
        }
        if (g < 0) {
            continue;
        }
        // The first top-level whole-signal store of each signal, and the first load.
        const Ir&                         ir = all[k].ir;
        std::map<uint32_t, uint32_t>      store_at;
        for (const Index i : ir.root()) {
            if (ir.tag(i) == Inst::Tag::Store && ir.tag(ir.payload(i).binary.l) == Inst::Tag::Signal) {
                store_at.try_emplace(static_cast<uint32_t>(ir.payload(ir.payload(i).binary.l).signal),
                                     static_cast<uint32_t>(i));
            }
        }
        std::map<uint32_t, uint32_t> load_at;
        for (uint32_t j = 0; j < ir.inst_count(); ++j) {
            const auto i = static_cast<Index>(j);
            if (ir.tag(i) != Inst::Tag::Load) {
                continue;
            }
            const Index root = lvalue_root(ir, ir.payload(i).unary).root;
            if (ir.tag(root) == Inst::Tag::Signal) {
                load_at.try_emplace(static_cast<uint32_t>(ir.payload(root).signal), j);
            }
        }
        for (const auto& [s, at] : store_at) {
            const auto l = load_at.find(s);
            first_full[s] = l == load_at.end() || l->second > at ? 1 : 0;
        }
    }
    for (uint32_t f = 0; f < mod_.function_count(); ++f) {
        touch_all(mod_.function(static_cast<FunctionId>(f)).ir, many);
    }
    std::vector<uint8_t> ok(sigs.size(), 0);
    for (uint32_t s = 0; s < sigs.size(); ++s) {
        const SignalSlot& slot = slots_[s];
        // A thunk group only: a coroutine group's lowering sets up no alloca, so
        // it keeps every net in state.
        ok[s] =
          owner[s] >= 0 && thunk_group_[static_cast<uint32_t>(owner[s])] && slot.anchor != SignalSlot::no_anchor &&
          group_unit_anchor_[static_cast<uint32_t>(owner[s])] == slot.anchor && writers[s] == 1 && first_full[s] != 0 &&
          gated[s] == 0 && !uniform(static_cast<Signal>(s)) && !facts_.vif_reachable[s] && !sigs[s].is_event &&
          !slot.is_array && types::storage_class(mod_.pool, sigs[s].type) == types::StorageClass::Plane &&
          slot.storage_ty != nullptr;
    }
    // Agree across the instances of a unit: a signal is named by its owner's state
    // type and its field path there.
    std::map<std::pair<llvm::Type*, std::vector<uint32_t>>, uint8_t> unit_ok;
    for (uint32_t s = 0; s < sigs.size(); ++s) {
        const SignalSlot& slot = slots_[s];
        if (slot.anchor == SignalSlot::no_anchor) {
            continue;
        }
        const auto [it, fresh] = unit_ok.try_emplace({ anchors_[slot.anchor].ty, slot.path }, ok[s]);
        if (!fresh) {
            it->second = it->second & ok[s];
        }
    }
    for (uint32_t s = 0; s < sigs.size(); ++s) {
        const SignalSlot& slot = slots_[s];
        if (slot.anchor != SignalSlot::no_anchor && unit_ok[{ anchors_[slot.anchor].ty, slot.path }] != 0) {
            local_net_[s] = 1;
        }
    }
}

uint32_t Backend::trigger_mask(uint32_t g, Signal sig) const {
    uint32_t mask = 0;
    for (const uint32_t m : groups_[g]) {
        if (trig_bit_[m] == 0) {
            continue;
        }
        for (const WaitEvent& w : mod_.processes()[m].wait_events) {
            if (w.signal == sig) {
                mask |= trig_bit_[m];
                break;
            }
        }
    }
    return mask;
}

// A gated member runs exactly when the LRM would run it unfused (9.4.2): an event
// on one of the signals it waits on happened since the group last ran. An event
// from outside the group set the member's bit in the group's wake word, through the
// static list entry the group subscribed with (trigger_mask), whether or not the
// group was queued already; one from an earlier member's store is in that signal's
// changed flag, which every changing store sets, including one a later store of the
// same activation reverts (LRM 4.3). Members run producer-before-consumer, so every
// store of a member's in-group input precedes the member.
void Backend::open_group_triggers(const std::vector<uint32_t>& members) {
    group_trig_ = nullptr;
    chg_track_.clear();
    if (std::none_of(members.begin(), members.end(), [&](uint32_t m) { return trig_bit_[m] != 0; })) {
        return;
    }
    // The thunk path keeps sched_ptr_ null, since a row touches no flag but the one
    // its entry holds; the word is read here only.
    llvm::Value* word = sched_ptr_;
    if (word == nullptr && own_anchor_ != SignalSlot::no_anchor) {
        materialize_group_ctx();
        word       = sched_ptr_;
        sched_ptr_ = nullptr;
    } else if (word == nullptr) {
        word = sched_flag_ptr(members.front());
    }
    group_trig_ = b_.CreateLoad(sched_word_ty(), word, "trig");
    std::set<uint32_t> written;
    for (const uint32_t m : members) {
        if (trig_bit_[m] != 0) {
            for (const WaitEvent& w : mod_.processes()[m].wait_events) {
                const auto s = static_cast<uint32_t>(w.signal);
                if (written.contains(s) && !chg_track_.contains(s)) {
                    chg_track_[s] = entry_alloca(b_.getInt1Ty(), "chg");
                }
            }
        }
        for (const Signal s : facts_.processes[m].body.writes) {
            written.insert(static_cast<uint32_t>(s));
        }
    }
    for (const auto& [s, slot] : chg_track_) {
        b_.CreateStore(b_.getFalse(), slot);
    }
}

void Backend::close_group_triggers() {
    group_trig_ = nullptr;
    chg_track_.clear();
}

llvm::Value* Backend::member_runs(uint32_t m) {
    if (trig_bit_[m] == 0) {
        return nullptr;
    }
    assert(group_trig_ != nullptr && "a gated member's group opened its triggers");
    llvm::Value* run = b_.CreateICmpNE(b_.CreateAnd(group_trig_, b_.getInt64(trig_bit_[m])), b_.getInt64(0));
    for (const WaitEvent& w : mod_.processes()[m].wait_events) {
        if (const auto it = chg_track_.find(static_cast<uint32_t>(w.signal)); it != chg_track_.end()) {
            run = b_.CreateOr(run, b_.CreateLoad(b_.getInt1Ty(), it->second));
        }
    }
    return run;
}

} // namespace clotho::ir::backend
