
#include "ir/llvm/BodyEmitter.h"

#include <functional>
#include <map>
#include <queue>
#include <set>
#include <tuple>

#include <llvm/Analysis/CaptureTracking.h>
#include <llvm/IR/IntrinsicInst.h>
#include <llvm/IR/Intrinsics.h>
#include <llvm/IR/MDBuilder.h>
#include <llvm/IR/Operator.h>

namespace clotho::ir::backend {

namespace {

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

// Coarse on purpose: a false positive only gates an extra member; frame locals do not count.
bool may_store_twice(const Ir& ir) {
    bool                  loop = false;
    std::vector<uint32_t> roots;
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        const auto i = static_cast<Index>(k);
        switch (ir.tag(i)) {
            case Inst::Tag::Loop:
                loop = true;
                break;
            case Inst::Tag::Store:
            case Inst::Tag::AggCopy: {
                const Index root = lvalue_root(ir, written_place(ir, i)).root;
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

struct UnitGroup {
    std::vector<uint32_t> ords;
    bool comb = false;
    std::vector<uint32_t> bits;
};

struct Unit {
    std::vector<uint32_t>              anchors;
    std::vector<std::vector<uint32_t>> procs; // [instance][ordinal] -> flat process index
    std::vector<UnitGroup>             ug;
    std::vector<uint32_t>              ug_of;  // ordinal -> index into ug
    std::vector<uint8_t>               thunk;  // ordinal -> lowers into a thunk
    std::vector<uint8_t>               cand;   // ordinal -> may join a comb group
    std::vector<std::vector<uint32_t>> adj;    // wake edges between ordinals, over every instance
};

// Iterative Tarjan.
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

// Splice single-caller rows into their entry before LLVM runs so CGSCC does not
// optimize the row, inline it, then optimize the entry again (~7-18% fewer compile
// instructions). Noalias scope applies only to arguments the body does not capture.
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
            llvm::UncondBrInst::Create(after, ret->getIterator());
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
        LlvmBuilder decl(body, body->getFirstInsertionPt());
        decl.CreateCall(
          llvm::Intrinsic::getOrInsertDeclaration(caller->getParent(), llvm::Intrinsic::experimental_noalias_scope_decl),
          { llvm::MetadataAsValue::get(ctx, s.scopes) });
    }
}

} // namespace

// LRM 9.2.2, 9.4.2. Bodies that arm their own wake word wait dynamically at the loop head.
bool DesignEmitter::subscribed_statically(uint32_t k) const {
    const Process& p = mod_.processes()[k];

    return p.activation == Activation::Always && !p.wait_events.empty() && !facts_.processes[k].arms_wake;
}

bool DesignEmitter::waits_at_head(uint32_t k) const {
    const Process& p = mod_.processes()[k];

    return p.activation == Activation::Always && !p.wait_events.empty() && facts_.processes[k].arms_wake;
}

// Fusion is decided per unit across all instances so every instance gets identical groups.
// Processes fuse only when eligible in every instance; nontrivial SCCs stay on re-wake iteration.
void DesignEmitter::compute_fusion_groups() {
    const auto all    = mod_.processes();
    const auto nprocs = static_cast<uint32_t>(all.size());
    sched_state_.groups.clear();
    sched_state_.group_of.assign(nprocs, 0);
    sched_state_.group_events.clear();
    sched_state_.group_comb.clear();
    group_unit_.clear();
    sched_state_.group_unit_ordinal.clear();
    sched_state_.group_unit_anchor.clear();
    sched_state_.thunk_group.clear();
    sched_state_.comb_group_sizes.clear();
    sched_state_.trig_bit.assign(nprocs, 0);
    sched_state_.comb_gated   = 0;
    sched_state_.comb_evicted = 0;

    std::vector<uint32_t> pos(nprocs, 0);
    for (uint32_t i = 0; i < nprocs; ++i) {
        pos[sched_state_.sub_order[i]] = i;
    }
    classify_event_nets();

    // Bodies reaching $urandom cannot be thunks (no frame for RNG state).
    // Reactive-home processes cannot be thunks (bit 0 and bit 1 tags are mutually exclusive).
    const auto thunkable = [&](uint32_t k) {
        return sched_state_.event_net[k] || (config_.thunk && facts_.processes[k].simple_always &&
                                             !all[k].reactive_home && !queries_->proc_draws_rng(k));
    };

    // Group size is capped; schedule group row counts are not.
    constexpr size_t group_cap = 256;

    std::vector<Unit> units;
    {
        std::vector<std::vector<uint32_t>> by_anchor(anchors_.size());
        std::vector<uint32_t>              of_none;
        for (uint32_t k = 0; k < nprocs; ++k) {
            const uint32_t a = sched_state_.proc_sched_anchor[k];
            (a == SignalSlot::no_anchor ? of_none : by_anchor[a]).push_back(k);
        }
        ankerl::unordered_dense::map<uint32_t, uint32_t> of_design_unit;
        for (uint32_t a = 0; a < anchors_.size(); ++a) {
            if (by_anchor[a].empty()) {
                continue;
            }
            const uint32_t du = tree_[a].decl.unit;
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

    // LRM 24.3.1. `reactive_home` is in the key because a group pushes onto one ring.
    for (Unit& u : units) {
        const auto m = static_cast<uint32_t>(u.procs.front().size());
        u.thunk.assign(m, 0);
        u.cand.assign(m, 0);
        u.ug_of.assign(m, 0);
        std::map<std::tuple<std::vector<uint32_t>, bool, bool, bool>, uint32_t> by_key;
        for (uint32_t o = 0; o < m; ++o) {
            const Process& p0     = all[u.procs.front()[o]];
            bool           simple = config_.fuse && !sched_state_.event_net[u.procs.front()[o]];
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

    if (config_.fuse && config_.comb_fuse && nprocs >= 2) {
        // Union cycles across instances stay on the re-wake path.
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
                    ok = ok && sched_state_.scc_nontrivial[pj[o]] == 0 && !sched_state_.event_net[pj[o]] &&
                         facts_.processes[pj[o]].comb_fuse == CombFuse::Eligible;
                }
                u.cand[o] = ok ? 1 : 0;
            }
            u.adj.assign(m, {});
            for (size_t j = 0; j < u.procs.size(); ++j) {
                for (uint32_t o = 0; o < m; ++o) {
                    if (u.cand[o] == 0) {
                        continue;
                    }
                    for (const uint32_t q : sched_state_.wake_adj[u.procs[j][o]]) {
                        if (sched_state_.proc_sched_anchor[q] == u.anchors[j] && u.cand[sched_state_.proc_sched_ord[q]] != 0) {
                            u.adj[o].push_back(sched_state_.proc_sched_ord[q]);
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

            // Split by exact backward comb-input set so a child runs between parent segments.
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
                        if (sched_state_.proc_sched_anchor[w] != anchor) {
                            return true;
                        }
                        if (u.cand[sched_state_.proc_sched_ord[w]] == 0 && facts_.processes[w].comb_fuse == CombFuse::Eligible) {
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
                // Members past kTriggerBits leave the group and run on their own subscription.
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
                        ++sched_state_.comb_evicted;
                        u.ug.push_back({ { o }, false, {} });
                        continue;
                    }
                    gated += twice ? 1 : 0;
                    g.ords.push_back(o);
                    g.bits.push_back(twice ? 1u << gated : 0u);
                }
                sched_state_.comb_gated += gated;
                u.ug.push_back(std::move(g));
                merged = true;
            }
            if (merged) {
                std::erase_if(u.ug, [](const UnitGroup& g) { return g.ords.empty(); });
            }
        }
    }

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

    sched_state_.groups.reserve(placed.size());
    for (Placed& p : placed) {
        const auto g = static_cast<uint32_t>(sched_state_.groups.size());
        for (size_t i = 0; i < p.procs.size(); ++i) {
            sched_state_.group_of[p.procs[i]] = g;
            sched_state_.trig_bit[p.procs[i]] = p.bits.empty() ? 0 : p.bits[i];
        }
        group_unit_.push_back(p.unit);
        sched_state_.group_unit_ordinal.push_back(p.ordinal);
        sched_state_.group_unit_anchor.push_back(p.anchor);
        sched_state_.group_comb.push_back(p.comb);
        sched_state_.thunk_group.push_back(p.thunk);
        if (p.comb) {
            sched_state_.comb_group_sizes.push_back(static_cast<uint32_t>(p.procs.size()));
        }
        sched_state_.groups.push_back(std::move(p.procs));
    }
    sched_state_.triggers = std::any_of(sched_state_.trig_bit.begin(), sched_state_.trig_bit.end(), [](uint32_t b) { return b != 0; });

    // Comb groups exclude signals written only by their own members from their subscription.
    sched_state_.group_events.resize(sched_state_.groups.size());
    std::vector<std::vector<uint32_t>> writers_of(mod_.signals().size());
    for (uint32_t k = 0; k < all.size(); ++k) {
        for (const Signal s : facts_.processes[k].body.writes) {
            auto& ws = writers_of[static_cast<uint32_t>(s)];
            if (std::find(ws.begin(), ws.end(), k) == ws.end()) {
                ws.push_back(k);
            }
        }
    }
    for (uint32_t g = 0; g < sched_state_.groups.size(); ++g) {
        if (sched_state_.groups[g].size() == 1) {
            // Only statically subscribed groups contribute to static wait_counts.
            if (subscribed_statically(sched_state_.groups[g].front())) {
                sched_state_.group_events[g] = all[sched_state_.groups[g].front()].wait_events;
            }
            continue;
        }
        std::vector<WaitEvent> evs;
        for (const uint32_t m : sched_state_.groups[g]) {
            evs.insert(evs.end(), all[m].wait_events.begin(), all[m].wait_events.end());
        }
        std::set<uint32_t> own;
        if (sched_state_.group_comb[g]) {
            const std::set<uint32_t> members(sched_state_.groups[g].begin(), sched_state_.groups[g].end());
            for (const uint32_t m : sched_state_.groups[g]) {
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
                sched_state_.group_events[g].push_back(WaitEvent{ static_cast<Signal>(s), static_cast<Edge>(e) });
            }
        }
    }
    build_sched_groups(pos);
}

// Only non-comb thunk groups share a schedule group, and event nets only with each other.
void DesignEmitter::build_sched_groups(const std::vector<uint32_t>& pos) {
    const auto all = mod_.processes();
    sched_state_.sched.clear();
    sched_state_.sched_of.assign(sched_state_.groups.size(), 0);
    std::map<std::tuple<EventSet, bool, bool, bool>, uint32_t> shared;
    for (uint32_t g = 0; g < sched_state_.groups.size(); ++g) {
        const Process& front = all[sched_state_.groups[g].front()];
        if (sched_state_.thunk_group[g] && !sched_state_.group_comb[g] && !sched_state_.group_events[g].empty()) {
            auto key = std::make_tuple(canonical_events(sched_state_.group_events[g]),
                                       front.self_start,
                                       front.reactive_home,
                                       static_cast<bool>(sched_state_.event_net[sched_state_.groups[g].front()]));
            const auto [it, fresh] = shared.try_emplace(std::move(key), static_cast<uint32_t>(sched_state_.sched.size()));
            if (!fresh) {
                sched_state_.sched[it->second].rows.push_back(g);
                sched_state_.sched_of[g] = it->second;
                continue;
            }
        }
        sched_state_.sched_of[g] = static_cast<uint32_t>(sched_state_.sched.size());
        sched_state_.sched.push_back(SchedGroup{ .rows = { g } });
    }
    const auto rank = [&](uint32_t g) {
        uint32_t r = UINT32_MAX;
        for (const uint32_t k : sched_state_.groups[g]) {
            r = std::min(r, pos[k]);
        }
        return r;
    };
    for (SchedGroup& sg : sched_state_.sched) {
        std::stable_sort(sg.rows.begin(), sg.rows.end(), [&](uint32_t a, uint32_t b) { return rank(a) < rank(b); });
        sg.front = sched_state_.groups[sg.rows.front()].front();
        sg.thunk = sched_state_.thunk_group[sg.rows.front()];
        if (sg.rows.size() == 1) {
            sg.events = sched_state_.group_events[sg.rows.front()];
            continue;
        }
        for (const auto& [s, e] : canonical_events(sched_state_.group_events[sg.rows.front()])) {
            sg.events.push_back(WaitEvent{ static_cast<Signal>(s), static_cast<Edge>(e) });
        }
    }
}
// No entry is noalias on its wake slot; a row's `ctx` is noalias because the word is separate.
std::vector<llvm::Function*> BodyEmitter::emit_sched_entries(const std::vector<llvm::Function*>& group_fns) {
    auto*                        ptr_ty = llvm::PointerType::getUnqual(ctx_);
    auto*                        fnty   = llvm::FunctionType::get(b_.getVoidTy(), { ptr_ty, ptr_ty, ptr_ty }, false);
    std::vector<llvm::Function*> fns(design_.sched_state_.sched.size(), nullptr);
    std::map<llvm::Function*, llvm::Function*> unit_entry;
    for (uint32_t s = 0; s < design_.sched_state_.sched.size(); ++s) {
        const SchedGroup& sg = design_.sched_state_.sched[s];
        if (!sg.thunk) {
            fns[s] = group_fns[sg.rows.front()];
            continue;
        }
        const uint32_t g0  = sg.rows.front();
        const uint32_t ua  = design_.sched_state_.group_unit_anchor[g0];
        const bool     one = sg.rows.size() == 1;
        if (one && ua != SignalSlot::no_anchor) {
            llvm::Function*& entry = unit_entry[group_fns[g0]];
            if (entry == nullptr) {
                entry = emit_unit_entry(group_fns[g0], g0);
            }
            fns[s] = entry;
            continue;
        }
        size_t procs = 0;
        for (const uint32_t r : sg.rows) {
            procs += design_.sched_state_.groups[r].size();
        }
        std::string name = std::string(kRootSymbol) + ".p" + std::to_string(sg.front);
        if (procs > 1) {
            name += ".f" + std::to_string(procs);
        }
        env_   = &root_env_;
        fn_    = llvm::Function::Create(fnty, llvm::Function::ExternalLinkage, name + ".thunk", env_->llmod);
        state_ = design_.sym(design_.state_global_);
        fn_->getArg(0)->setName("wake");
        fn_->getArg(1)->setName("ctx");
        wheel_ = fn_->getArg(2);
        wheel_->setName("wheel");
        b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn_));
        own_anchor_ = SignalSlot::no_anchor;
        own_ctx_    = nullptr;
        llvm::Value* const flag = design_.sched_flag_ptr(sg.front);
        sched_ptr_              = flag;

        for (const uint32_t r : sg.rows) {
            const uint32_t aid = design_.sched_state_.group_unit_anchor[r];
            llvm::Value*   rec = aid != SignalSlot::no_anchor ? static_cast<llvm::Value*>(design_.ensure_ctx(design_.anchors_[aid]))
                                                              : llvm::ConstantPointerNull::get(ptr_ty);
            std::vector<llvm::Value*> args{ rec, wheel_ };
            if (!one) {
                group_fns[r]->addFnAttr(llvm::Attribute::NoInline);
            }
            b_.CreateCall(group_fns[r]->getFunctionType(), design_.sym(group_fns[r]), args);
        }
        emit_thunk_end(sg.front);
        fns[s] = fn_;
        design_.swap_entries_.push_back(
          SwapEntry{ .module = fn_->getParent()->getModuleIdentifier(), .symbol = fn_->getName().str() });
        for (const uint32_t r : sg.rows) {
            if (!group_fns[r]->hasLocalLinkage()) {
                design_.swap_entries_.push_back(SwapEntry{ .module = group_fns[r]->getParent()->getModuleIdentifier(),
                                                   .symbol = group_fns[r]->getName().str() });
            }
        }
    }
    for (const auto& [row, entry] : unit_entry) {
        if (row->hasOneUse() && row->hasLocalLinkage()) {
            absorb_sole_callee(llvm::cast<llvm::CallInst>(row->user_back()));
        }
        design_.swap_entries_.push_back(
          SwapEntry{ .module = entry->getParent()->getModuleIdentifier(), .symbol = entry->getName().str() });
    }
    const auto key = [](const SwapEntry& e) { return std::tie(e.module, e.symbol); };
    std::ranges::sort(design_.swap_entries_, {}, key);
    const auto dup = std::ranges::unique(design_.swap_entries_, {}, key);
    design_.swap_entries_.erase(dup.begin(), dup.end());
    env_ = &root_env_;
    return fns;
}

llvm::Function* BodyEmitter::emit_unit_entry(llvm::Function* row, uint32_t g0) {
    const uint32_t ua   = design_.sched_state_.group_unit_anchor[g0];
    auto*          ptr  = llvm::PointerType::getUnqual(ctx_);
    auto*          fnty = llvm::FunctionType::get(b_.getVoidTy(), { ptr, ptr, ptr }, false);
    env_   = design_.home_env(ua);
    fn_    = llvm::Function::Create(fnty, llvm::Function::InternalLinkage, row->getName() + ".entry", env_->llmod);
    wheel_ = fn_->getArg(2);
    wheel_->setName("wheel");
    llvm::Value* const flag = fn_->getArg(0);
    flag->setName("wake");
    fn_->getArg(1)->setName("ctx");
    b_.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", fn_));
    own_anchor_  = ua;
    own_ordinal_ = design_.sched_state_.proc_sched_ord[design_.sched_state_.groups[g0].front()];
    own_ctx_     = fn_->getArg(1);
    sched_ptr_   = flag;
    std::vector<llvm::Value*> args{ own_ctx_, wheel_ };
    b_.CreateCall(row->getFunctionType(), row, args);
    emit_thunk_end(design_.sched_state_.groups[g0].front());
    llvm::Function* const entry = fn_;
    own_anchor_ = SignalSlot::no_anchor;
    own_ctx_    = nullptr;
    sched_ptr_  = nullptr;
    env_        = &root_env_;
    return entry;
}

// The end of the thunk entry of the schedule group whose first process is `front`.
void BodyEmitter::emit_thunk_end(uint32_t front) {
    if (design_.sched_state_.event_net[front]) {
        b_.CreateRetVoid(); // to the write that changed an operand
        return;
    }
    if (trace_on()) {
        const SourceText at = trace_process_text(mod_.processes()[front]);
        emit_trace_thunk_park(sched_ptr_, resolve_ ? at.where : fn_->getName().str());
    }
    b_.CreateStore(b_.getInt64(0), sched_ptr_); // re-arm: ready to be woken
    emit_thunk_return();
}

// Local nets must hold in every instance of the unit; PreInit stores do not count.
void DesignEmitter::classify_local_nets() {
    const auto all  = mod_.processes();
    const auto sigs = mod_.signals();
    sched_state_.local_net.assign(sigs.size(), 0);
    if (facts_.uses.vcd || config_.as_written) {
        return;
    }
    std::vector<int64_t> group(all.size(), -1);
    for (uint32_t g = 0; g < sched_state_.groups.size(); ++g) {
        if (sched_state_.group_comb[g]) {
            for (const uint32_t m : sched_state_.groups[g]) {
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
    // Gated members may skip activations, so nets they write or read need state slots.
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
        if (sched_state_.trig_bit[k] != 0) {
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
        // Thunk groups only.
        ok[s] =
          owner[s] >= 0 && sched_state_.thunk_group[static_cast<uint32_t>(owner[s])] && slot.anchor != SignalSlot::no_anchor &&
          sched_state_.group_unit_anchor[static_cast<uint32_t>(owner[s])] == slot.anchor && writers[s] == 1 && first_full[s] != 0 &&
          gated[s] == 0 && !uniform(static_cast<Signal>(s)) && !facts_.vif_reachable[s] && !sigs[s].is_event &&
          !slot.is_array && types::storage_class(mod_.pool, sigs[s].type) == types::StorageClass::Plane &&
          slot.storage_ty != nullptr;
    }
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
            sched_state_.local_net[s] = 1;
        }
    }
}

uint32_t DesignEmitter::trigger_mask(uint32_t g, Signal sig) const {
    uint32_t mask = 0;
    for (const uint32_t m : sched_state_.groups[g]) {
        if (sched_state_.trig_bit[m] == 0) {
            continue;
        }
        for (const WaitEvent& w : mod_.processes()[m].wait_events) {
            if (w.signal == sig) {
                mask |= sched_state_.trig_bit[m];
                break;
            }
        }
    }
    return mask;
}

// LRM 9.4.2, 4.3.
void BodyEmitter::open_group_triggers(const std::vector<uint32_t>& members) {
    design_.sched_state_.group_trig = nullptr;
    design_.sched_state_.chg_track.clear();
    if (std::none_of(members.begin(), members.end(), [&](uint32_t m) { return design_.sched_state_.trig_bit[m] != 0; })) {
        return;
    }
    llvm::Value* word = sched_ptr_;
    if (word == nullptr && own_anchor_ != SignalSlot::no_anchor) {
        materialize_group_ctx();
        word       = sched_ptr_;
        sched_ptr_ = nullptr;
    } else if (word == nullptr) {
        word = design_.sched_flag_ptr(members.front());
    }
    design_.sched_state_.group_trig = b_.CreateLoad(sched_word_ty(), word, "trig");
    std::set<uint32_t> written;
    for (const uint32_t m : members) {
        if (design_.sched_state_.trig_bit[m] != 0) {
            for (const WaitEvent& w : mod_.processes()[m].wait_events) {
                const auto s = static_cast<uint32_t>(w.signal);
                if (written.contains(s) && !design_.sched_state_.chg_track.contains(s)) {
                    design_.sched_state_.chg_track[s] = entry_alloca(b_.getInt1Ty(), "chg");
                }
            }
        }
        for (const Signal s : design_.facts_.processes[m].body.writes) {
            written.insert(static_cast<uint32_t>(s));
        }
    }
    for (const auto& [s, slot] : design_.sched_state_.chg_track) {
        b_.CreateStore(b_.getFalse(), slot);
    }
}

void DesignEmitter::close_group_triggers() {
    sched_state_.group_trig = nullptr;
    sched_state_.chg_track.clear();
}

llvm::Value* BodyEmitter::member_runs(uint32_t m) {
    if (design_.sched_state_.trig_bit[m] == 0) {
        return nullptr;
    }
    assert(design_.sched_state_.group_trig != nullptr && "a gated member's group opened its triggers");
    llvm::Value* run = b_.CreateICmpNE(b_.CreateAnd(design_.sched_state_.group_trig, b_.getInt64(design_.sched_state_.trig_bit[m])), b_.getInt64(0));
    for (const WaitEvent& w : mod_.processes()[m].wait_events) {
        if (const auto it = design_.sched_state_.chg_track.find(static_cast<uint32_t>(w.signal)); it != design_.sched_state_.chg_track.end()) {
            run = b_.CreateOr(run, b_.CreateLoad(b_.getInt1Ty(), it->second));
        }
    }
    return run;
}

} // namespace clotho::ir::backend
