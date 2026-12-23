
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

namespace {

// Shared by dump-var numbering and the registration table so their orders cannot disagree.
struct DumpNode {
    // `alias` is null for a signal.
    struct Item {
        Signal                      sig{ 0 };
        const InstanceScope::Alias* alias = nullptr;
    };

    DumpScope                         step;
    std::vector<Item>                 items;
    std::vector<DumpNode>             nodes;
    std::vector<const InstanceScope*> instances;
};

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

// LRM 21.7.2.1. Generate blocks dump as `begin`.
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

llvm::Constant* Emitter::vcd_active_gv() {
    return env_->llmod.getOrInsertGlobal("rt_vcd_active", b_.getInt8Ty());
}

// `make_args` runs inside the taken branch to keep index loads off the inactive path.
void BodyEmitter::emit_guarded_vcd_touch(llvm::FunctionCallee                                     fn,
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

// Scan function bodies too because $dumpfile/$dumpvars may live in a task.
bool Emitter::design_uses_vcd() const {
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

// Must stay in lockstep with vcd_plan_var and vcd_plan_scope_tree.
void DesignEmitter::build_vcd_index() {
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

void DesignEmitter::vcd_index_scope(const InstanceScope& sc, uint32_t& next) {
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

void DesignEmitter::vcd_index_signal(Signal sig, uint32_t& next) {
    const SignalInfo& info = mod_.signal(sig);
    if (info.name.empty()) {
        return;
    }
    if (vcd_unrepresentable(info.type) != nullptr) {
        return;
    }
    const SignalSlot& s = slot_of(sig);
    if (s.is_array) {
        vcd_index_[static_cast<uint32_t>(sig)] = static_cast<int32_t>(next);
        next += s.elem_count;
        return;
    }
    vcd_index_[static_cast<uint32_t>(sig)] = static_cast<int32_t>(next++);
}

llvm::Value* BodyEmitter::vcd_index_value(Signal sig, int32_t base) {
    const SignalSlot& s = design_.slot_of(sig);
    if (s.anchor != SignalSlot::no_anchor && design_.anchors_[s.anchor].first_vcd >= 0) {
        Anchor& a = design_.anchors_[s.anchor];
        if (def_relative_for(s)) {
            return b_.CreateAdd(ctx_field(a, kCtxFirstVcd, b_.getInt32Ty()),
                                b_.getInt32(static_cast<uint32_t>(base - a.first_vcd)));
        }
        if (llvm::Value* port = bound_port(s); port != nullptr && design_.port_of(s)->vcd != no_port_elem) {
            llvm::Value* index = b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(design_.port_of(s)->ty, port, design_.port_of(s)->vcd));
            assert(base == design_.vcd_index_[static_cast<uint32_t>(sig)]);
            return index;
        }
    }
    if (s.anchor != SignalSlot::no_anchor) {
        design_.taint("names the dump-var index of a signal of one instance");
    }
    return b_.getInt32(static_cast<uint32_t>(base));
}

// `leaves` is how many array elements the write to `lv` covers. No-op for non-dumped signals and
// PreInit stores.
void BodyEmitter::vcd_touch_lvalue(const LValueInfo& lv, uint32_t leaves) {
    if (!design_.design_uses_vcd_ || silent_stores_ || !lv.is_signal) {
        return;
    }
    if (vcd_touch_bound(lv.sig)) {
        return;
    }
    const int32_t base = design_.vcd_index_[static_cast<uint32_t>(lv.sig)];
    if (base < 0) {
        return;
    }
    const SignalSlot& s = design_.slot_of(lv.sig);
    if (s.is_array) {
        if (lv.path.empty()) {
            emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch_range), [&] {
                return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(lv.sig, base),
                                                           b_.getInt32(s.elem_count) };
            });
            return;
        }
        const auto index = [&] {
            // Every element is its own dump var, numbered in storage order.
            llvm::Value* n    = vcd_index_value(lv.sig, base);
            Ref          type = s.ir_type;
            for (const PathStep& step : lv.path) {
                type = std::get<Type>(mod_.pool.get(type)).element;
                n    = b_.CreateAdd(n, b_.CreateMul(step.index, b_.getInt32(array_leaf_count(type))));
            }
            return n;
        };
        if (leaves == 1) {
            emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch),
                                   [&] { return llvm::SmallVector<llvm::Value*, 2>{ index() }; });
        } else {
            emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch_range),
                                   [&] { return llvm::SmallVector<llvm::Value*, 2>{ index(), b_.getInt32(leaves) }; });
        }
        return;
    }
    emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch), [&] {
        return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(lv.sig, base) };
    });
}

void BodyEmitter::vcd_touch_signal(Signal sig) {
    if (!design_.design_uses_vcd_) {
        return;
    }
    if (vcd_touch_bound(sig)) {
        return;
    }
    const int32_t base = design_.vcd_index_[static_cast<uint32_t>(sig)];
    if (base >= 0) {
        emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch), [&] {
            return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(sig, base) };
        });
    }
}

bool DesignEmitter::signal_dumped(Signal sig) const {
    return design_uses_vcd_ && vcd_index_[static_cast<uint32_t>(sig)] >= 0;
}

bool BodyEmitter::vcd_touch_bound(Signal sig) {
    const SignalSlot& s = design_.slot_of(sig);
    if (!design_.uniform(sig) || s.is_array || design_.port_of(s) == nullptr || binding_of(s) == no_bind) {
        return false;
    }
    llvm::Function* const f      = b_.GetInsertBlock()->getParent();
    llvm::Value* const    active = b_.CreateLoad(b_.getInt8Ty(), vcd_active_gv());
    auto* const           chk    = llvm::BasicBlock::Create(ctx_, "vcd.bound", f);
    auto* const           touch  = llvm::BasicBlock::Create(ctx_, "vcd.touch", f);
    auto* const           cont   = llvm::BasicBlock::Create(ctx_, "vcd.cont", f);
    b_.CreateCondBr(b_.CreateICmpNE(active, b_.getInt8(0)), chk, cont);
    b_.SetInsertPoint(chk);
    llvm::Value* const index = b_.CreateLoad(b_.getInt32Ty(), b_.CreateStructGEP(design_.port_of(s)->ty, bound_port(s), design_.port_of(s)->vcd));
    b_.CreateCondBr(b_.CreateICmpNE(index, b_.getInt32(~0u)), touch, cont);
    b_.SetInsertPoint(touch);
    b_.CreateCall(RUNTIME_FN(rt_vcd_touch), { index });
    b_.CreateBr(cont);
    b_.SetInsertPoint(cont);
    return true;
}

void BodyEmitter::vcd_touch_array(Signal sig) {
    if (!design_.design_uses_vcd_) {
        return;
    }
    const int32_t base = design_.vcd_index_[static_cast<uint32_t>(sig)];
    if (base >= 0) {
        emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch_range), [&] {
            return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(sig, base),
                                                       b_.getInt32(design_.slot_of(sig).elem_count) };
        });
    }
}

void BodyEmitter::vcd_touch_event_obj(llvm::Value* obj) {
    if (!design_.design_uses_vcd_) {
        return;
    }
    llvm::Value* idx = b_.CreateLoad(b_.getInt32Ty(), event_field(obj, kEventVcd));
    emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch), [&] {
        return llvm::SmallVector<llvm::Value*, 2>{ idx };
    }, b_.CreateICmpSGE(idx, b_.getInt32(0)));
}

void BodyEmitter::vcd_touch_event_unused(Signal sig) {
    if (!design_.design_uses_vcd_) {
        return;
    }
    const int32_t base = design_.vcd_index_[static_cast<uint32_t>(sig)];
    if (base >= 0) {
        emit_guarded_vcd_touch(RUNTIME_FN(rt_vcd_touch), [&] {
            return llvm::SmallVector<llvm::Value*, 2>{ vcd_index_value(sig, base) };
        });
    }
}

// forward=1 for string objects; forward=0 for packed-ASCII vectors.
void BodyEmitter::lower_dump_file(Index i) {
    const Index   fname = ir_->payload(i).unary;
    const ValueType fty   = type_of(fname);
    llvm::Value*  path  = nullptr;
    llvm::Value*  len   = nullptr;
    uint32_t      fwd   = 0;
    if (fty.is_string) {
        llvm::Value* handle = str_of(fname);
        path                = b_.CreateCall(RUNTIME_FN(rt_string_data), { handle });
        len                 = b_.CreateTrunc(b_.CreateCall(RUNTIME_FN(rt_string_len), { handle }), b_.getInt32Ty());
        fwd                 = 1;
    } else {
        const uint32_t fbytes = std::max<uint32_t>((fty.width + 7) / 8, 1);
        path                  = b_.CreateAlloca(b_.getInt8Ty(), b_.getInt32(fbytes), "dumpfile.path");
        len                   = b_.getInt32(fbytes);
        b_.CreateAlignedStore(must_of(fname), path, llvm::Align(1));
    }
    b_.CreateCall(RUNTIME_FN(rt_vcd_open), { path, len, b_.getInt32(fwd) });
}

void BodyEmitter::lower_dump_limit(Index i) {
    const Index n = ir_->payload(i).unary;
    b_.CreateCall(RUNTIME_FN(rt_vcd_limit), { cast(must_of(n), 64, false) });
}

// Registration runs in root (vcd_register_fn) so unit code names no instance.
void BodyEmitter::lower_dump_vars() {
    b_.CreateCall(RUNTIME_FN(rt_vcd_begin),
                  { wheel_, b_.getInt64(mod_.tick_fs), b_.getInt32(mod_.timeformat_units) });
    b_.CreateCall(design_.sym(vcd_register_fn()), {});
    b_.CreateCall(RUNTIME_FN(rt_vcd_start), {});
}

struct Emitter::VcdRows {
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

llvm::Function* BodyEmitter::vcd_register_fn() {
    if (decls_.vcd_register_fn != nullptr) {
        return decls_.vcd_register_fn;
    }
    // Root's, whichever body asks for it first.
    InRoot             in_root(*this);
    LoweredBody* const recording = std::exchange(design_.recording_, nullptr);
    const bool         verifying = std::exchange(design_.verifying_, false);

    VcdRows    rows(env_->llmod);
    const auto tops = mod_.tops();
    if (tops.empty()) {
        vcd_plan_scope(rows, mod_.name, kVcdScopeModule);
        for (uint32_t s = 0; s < mod_.signals().size(); ++s) {
            design_.vcd_plan_var(rows, static_cast<Signal>(s));
        }
        rows.add(VcdRows::Upscope, {});
    } else {
        for (const InstanceScope& top : tops) {
            design_.vcd_plan_scope_tree(rows, top);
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
    tb.CreateCall(RUNTIME_FN(rt_vcd_scope), { field(2, ptr), field(1, i32), field(4, i32) });
    tb.CreateBr(latch);
    arm(VcdRows::Upscope, "vcd.upscope");
    tb.CreateCall(RUNTIME_FN(rt_vcd_upscope), {});
    tb.CreateBr(latch);
    arm(VcdRows::Var, "vcd.var");
    tb.CreateCall(RUNTIME_FN(rt_vcd_var), { field(2, ptr), field(1, i32), field(3, i32), field(4, i32), field(5, ptr), field(6, ptr) });
    tb.CreateBr(latch);
    arm(VcdRows::Array, "vcd.array");
    tb.CreateCall(RUNTIME_FN(rt_vcd_array), { field(2, ptr), field(1, i32), field(7, i32), field(3, i32), field(4, i32), field(5, ptr),
                                    field(6, ptr), field(8, i32), field(9, b_.getInt64Ty()), field(10, b_.getInt64Ty()) });
    tb.CreateBr(latch);
    arm(VcdRows::Alias, "vcd.alias");
    tb.CreateCall(RUNTIME_FN(rt_vcd_alias), { field(2, ptr), field(1, i32), field(3, i32), field(4, i32), field(7, i32) });
    tb.CreateBr(latch);
    tb.SetInsertPoint(latch);
    i->addIncoming(tb.CreateAdd(i, tb.getInt32(1)), latch);
    tb.CreateBr(head);
    tb.SetInsertPoint(done);
    tb.CreateRetVoid();

    design_.verifying_ = verifying;
    design_.recording_ = recording;
    return decls_.vcd_register_fn;
}

void Emitter::vcd_plan_scope(VcdRows& rows, std::string_view name, uint32_t kind) {
    rows.add(VcdRows::Scope, name, 0, kind);
}

void DesignEmitter::vcd_plan_scope_tree(VcdRows& rows, const InstanceScope& sc) {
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

// LRM 21.7.2.3. Aliases share their target's identifier code and dump-var index.
void DesignEmitter::vcd_plan_alias(VcdRows& rows, const InstanceScope::Alias& a) {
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
    const Type& at = std::get<Type>(mod_.pool.get(mod_.signal(a.target).type));
    for (uint32_t k = 0; k < s.elem_count; ++k) {
        const int64_t addr = at.left <= at.right ? at.left + static_cast<int64_t>(k) : at.left - static_cast<int64_t>(k);
        rows.add(VcdRows::Alias, std::string(leaf) + "[" + std::to_string(addr) + "]", s.width, flags, nullptr,
                 nullptr, static_cast<uint32_t>(index) + k);
    }
}

const char* Emitter::vcd_unrepresentable(Ref type) const {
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

// RT_VCD_FLAG_HIDDEN registers for aliases only with no $var line of its own.
void DesignEmitter::vcd_plan_var(VcdRows& rows, Signal sig, bool hidden) {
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
        // LRM 15.5. Watches the object the handle named at $dumpvars time.
        rows.add(VcdRows::Var, leaf, 1, 16 | hide,
                 gep(slot_of(sig).slot_ty, storage_address(slot_of(sig)), { 0, 0 }));
        return;
    }
    const SignalSlot& s = slot_of(sig);
    // Compiler-synthesized temporaries (SourceLoc{0}) are skipped.
    if (const char* what = vcd_unrepresentable(info.type); what != nullptr) {
        if (info.loc == SourceLoc{ 0 }) {
            return;
        }
        throw BackendError{ std::string("VCD dump of ") + what + " signal '" + info.name + "' is not supported" };
    }
    const uint32_t flags = (s.four_state ? 1u : 0u) | (info.is_net ? 2u : 0u) | (!s.four_state ? 4u : 0u)
                         | (s.is_real ? 8u : 0u) | hide;
    llvm::Constant* storage = storage_address(s);
    if (!s.is_array) {
        rows.add(VcdRows::Var, leaf, s.width, flags, gep(s.slot_ty, storage, { 0, 0 }),
                 s.has_z ? gep(s.slot_ty, storage, { 0, 1 }) : nullptr);
        return;
    }

    // TODO: multidimensional arrays need per-dimension index naming.
    const Type& at = std::get<Type>(mod_.pool.get(info.type));
    if (std::get<Type>(mod_.pool.get(at.element)).kind == Type::Kind::UnpackedArray) {
        throw BackendError{ "VCD dump of multidimensional array '" + info.name + "' is not supported" };
    }
    const auto  stride = static_cast<uint32_t>(env_->llmod.getDataLayout().getTypeAllocSize(s.slot_ty));
    rows.add(VcdRows::Array,
             leaf,
             s.width,
             flags,
             gep(s.slot_ty, storage, { 0, 0 }),
             s.has_z ? gep(s.slot_ty, storage, { 0, 1 }) : nullptr,
             s.elem_count,
             stride,
             at.left,
             at.right);
}

void BodyEmitter::lower_dump_control(DumpCtl ctl) {
    switch (ctl) {
        case DumpCtl::Off:
            b_.CreateCall(RUNTIME_FN(rt_vcd_off), {});
            return;
        case DumpCtl::On:
            b_.CreateCall(RUNTIME_FN(rt_vcd_on), {});
            return;
        case DumpCtl::All:
            b_.CreateCall(RUNTIME_FN(rt_vcd_all), {});
            return;
        case DumpCtl::Flush:
            b_.CreateCall(RUNTIME_FN(rt_vcd_dumpflush), {});
            return;
    }
    throw BackendError{ "internal: unknown dump control" };
}

} // namespace clotho::ir::backend
