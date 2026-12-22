#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// LRM 24.3.2. NBA writes are excluded from wake edges so clocked feedback does not form SCCs.
void DesignEmitter::compute_subscription_order() {
    const auto     all    = mod_.processes();
    const auto     nprocs = static_cast<uint32_t>(all.size());
    const uint32_t nsigs  = static_cast<uint32_t>(mod_.signals().size());
    sched_state_.sub_order.resize(nprocs);
    for (uint32_t k = 0; k < nprocs; ++k) {
        sched_state_.sub_order[k] = k;
    }
    sched_state_.wake_adj.assign(nprocs, {});
    sched_state_.scc_nontrivial.assign(nprocs, 0);
    if (nprocs < 2) {
        return;
    }

    const auto                       nf = static_cast<uint32_t>(mod_.function_count());
    std::vector<std::vector<Signal>> fn_writes(nf);
    std::vector<uint8_t>             fn_state(nf, 0); // 0 new, 1 visiting, 2 done
    const auto close_fn = [&](this const auto& self, uint32_t f) -> void {
        if (fn_state[f] != 0) {
            return;
        }
        fn_state[f] = 1;
        const BodyFacts& bf = facts_.functions[f];
        fn_writes[f].insert(fn_writes[f].end(), bf.writes.begin(), bf.writes.end());
        for (const FunctionId c : bf.calls) {
            self(static_cast<uint32_t>(c));
            const auto& cw = fn_writes[static_cast<uint32_t>(c)];
            fn_writes[f].insert(fn_writes[f].end(), cw.begin(), cw.end());
        }
        fn_state[f] = 2;
    };

    std::vector<std::vector<uint32_t>> readers(nsigs);
    for (uint32_t k = 0; k < nprocs; ++k) {
        if (all[k].activation != Activation::Always) {
            continue;
        }
        for (const WaitEvent& w : all[k].wait_events) {
            readers[static_cast<uint32_t>(w.signal)].push_back(k);
        }
    }

    std::vector<std::vector<uint32_t>>& adj = sched_state_.wake_adj;
    std::vector<uint32_t>               stamp(nprocs, UINT32_MAX);
    for (uint32_t k = 0; k < nprocs; ++k) {
        std::vector<Signal> writes = facts_.processes[k].body.writes;
        for (const FunctionId c : facts_.processes[k].body.calls) {
            close_fn(static_cast<uint32_t>(c));
            const auto& cw = fn_writes[static_cast<uint32_t>(c)];
            writes.insert(writes.end(), cw.begin(), cw.end());
        }
        for (const Signal s : writes) {
            for (const uint32_t q : readers[static_cast<uint32_t>(s)]) {
                if (q == k || stamp[q] == k) {
                    continue;
                }
                stamp[q] = k;
                adj[k].push_back(q);
            }
        }
    }

    // Iterative Tarjan.
    std::vector<uint32_t> scc_rank(nprocs, 0);
    uint32_t              next_rank = nprocs; // descending as SCCs complete
    {
        constexpr uint32_t    none = UINT32_MAX;
        std::vector<uint32_t> index(nprocs, none);
        std::vector<uint32_t> low(nprocs, 0);
        std::vector<uint8_t>  on_stack(nprocs, 0);
        std::vector<uint32_t> stack;
        uint32_t              next_index = 0;
        struct Frame {
            uint32_t v;
            uint32_t child;
        };
        std::vector<Frame> dfs;
        for (uint32_t root = 0; root < nprocs; ++root) {
            if (index[root] != none) {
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
                    if (index[w] == none) {
                        index[w] = low[w] = next_index++;
                        stack.push_back(w);
                        on_stack[w] = 1;
                        dfs.push_back({ w, 0 });
                    }
                    else if (on_stack[w]) {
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
                    --next_rank;
                    uint32_t w;
                    do {
                        w = stack.back();
                        stack.pop_back();
                        on_stack[w] = 0;
                        scc_rank[w] = next_rank;
                    } while (w != v);
                }
            }
        }
    }

    {
        std::vector<uint32_t> scc_size(nprocs, 0);
        for (uint32_t k = 0; k < nprocs; ++k) {
            scc_size[scc_rank[k]]++;
        }
        for (uint32_t k = 0; k < nprocs; ++k) {
            sched_state_.scc_nontrivial[k] = scc_size[scc_rank[k]] > 1 ? 1 : 0;
        }
    }

    // Order by condensation longest-path level to avoid shuffling unrelated processes.
    const uint32_t        nscc = nprocs - next_rank;
    const auto            dense = [&](uint32_t p) { return scc_rank[p] - next_rank; };
    std::vector<uint32_t> level(nscc, 0);
    std::vector<uint32_t> by_rank = sched_state_.sub_order;
    std::stable_sort(by_rank.begin(), by_rank.end(),
                     [&](uint32_t a, uint32_t b) { return scc_rank[a] < scc_rank[b]; });
    for (const uint32_t u : by_rank) {
        for (const uint32_t v : adj[u]) {
            if (dense(v) != dense(u)) {
                level[dense(v)] = std::max(level[dense(v)], level[dense(u)] + 1);
            }
        }
    }
    std::stable_sort(sched_state_.sub_order.begin(), sched_state_.sub_order.end(),
                     [&](uint32_t a, uint32_t b) { return level[dense(a)] < level[dense(b)]; });
}

} // namespace clotho::ir::backend
