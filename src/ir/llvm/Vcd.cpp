// VCD dumping: the signal index, dump tasks and value-change touches.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

namespace {

// What one instance scope dumps, as the tree of scopes it is dumped in: the
// signals and aliases it declares directly (declaration order), and per nested
// scope (SignalInfo::dump_scope: a block, function, task or generate block) its
// own such node, in order of first declaration. A child instance declared in a
// generate block is held by that block's node. Both the dump-var numbering and
// the registration table walk a scope through this, so they cannot disagree on
// the order.
struct DumpNode {
    // An alias or a signal: `alias` is null for a signal.
    struct Item {
        Signal                      sig{ 0 };
        const InstanceScope::Alias* alias = nullptr;
    };

    DumpScope                         step;
    std::vector<Item>                 items;
    std::vector<DumpNode>             nodes;
    std::vector<const InstanceScope*> instances;
};

// An instance's name is its generate blocks, then its own name, dot-separated
// (ChildSlot::name: "g[0].u"): the leaf is the instance's scope name.
std::string_view dump_leaf(std::string_view name) {
    const auto dot = name.rfind('.');
    return dot == std::string_view::npos ? name : name.substr(dot + 1);
}

std::vector<DumpScope> dump_generate_path(std::string_view name) {
    std::vector<DumpScope> path;
    for (auto dot = name.find('.'); dot != std::string_view::npos; dot = name.find('.')) {
        path.push_back({ DumpScope::Kind::Generate, std::string(name.substr(0, dot)) });
        name.remove_prefix(dot + 1);
    }
    return path;
}

DumpNode dump_tree(const Module& mod, const InstanceScope& sc) {
    DumpNode   root;
    const auto node_at = [&](const std::vector<DumpScope>& path) -> DumpNode& {
        DumpNode* n = &root;
        for (const DumpScope& step : path) {
            auto it = std::ranges::find(n->nodes, step, &DumpNode::step);
            if (it == n->nodes.end()) {
                it =
                  n->nodes.insert(n->nodes.end(), DumpNode{ .step = step, .items = {}, .nodes = {}, .instances = {} });
            }
            n = &*it;
        }
        return *n;
    };
    // Aliases interleave with the signals in declaration order.
    size_t next_alias = 0;
    for (uint32_t k = 0; k <= sc.signals.size(); ++k) {
        for (; next_alias < sc.aliases.size() && sc.aliases[next_alias].pos == k; ++next_alias) {
            const InstanceScope::Alias& a = sc.aliases[next_alias];
            node_at(a.info.dump_scope).items.push_back({ .sig = Signal{ 0 }, .alias = &a });
        }
        if (k < sc.signals.size()) {
            node_at(mod.signal(sc.signals[k]).dump_scope).items.push_back({ .sig = sc.signals[k], .alias = nullptr });
        }
    }
    for (const InstanceScope& child : sc.children) {
        node_at(dump_generate_path(child.name)).instances.push_back(&child);
    }
    return root;
}

// The rt_vcd_scope kind of LRM 21.7.2.1's scope_type (RT_VCD_SCOPE_*, Runtime.h).
// A generate block has no scope_type of its own and dumps as `begin`.
constexpr uint32_t kVcdScopeModule = 0;

uint32_t vcd_scope_kind(DumpScope::Kind kind) {
    switch (kind) {
        case DumpScope::Kind::Begin:
        case DumpScope::Kind::Generate:
            return 1;
        case DumpScope::Kind::Fork:
            return 2;
        case DumpScope::Kind::Function:
            return 3;
        case DumpScope::Kind::Task:
            return 4;
    }
    throw BackendError{ "internal: unknown dump scope kind" };
}

} // namespace

// The runtime rt_vcd_active byte, non-zero only while VCD dumping is live.
llvm::Constant* Backend::vcd_active_gv() {
    return env_->llmod.getOrInsertGlobal("rt_vcd_active", b_.getInt8Ty());
}

// Emit a VCD touch call guarded by the runtime active flag, so a design that
// compiles in $dumpvars (possibly plusarg-guarded) but is not dumping pays
// only a predictable-not-taken load+branch per store, not a runtime call.
// `make_args` runs inside the taken branch, so index loads (the NBA vcd
// table, a reused instance's vcd base) stay off the inactive hot path —
// the point of the gate (see the touch hooks in the runtime for more details).
// `extra` narrows the guard beyond "dumping is active" -- an event carries its
// dump index in its object, so whether it is dumped at all is a runtime test.
void Backend::emit_guarded_vcd_touch(llvm::FunctionCallee                                     fn,
                                     llvm::function_ref<llvm::SmallVector<llvm::Value*, 2>()> make_args,
                                     llvm::Value*                                             extra) {
    llvm::Function*   f      = b_.GetInsertBlock()->getParent();
    llvm::Value*      active = b_.CreateLoad(b_.getInt8Ty(), vcd_active_gv());
    llvm::Value*      pred   = b_.CreateICmpNE(active, b_.getInt8(0));
    if (extra != nullptr) {
        pred = b_.CreateAnd(pred, extra);
    }
    llvm::BasicBlock* touch  = llvm::BasicBlock::Create(ctx_, "vcd.touch", f);
    llvm::BasicBlock* cont   = llvm::BasicBlock::Create(ctx_, "vcd.cont", f);
    b_.CreateCondBr(pred, touch, cont);
    b_.SetInsertPoint(touch);
    b_.CreateCall(fn, make_args());
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
}

// Any Dump* instruction anywhere in the design? Gates the per-instant flush and
// the close at the end of the sim loop, so a design with no dump task pays
// nothing. A $dumpfile / $dumpvars call site can live in a task body a process
// calls, so scan function bodies too (like design_has_finish) -- scanning only
// processes left the flush unemitted and silently produced a VCD holding just
// the final instant.
bool Backend::design_uses_vcd() const {
    const auto scan = [](const Ir& ir) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            switch (ir.tag(static_cast<Index>(k))) {
                case Inst::Tag::DumpFile:
                case Inst::Tag::DumpVars:
                case Inst::Tag::DumpLimit:
                case Inst::Tag::DumpControl:
                    return true;
                default:
                    break;
            }
        }
        return false;
    };
    for (const Process& p : mod_.processes()) {
        if (scan(p.ir)) {
            return true;
        }
    }
    for (uint32_t f = 0; f < mod_.function_count(); ++f) {
        if (scan(mod_.function(static_cast<FunctionId>(f)).ir)) {
            return true;
        }
    }
    return false;
}

// Assign each dumped scalar signal its runtime dump-var index, in the exact
// order rt_vcd_var / rt_vcd_array register variables (the vcd_plan_var walk):
// an unpacked array consumes elem_count indices (its always-scanned elements),
// a scalar consumes one. Precomputed before any process body so a store's touch
// uses a compile-time-constant index. Kept in lockstep with vcd_plan_var /
// vcd_plan_scope_tree; a byte-diff of the dump verifies the two match.
void Backend::build_vcd_index() {
    design_uses_vcd_ = design_uses_vcd();
    if (!design_uses_vcd_) {
        return;
    }
    vcd_index_.assign(mod_.signals().size(), -1);
    vcd_hidden_.assign(mod_.signals().size(), 0);
    uint32_t   next = 0;
    const auto tops = mod_.tops();
    if (tops.empty()) {
        for (uint32_t si = 0; si < mod_.signals().size(); ++si) {
            vcd_index_signal(static_cast<Signal>(si), next);
        }
    } else {
        const auto mark = [&](auto&& self, const InstanceScope& sc) -> void {
            for (const InstanceScope::Alias& a : sc.aliases) {
                vcd_hidden_[static_cast<uint32_t>(a.target)] = 1;
            }
            for (const InstanceScope& child : sc.children) {
                self(self, child);
            }
        };
        for (const InstanceScope& top : tops) {
            mark(mark, top);
        }
        for (const InstanceScope& top : tops) {
            vcd_index_scope(top, next);
        }
    }
}

// A scope's dump-var indices, in the order vcd_plan_scope_tree registers them
// (dump_tree): its own declared signals, then the storage of its own that only
// an alias names (vcd_hidden_), registered without a $var line of its own, then
// each scope it nests (a block, function, task or generate block: its signals,
// the scopes it nests, the instances it holds), then its own child instances. An
// alias's storage is its instance's or an ancestor's. Storage a nested scope of
// this instance declares has a $var line of its own there, which the alias's code
// names; it is not alias-only storage, though the nested scope is indexed after
// the alias-only pass.
void Backend::vcd_index_scope(const InstanceScope& sc, uint32_t& next) {
    const uint32_t aid =
      sc.id < anchor_of_scope_.size() ? anchor_of_scope_[sc.id] : SignalSlot::no_anchor;
    const auto index = [&](Signal sig) {
        const uint32_t before = next;
        vcd_index_signal(sig, next);
        if (next != before && aid != SignalSlot::no_anchor && anchors_[aid].first_vcd < 0) {
            anchors_[aid].first_vcd = static_cast<int32_t>(before);
        }
    };
    const DumpNode      tree = dump_tree(mod_, sc);
    std::vector<Signal> declared_nested;
    const auto          collect_nested = [&](auto&& self, const DumpNode& n) -> void {
        for (const DumpNode::Item& item : n.items) {
            if (item.alias == nullptr) {
                declared_nested.push_back(item.sig);
            }
        }
        for (const DumpNode& sub : n.nodes) {
            self(self, sub);
        }
    };
    for (const DumpNode& sub : tree.nodes) {
        collect_nested(collect_nested, sub);
    }
    std::sort(declared_nested.begin(), declared_nested.end());
    const auto index_node = [&](auto&& self, const DumpNode& n, bool root) -> void {
        for (const DumpNode::Item& item : n.items) {
            if (item.alias == nullptr) {
                index(item.sig);
            }
        }
        if (root) {
            for (const Signal sig : sc.locals) {
                const auto si = static_cast<uint32_t>(sig);
                if (vcd_hidden_[si] == 1 && vcd_index_[si] < 0 &&
                    !std::binary_search(declared_nested.begin(), declared_nested.end(), sig)) {
                    index(sig);
                    vcd_hidden_[si] = 2;
                }
            }
        }
        for (const DumpNode& sub : n.nodes) {
            self(self, sub, false);
        }
        for (const InstanceScope* child : n.instances) {
            vcd_index_scope(*child, next);
        }
    };
    index_node(index_node, tree, true);
}

void Backend::vcd_index_signal(Signal sig, uint32_t& next) {
    const SignalInfo& info = mod_.signal(sig);
    if (info.name.empty()) {
        return;
    }
    if (vcd_unrepresentable(info.type) != nullptr) {
        // Never registers: vcd_plan_var refuses a declared one and skips a
        // compiler-synthesized one, so neither consumes a dump-var index.
        return;
    }
    const SignalSlot& s = slot_of(sig);
    if (s.is_array) {
        // Record the first element's dump-var index; element k is base + k. An
        // element write touches base + normalized index (blocking) or the whole
        // range (NBA), instead of being scanned every instant.
        vcd_index_[static_cast<uint32_t>(sig)] = static_cast<int32_t>(next);
        next += s.elem_count;
        return;
    }
    vcd_index_[static_cast<uint32_t>(sig)] = static_cast<int32_t>(next++);
}

// The rt_vcd_touch index of a dumped signal: the instance's dump-var base (a
// record field) + the signal's def-local offset, for the own instance's signal
// and one an installed context names; the index the signal's port holds for a
// signal of another instance reached through a binding, so the code names no
// ordinal of the owner's; code outside a group, and a signal of no instance,
// keep the folded constant.
llvm::Value* Backend::vcd_index_value(Signal sig, int32_t base) {
    const SignalSlot& s = slot_of(sig);
    if (s.anchor != SignalSlot::no_anchor && anchors_[s.anchor].first_vcd >= 0) {
        Anchor& a = anchors_[s.anchor];
        if (def_relative_for(s)) {
            return b_.CreateAdd(ctx_field(a, kCtxFirstVcd, b_.getInt32Ty()),
                                b_.getInt32(static_cast<uint32_t>(base - a.first_vcd)));
        }
        if (llvm::Value* port = bound_port(s); port != nullptr && port_of(s)->vcd != no_port_elem) {
            llvm::Value* index = b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(port_of(s)->ty, port, port_of(s)->vcd));
            // Every caller names the signal's own first index; an element of an
            // array is the caller's own addend.
            assert(base == vcd_index_[static_cast<uint32_t>(sig)]);
            return index;
        }
    }
    // The flat number of a signal of some instance is that instance's own.
    if (s.anchor != SignalSlot::no_anchor) {
        taint("names the dump-var index of a signal of one instance");
    }
    return b_.getInt32(static_cast<uint32_t>(base));
}

// Emit rt_vcd_touch for a blocking write to a dumped signal, marking it in the
// dirty set. A scalar touches its index; an array element touches base + its
// normalized element index (a whole-array store touches the range). A no-op for
// a non-dumped signal or a PreInit store (before $dumpvars, subsumed by the
// initial dump).
void Backend::vcd_touch_lvalue(const LValueInfo& lv) {
    if (!design_uses_vcd_ || silent_stores_ || !lv.is_signal) {
        return;
    }
    if (vcd_touch_bound(lv.sig)) {
        return;
    }
    const int32_t base = vcd_index_[static_cast<uint32_t>(lv.sig)];
    if (base < 0) {
        return;
    }
    const SignalSlot& s = slot_of(lv.sig);
    if (s.is_array) {
        if (lv.elem_idx != nullptr) {
            emit_guarded_vcd_touch(vcd_touch_fn(), [&] {
                return llvm::SmallVector<llvm::Value*, 2>{
                    b_.CreateAdd(vcd_index_value(lv.sig, base), lv.elem_idx)
                };
            });
        } else {
            emit_guarded_vcd_touch(vcd_touch_range_fn(), [&] {
                return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(lv.sig, base),
                                                           b_.getInt32(s.elem_count) };
            });
        }
        return;
    }
    emit_guarded_vcd_touch(vcd_touch_fn(), [&] {
        return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(lv.sig, base) };
    });
}

// Emit an rt_vcd_touch for one dumped scalar signal. Used by the deferred-record
// replay of a member written through a virtual interface, where the index is
// the bound instance's (an installed CtxOverride supplies its base).
void Backend::vcd_touch_signal(Signal sig) {
    if (!design_uses_vcd_) {
        return;
    }
    if (vcd_touch_bound(sig)) {
        return;
    }
    const int32_t base = vcd_index_[static_cast<uint32_t>(sig)];
    if (base >= 0) {
        emit_guarded_vcd_touch(vcd_touch_fn(), [&] {
            return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(sig, base) };
        });
    }
}

bool Backend::signal_dumped(Signal sig) const {
    return design_uses_vcd_ && vcd_index_[static_cast<uint32_t>(sig)] >= 0;
}

// The touch of bound storage written through a binding: whether that instance's
// signal is dumped is its port's dump-var index, -1 when not, so the writer's
// code is the same for every instance. False, emitting nothing, for any other
// write.
bool Backend::vcd_touch_bound(Signal sig) {
    const SignalSlot& s = slot_of(sig);
    if (!uniform(sig) || s.is_array || port_of(s) == nullptr || binding_of(s) == no_bind) {
        return false;
    }
    // The dump flag first, as emit_guarded_vcd_touch tests it: a store pays one
    // load and branch while nothing is dumped.
    llvm::Function* const f      = b_.GetInsertBlock()->getParent();
    llvm::Value* const    active = b_.CreateLoad(b_.getInt8Ty(), vcd_active_gv());
    auto* const           chk    = llvm::BasicBlock::Create(ctx_, "vcd.bound", f);
    auto* const           touch  = llvm::BasicBlock::Create(ctx_, "vcd.touch", f);
    auto* const           cont   = llvm::BasicBlock::Create(ctx_, "vcd.cont", f);
    b_.CreateCondBr(b_.CreateICmpNE(active, b_.getInt8(0)), chk, cont);
    b_.SetInsertPoint(chk);
    llvm::Value* const index = b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(port_of(s)->ty, bound_port(s), port_of(s)->vcd));
    b_.CreateCondBr(b_.CreateICmpNE(index, b_.getInt32(~0u)), touch, cont);
    b_.SetInsertPoint(touch);
    b_.CreateCall(vcd_touch_fn(), { index });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    return true;
}

// Emit an rt_vcd_touch_range for a dumped array signal (whole element range).
// Used at the array-NBA commit, where the runtime queue does not carry the
// per-element index, and after $readmem / $fread bulk writes.
void Backend::vcd_touch_array(Signal sig) {
    if (!design_uses_vcd_) {
        return;
    }
    const int32_t base = vcd_index_[static_cast<uint32_t>(sig)];
    if (base >= 0) {
        emit_guarded_vcd_touch(vcd_touch_range_fn(), [&] {
            return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(sig, base),
                                                       b_.getInt32(slot_of(sig).elem_count) };
        });
    }
}

// Emit an rt_vcd_touch for a dumped named event. Called from emit_event_fire,
// the one place every trigger form converges (`-> e` in a process body and the
// NBA-region service of `->> e` / `->> #d e`), so the dump sees an occurrence
// however it was produced.
void Backend::vcd_touch_event_obj(llvm::Value* obj) {
    if (!design_uses_vcd_) {
        return;
    }
    llvm::Value* idx = b_.CreateLoad(b_.getInt32Ty(), event_field(obj, kEventVcd));
    emit_guarded_vcd_touch(vcd_touch_fn(), [&] {
        return llvm::SmallVector<llvm::Value*, 2>{ idx };
    }, b_.CreateICmpSGE(idx, b_.getInt32(0)));
}

void Backend::vcd_touch_event_unused(Signal sig) {
    if (!design_uses_vcd_) {
        return;
    }
    const int32_t base = vcd_index_[static_cast<uint32_t>(sig)];
    if (base >= 0) {
        emit_guarded_vcd_touch(vcd_touch_fn(), [&] {
            return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(sig, base) };
        });
    }
}

// $dumpfile: record the output path. A string-object filename is read straight
// from its rt_string handle (natural byte order, forward=1); otherwise the
// value is a packed-ASCII vector whose must-bits spill to a byte buffer
// (forward=0), the same split as $readmem's filename.
void Backend::lower_dump_file(Index i) {
    const Index   fname = ir_->payload(i).unary;
    const ValueType fty   = type_of(fname);
    llvm::Value*  path  = nullptr;
    llvm::Value*  len   = nullptr;
    uint32_t      fwd   = 0;
    if (fty.is_string) {
        llvm::Value* handle = str_of(fname);
        path                = b_.CreateCall(str_data_fn(), { handle });
        len                 = b_.CreateTrunc(b_.CreateCall(str_len_fn(), { handle }), b_.getInt32Ty());
        fwd                 = 1;
    } else {
        const uint32_t fbytes = std::max<uint32_t>((fty.width + 7) / 8, 1);
        path                  = b_.CreateAlloca(b_.getInt8Ty(), b_.getInt32(fbytes), "dumpfile.path");
        len                   = b_.getInt32(fbytes);
        b_.CreateAlignedStore(must_of(fname), path, llvm::Align(1));
    }
    b_.CreateCall(vcd_open_fn(), { path, len, b_.getInt32(fwd) });
}

// $dumplimit(n): cap the dump at `n` bytes. The count is a plain integral
// value; its known bits are widened to the runtime's 64-bit byte count.
void Backend::lower_dump_limit(Index i) {
    const Index n = ir_->payload(i).unary;
    b_.CreateCall(vcd_limit_fn(), { cast(must_of(n), 64, false) });
}

// $dumpvars (whole-design form): register every dumpable signal of the design
// with the runtime, then arm the dump. The registration walks the whole design
// scope tree and names the storage of every instance, so it is code of root
// (vcd_register_fn) that the body calls, and the body of a unit that holds a
// `$dumpvars` names nothing of any instance.
void Backend::lower_dump_vars() {
    b_.CreateCall(vcd_begin_fn(),
                  { wheel_, b_.getInt64(mod_.tick_fs), b_.getInt32(mod_.timeformat_units) });
    b_.CreateCall(sym(vcd_register_fn()), {});
    b_.CreateCall(vcd_start_fn(), {});
}

// The dump registration table: one row per call the registration makes of the runtime,
// in the order it makes them. A row is
//
//   { kind, name length, name, width, flags, value plane, z plane, count, stride, left, right }
//
// and the fields a kind does not use are zero. A Scope row's `flags` is its
// RT_VCD_SCOPE_* kind. An Alias row's `count` is the dump-var index of the variable
// it names. The leaf names are interned: the same `clk` or `valid` of a thousand
// instances is one string.
struct Backend::VcdRows {
    enum Kind : uint32_t { Scope, Upscope, Var, Array, Alias };

    explicit VcdRows(llvm::Module& m)
      : mod(m)
      , i32(llvm::Type::getInt32Ty(m.getContext()))
      , i64(llvm::Type::getInt64Ty(m.getContext()))
      , ptr(llvm::PointerType::getUnqual(m.getContext()))
      , ty(llvm::StructType::get(m.getContext(), { i32, i32, ptr, i32, i32, ptr, ptr, i32, i32, i64, i64 })) {}

    llvm::Constant* name(std::string_view s) {
        if (const auto it = names.find(s); it != names.end()) {
            return it->second;
        }
        auto* const init = llvm::ConstantDataArray::getString(mod.getContext(), llvm::StringRef(s.data(), s.size()), true);
        auto* const gv   = new llvm::GlobalVariable(mod, init->getType(), /*isConstant=*/true,
                                                    llvm::GlobalValue::PrivateLinkage, init, "vcd.name");
        gv->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
        return names.emplace(std::string(s), gv).first->second;
    }

    void add(Kind kind, std::string_view label, uint32_t width = 0, uint32_t flags = 0, llvm::Constant* value = nullptr,
             llvm::Constant* z = nullptr, uint32_t count = 0, uint32_t stride = 0, uint64_t left = 0, uint64_t right = 0) {
        llvm::Constant* const none = llvm::ConstantPointerNull::get(ptr);
        rows.push_back(llvm::ConstantStruct::get(
          ty, { llvm::ConstantInt::get(i32, kind), llvm::ConstantInt::get(i32, label.size()),
                label.empty() ? none : name(label), llvm::ConstantInt::get(i32, width), llvm::ConstantInt::get(i32, flags),
                value != nullptr ? value : none, z != nullptr ? z : none, llvm::ConstantInt::get(i32, count),
                llvm::ConstantInt::get(i32, stride), llvm::ConstantInt::get(i64, left), llvm::ConstantInt::get(i64, right) }));
    }

    llvm::Module&                                       mod;
    llvm::Type*                                         i32;
    llvm::Type*                                         i64;
    llvm::PointerType*                                  ptr;
    llvm::StructType*                                   ty;
    std::vector<llvm::Constant*>                        rows;
    std::map<std::string, llvm::Constant*, std::less<>> names;
};

// The function of root that registers the design's dumped signals, built on first
// use whichever body asks: the walk of the scope tree vcd_plan_scope_tree makes,
// addressing every instance absolutely (no record, no sharing watch), into root, and
// the one loop that makes the runtime calls the table's rows stand for.
llvm::Function* Backend::vcd_register_fn() {
    if (decls_.vcd_register_fn != nullptr) {
        return decls_.vcd_register_fn;
    }
    // What the caller's lowering holds that the walk must not see.
    InRoot     in_root(*this);
    const bool share     = share_active_;
    const bool verifying = verifying_;
    share_active_        = false;
    verifying_           = false;

    VcdRows    rows(env_->llmod);
    const auto tops = mod_.tops();
    if (tops.empty()) {
        vcd_plan_scope(rows, mod_.name, kVcdScopeModule);
        for (uint32_t s = 0; s < mod_.signals().size(); ++s) {
            vcd_plan_var(rows, static_cast<Signal>(s));
        }
        rows.add(VcdRows::Upscope, {});
    } else {
        for (const InstanceScope& top : tops) {
            vcd_plan_scope_tree(rows, top);
        }
    }
    auto* const arr   = llvm::ArrayType::get(rows.ty, rows.rows.size());
    auto* const table = new llvm::GlobalVariable(env_->llmod, arr, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage,
                                                 llvm::ConstantArray::get(arr, rows.rows), "clotho.vcd.rows");

    auto* const ptr = llvm::PointerType::getUnqual(ctx_);
    auto* const i32 = b_.getInt32Ty();
    decls_.vcd_register_fn = llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), {}, false),
                                              llvm::Function::InternalLinkage, "clotho.vcd.register", env_->llmod);
    llvm::IRBuilder<> tb(ctx_);
    const auto        block = [&](const char* name) { return llvm::BasicBlock::Create(ctx_, name, decls_.vcd_register_fn); };
    auto* const       entry = block("entry");
    auto* const       head  = block("vcd.head");
    auto* const       body  = block("vcd.row");
    auto* const       latch = block("vcd.next");
    auto* const       done  = block("vcd.done");
    tb.SetInsertPoint(entry);
    tb.CreateBr(head);
    tb.SetInsertPoint(head);
    auto* const i = tb.CreatePHI(i32, 2);
    i->addIncoming(tb.getInt32(0), entry);
    tb.CreateCondBr(tb.CreateICmpULT(i, tb.getInt32(static_cast<uint32_t>(rows.rows.size()))), body, done);
    tb.SetInsertPoint(body);
    llvm::Value* const row   = tb.CreateInBoundsGEP(rows.ty, table, i);
    const auto         field = [&](uint32_t f, llvm::Type* t) { return tb.CreateLoad(t, tb.CreateStructGEP(rows.ty, row, f)); };
    auto* const        sw    = tb.CreateSwitch(field(0, i32), latch, 5);
    const auto         arm   = [&](VcdRows::Kind kind, const char* name) {
        auto* const bb = block(name);
        sw->addCase(tb.getInt32(kind), bb);
        tb.SetInsertPoint(bb);
    };
    arm(VcdRows::Scope, "vcd.scope");
    tb.CreateCall(vcd_scope_fn(), { field(2, ptr), field(1, i32), field(4, i32) });
    tb.CreateBr(latch);
    arm(VcdRows::Upscope, "vcd.upscope");
    tb.CreateCall(vcd_upscope_fn(), {});
    tb.CreateBr(latch);
    arm(VcdRows::Var, "vcd.var");
    tb.CreateCall(vcd_var_fn(), { field(2, ptr), field(1, i32), field(3, i32), field(4, i32), field(5, ptr), field(6, ptr) });
    tb.CreateBr(latch);
    arm(VcdRows::Array, "vcd.array");
    tb.CreateCall(vcd_array_fn(), { field(2, ptr), field(1, i32), field(7, i32), field(3, i32), field(4, i32), field(5, ptr),
                                    field(6, ptr), field(8, i32), field(9, b_.getInt64Ty()), field(10, b_.getInt64Ty()) });
    tb.CreateBr(latch);
    arm(VcdRows::Alias, "vcd.alias");
    tb.CreateCall(vcd_alias_fn(), { field(2, ptr), field(1, i32), field(3, i32), field(4, i32), field(7, i32) });
    tb.CreateBr(latch);
    tb.SetInsertPoint(latch);
    i->addIncoming(tb.CreateAdd(i, tb.getInt32(1)), latch);
    tb.CreateBr(head);
    tb.SetInsertPoint(done);
    tb.CreateRetVoid();

    verifying_    = verifying;
    share_active_ = share;
    return decls_.vcd_register_fn;
}

void Backend::vcd_plan_scope(VcdRows& rows, std::string_view name, uint32_t kind) {
    rows.add(VcdRows::Scope, name, 0, kind);
}

void Backend::vcd_plan_scope_tree(VcdRows& rows, const InstanceScope& sc) {
    vcd_plan_scope(rows, dump_leaf(sc.name), kVcdScopeModule);
    const auto plan_node = [&](auto&& self, const DumpNode& n, bool root) -> void {
        for (const DumpNode::Item& item : n.items) {
            if (item.alias != nullptr) {
                vcd_plan_alias(rows, *item.alias);
            } else {
                vcd_plan_var(rows, item.sig);
            }
        }
        if (root) {
            // The storage only an alias names, in vcd_index_scope's order.
            for (const Signal sig : sc.locals) {
                if (vcd_hidden_[static_cast<uint32_t>(sig)] == 2) {
                    vcd_plan_var(rows, sig, /*hidden=*/true);
                }
            }
        }
        for (const DumpNode& sub : n.nodes) {
            vcd_plan_scope(rows, sub.step.name, vcd_scope_kind(sub.step.kind));
            self(self, sub, false);
            rows.add(VcdRows::Upscope, {});
        }
        for (const InstanceScope* child : n.instances) {
            vcd_plan_scope_tree(rows, *child);
        }
    };
    plan_node(plan_node, dump_tree(mod_, sc), true);
    rows.add(VcdRows::Upscope, {});
}

// A declared signal with no storage of its own (InstanceScope::aliases: a copy
// alias, or a port whose parent supplies its storage) dumps as a second $var on
// its target's identifier code, which LRM 21.7.2.3 allows ("More than one
// reference name can be mapped to the same identifier code"), so it costs no
// dump-var index and no touch. Its target has its type, so the target's width,
// planes and elements describe it; the var type is its own.
void Backend::vcd_plan_alias(VcdRows& rows, const InstanceScope::Alias& a) {
    const int32_t index = vcd_index_[static_cast<uint32_t>(a.target)];
    if (a.info.name.empty() || index < 0) {
        return;
    }
    std::string_view leaf = a.info.name;
    if (const auto pos = leaf.rfind('.'); pos != std::string_view::npos) {
        leaf = leaf.substr(pos + 1);
    }
    if (mod_.signal(a.target).is_event) {
        rows.add(VcdRows::Alias, leaf, 1, 16u, nullptr, nullptr, static_cast<uint32_t>(index));
        return;
    }
    const SignalSlot& s     = slot_of(a.target);
    const uint32_t    flags = (s.four_state ? 1u : 0u) | (a.info.is_net ? 2u : 0u) | (!s.four_state ? 4u : 0u)
                         | (s.is_real ? 8u : 0u);
    if (!s.is_array) {
        rows.add(VcdRows::Alias, leaf, s.width, flags, nullptr, nullptr, static_cast<uint32_t>(index));
        return;
    }
    // One name per element, as rt_vcd_array names the target's (vcd_plan_var
    // refuses a multidimensional one before the alias is reached).
    const Type& at = std::get<Type>(mod_.pool.get(mod_.signal(a.target).type));
    for (uint32_t k = 0; k < s.elem_count; ++k) {
        const int64_t addr = at.left <= at.right ? at.left + static_cast<int64_t>(k) : at.left - static_cast<int64_t>(k);
        rows.add(VcdRows::Alias, std::string(leaf) + "[" + std::to_string(addr) + "]", s.width, flags, nullptr,
                 nullptr, static_cast<uint32_t>(index) + k);
    }
}

// Why a signal's type has no $var form, or nullptr when it has one. Mirrors
// lower/Lower.cpp's vcd_unrepresentable, which is where a declared signal is actually
// refused; this keeps the crash impossible if a path ever reaches codegen
// without that check (an aggregate has no leaf slot type, so the scalar $var
// path below would dereference null).
const char* Backend::vcd_unrepresentable(Ref type) const {
    Ref leaf = type;
    while (std::get<Type>(mod_.pool.get(leaf)).kind == Type::Kind::UnpackedArray) {
        leaf = std::get<Type>(mod_.pool.get(leaf)).element;
    }
    const Type& t = std::get<Type>(mod_.pool.get(leaf));
    switch (t.kind) {
        case Type::Kind::String:
            return "string";
        case Type::Kind::Queue:
            return "queue";
        case Type::Kind::DynArray:
            return "dynamic array";
        case Type::Kind::Assoc:
            return "associative array";
        case Type::Kind::Class:
            return "class handle";
        case Type::Kind::Struct:
            return t.is_packed ? nullptr : "unpacked struct";
        default:
            return nullptr;
    }
}

// Plan the registration of one dumped signal: leaf name, width/flags, and live plane
// pointers. An unpacked array expands to one $var per element (rt_vcd_array); a real /
// shortreal carries RT_VCD_FLAG_REAL and dumps as `$var real` (the runtime
// formats the slot's IEEE-754 bit pattern as a decimal); a named event carries
// RT_VCD_FLAG_EVENT and dumps as `$var event` (see below). A whole-design dump
// must represent every declared signal, so an unrepresentable one (string,
// container, aggregate, class handle, multidimensional array) loud-fails rather
// than being silently omitted (PRINCIPLES.md); an unnamed compiler temporary is not
// a declared variable and is skipped. A `hidden` signal registers for its aliases
// only (vcd_index_scope): RT_VCD_FLAG_HIDDEN, no $var line of its own.
void Backend::vcd_plan_var(VcdRows& rows, Signal sig, bool hidden) {
    const uint32_t hide = hidden ? 32u : 0u;
    const SignalInfo& info = mod_.signal(sig);
    if (info.name.empty()) {
        return;
    }
    std::string leaf = info.name;
    if (const auto pos = leaf.rfind('.'); pos != std::string::npos) {
        leaf = leaf.substr(pos + 1);
    }
    const auto gep = [&](llvm::Type* ty, llvm::Constant* base, std::initializer_list<uint32_t> idx) {
        std::vector<llvm::Constant*> v;
        for (const uint32_t i : idx) {
            v.push_back(b_.getInt32(i));
        }
        return llvm::ConstantExpr::getInBoundsGetElementPtr(ty, base, v);
    };
    if (info.is_event) {
        // A named event (LRM 15.5) has no value, so what the dump carries is
        // occurrences. The row hands the runtime the VARIABLE: at registration it
        // reads the handle and from then on watches that object's last-trigger
        // tick (stamped by emit_event_fire for every trigger form), emitting
        // `1<id>` at each instant the stamp moves. A variable reassigned after
        // `$dumpvars` keeps dumping the object it named then.
        rows.add(VcdRows::Var, leaf, 1, 16 | hide,
                 gep(slot_of(sig).slot_ty, storage_address(slot_of(sig)), { 0, 0 }));
        return;
    }
    const SignalSlot& s = slot_of(sig);
    // Second line of defence behind the frontend's whole-design check
    // (vcd_unrepresentable in lower/Lower.cpp): a string / container / aggregate /
    // class-handle signal has no $var form. A DECLARED one is refused; a
    // compiler-synthesized one (SourceLoc{0}: a gate input net, a materialized
    // container temp) is not design state and is simply not dumped, which is
    // also why the frontend check skips it.
    if (const char* what = vcd_unrepresentable(info.type); what != nullptr) {
        if (info.loc == SourceLoc{ 0 }) {
            return;
        }
        throw BackendError{ std::string("VCD dump of ") + what + " signal '" + info.name + "' is not supported" };
    }
    // Flag bits mirror RT_VCD_FLAG_* (Runtime.h): four-state, net, narrow,
    // real, hidden; the event bit is set on the branch above.
    const uint32_t flags = (s.four_state ? 1u : 0u) | (info.is_net ? 2u : 0u) | (!s.four_state ? 4u : 0u)
                         | (s.is_real ? 8u : 0u) | hide;
    llvm::Constant* storage = storage_address(s);
    if (!s.is_array) {
        rows.add(VcdRows::Var, leaf, s.width, flags, gep(s.slot_ty, storage, { 0, 0 }),
                 s.has_z ? gep(s.slot_ty, storage, { 0, 1 }) : nullptr);
        return;
    }

    // Unpacked array (memory): one $var per element. Multidimensional arrays
    // (a nested UnpackedArray element type) need per-dimension index naming and
    // are deferred.
    const Type& at = std::get<Type>(mod_.pool.get(info.type));
    if (std::get<Type>(mod_.pool.get(at.element)).kind == Type::Kind::UnpackedArray) {
        throw BackendError{ "VCD dump of multidimensional array '" + info.name + "' is not supported" };
    }
    auto* const arr_ty = llvm::cast<llvm::ArrayType>(s.storage_ty);
    const auto  stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(s.slot_ty));
    rows.add(VcdRows::Array, leaf, s.width, flags, gep(arr_ty, storage, { 0, 0, 0 }),
             s.has_z ? gep(arr_ty, storage, { 0, 0, 1 }) : nullptr, s.elem_count, stride, at.left, at.right);
}

// $dumpoff / $dumpon / $dumpall / $dumpflush: forward to the matching runtime
// control entry.
void Backend::lower_dump_control(DumpCtl ctl) {
    switch (ctl) {
        case DumpCtl::Off:
            b_.CreateCall(vcd_nullary_fn("rt_vcd_off"), {});
            return;
        case DumpCtl::On:
            b_.CreateCall(vcd_nullary_fn("rt_vcd_on"), {});
            return;
        case DumpCtl::All:
            b_.CreateCall(vcd_nullary_fn("rt_vcd_all"), {});
            return;
        case DumpCtl::Flush:
            b_.CreateCall(vcd_nullary_fn("rt_vcd_dumpflush"), {});
            return;
    }
    throw BackendError{ "internal: unknown dump control" };
}

} // namespace clotho::ir::backend
