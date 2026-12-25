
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

DumpNode& dump_node(DumpNode& root, const std::vector<DumpScope>& path) {
    DumpNode* n = &root;
    for (const DumpScope& step : path) {
        auto it = std::ranges::find(n->nodes, step, &DumpNode::step);
        if (it == n->nodes.end()) {
            it = n->nodes.insert(n->nodes.end(), DumpNode{ .step = step, .items = {}, .nodes = {}, .instances = {} });
        }
        n = &*it;
    }
    return *n;
}

DumpNode dump_tree(const Module& mod, const InstanceScope& sc) {
    DumpNode root;
    size_t   next_alias = 0;
    for (uint32_t k = 0; k <= sc.signals.size(); ++k) {
        for (; next_alias < sc.aliases.size() && sc.aliases[next_alias].pos == k; ++next_alias) {
            const InstanceScope::Alias& a = sc.aliases[next_alias];
            dump_node(root, a.info.dump_scope).items.push_back({ .sig = Signal{ 0 }, .alias = &a });
        }
        // An automatic variable makes no item, so a block that holds nothing else makes no scope.
        if (k < sc.signals.size() && !mod.signal(sc.signals[k]).automatic) {
            dump_node(root, mod.signal(sc.signals[k]).dump_scope)
              .items.push_back({ .sig = sc.signals[k], .alias = nullptr });
        }
    }
    for (const InstanceScope& child : sc.children) {
        dump_node(root, dump_generate_path(child.name)).instances.push_back(&child);
    }
    return root;
}

// The variables of the packages and `$unit`, one child per package. No instance
// scope lists them. A variable of a type VCD has no form for, or of more than one
// unpacked dimension, is left out: LRM 21.7.5 gives a mapping to some types only.
DumpNode dump_package_tree(const Module& mod, llvm::function_ref<bool(Ref)> has_form) {
    DumpNode root;
    for (uint32_t i = 0; i < mod.signals().size(); ++i) {
        const Signal      sig{ i };
        const SignalInfo& info = mod.signal(sig);
        if (info.dump_scope.empty() || info.dump_scope.front().kind != DumpScope::Kind::Package ||
            !has_form(info.type)) {
            continue;
        }
        dump_node(root, info.dump_scope).items.push_back({ .sig = sig, .alias = nullptr });
    }
    return root;
}

// LRM 21.7.2.1. Generate blocks dump as `begin`.
uint32_t vcd_scope_kind(DumpScope::Kind kind) {
    switch (kind) {
        case DumpScope::Kind::Begin:
        case DumpScope::Kind::Generate:
            return RT_VCD_SCOPE_BEGIN;
        case DumpScope::Kind::Fork:
            return RT_VCD_SCOPE_FORK;
        case DumpScope::Kind::Function:
            return RT_VCD_SCOPE_FUNCTION;
        case DumpScope::Kind::Task:
            return RT_VCD_SCOPE_TASK;
        case DumpScope::Kind::Package:
            return RT_VCD_SCOPE_MODULE; // LRM 21.7.2.1 has no scope_type for a package
    }
    throw BackendError{ ErrorReason::Internal, "internal: unknown dump scope kind" };
}

} // namespace

llvm::Constant* Emitter::vcd_active_gv() {
    return RUNTIME_VAR(rt_vcd_active);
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

// Whether some $dumpvars of the design lists no scope. The header is written
// once, so one such call brings the packages into the dump.
bool DesignEmitter::vcd_dumps_packages() const {
    const auto scan = [](const Ir& ir) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const auto i = static_cast<Index>(k);
            if (ir.tag(i) == Inst::Tag::DumpVars && ir.payload(i).imm != 0) {
                return true;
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

bool DesignEmitter::vcd_package_form(Ref type) const {
    if (!vcd_packages_) {
        return false;
    }
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::UnpackedArray &&
        std::get<Type>(mod_.pool.get(t.element)).kind == Type::Kind::UnpackedArray) {
        return false;
    }
    return vcd_unrepresentable(type) == nullptr;
}

// Must stay in lockstep with vcd_register_fn.
void DesignEmitter::build_vcd_index() {
    design_uses_vcd_ = design_uses_vcd();
    first_vcd_.assign(tree_.size(), -1);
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
        vcd_packages_            = vcd_dumps_packages();
        const auto index_package = [&](auto&& self, const DumpNode& n) -> void {
            for (const DumpNode::Item& item : n.items) {
                vcd_index_signal(item.sig, next);
            }
            for (const DumpNode& sub : n.nodes) {
                self(self, sub);
            }
        };
        index_package(index_package, dump_package_tree(mod_, [&](Ref type) { return vcd_package_form(type); }));
    }
}

void DesignEmitter::vcd_index_scope(const InstanceScope& sc, uint32_t& next) {
    const uint32_t aid = tree_.of_scope(sc.id);
    const auto index = [&](Signal sig) {
        const uint32_t before = next;
        vcd_index_signal(sig, next);
        if (next != before && aid != SignalSlot::no_anchor && first_vcd_[aid] < 0) {
            first_vcd_[aid] = static_cast<int32_t>(before);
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
    if (s.anchor != SignalSlot::no_anchor && design_.first_vcd_[s.anchor] >= 0) {
        if (def_relative_for(s)) {
            return b_.CreateAdd(ctx_field(s.anchor, RecordPart::FirstDump),
                                b_.getInt32(static_cast<uint32_t>(base - design_.first_vcd_[s.anchor])));
        }
        if (llvm::Value* port = bound_port(s); port != nullptr && design_.port_of(s)->vcd != no_port_elem) {
            llvm::Value* index = port_cell(*design_.port_of(s), port, design_.port_of(s)->vcd);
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
    llvm::Value* const index = port_cell(*design_.port_of(s), bound_port(s), design_.port_of(s)->vcd);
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
    llvm::Value* idx = b_.CreateLoad(b_.getInt32Ty(), event_field<&rt_event::vcd>(obj));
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
        path                  = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), fbytes), "dumpfile.path");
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
    b_.CreateCall(design_.sym(vcd_register_fn()), { wheel_ });
}

struct Emitter::VcdRows {
    VcdRows(llvm::Module& m, llvm::StructType* row_ty)
      : mod(m)
      , ty(row_ty) {}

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

    // `label`, `mm` and `z` are the row's pointer members, which `row` leaves unset.
    void add(const rt_vcd_row& row,
             std::string_view  label = {},
             llvm::Constant*   mm    = nullptr,
             llvm::Constant*   z     = nullptr) {
        auto* const i32  = llvm::Type::getInt32Ty(mod.getContext());
        auto* const i64  = llvm::Type::getInt64Ty(mod.getContext());
        auto* const none = llvm::ConstantPointerNull::get(llvm::PointerType::getUnqual(mod.getContext()));
        const auto  word = [&](uint32_t v) -> llvm::Constant* { return llvm::ConstantInt::get(i32, v); };
        const auto  wide = [&](int64_t v) -> llvm::Constant* { return llvm::ConstantInt::getSigned(i64, v); };
        const auto  at   = [&](llvm::Constant* p) -> llvm::Constant* { return p != nullptr ? p : none; };
        rows.push_back(llvm::ConstantStruct::get(ty,
                                                 { word(row.kind),
                                                   word(static_cast<uint32_t>(label.size())),
                                                   label.empty() ? none : name(label),
                                                   word(row.width),
                                                   word(row.flags),
                                                   at(mm),
                                                   at(z),
                                                   word(row.count),
                                                   word(row.stride),
                                                   wide(row.left),
                                                   wide(row.right),
                                                   word(row.index) }));
    }

    llvm::Module&                                       mod;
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

    VcdRows    rows(env_->llmod, vcd_row_ty());
    const auto tops = mod_.tops();
    if (tops.empty()) {
        rows.add({ .kind = RT_VCD_ROW_SCOPE, .flags = RT_VCD_SCOPE_MODULE }, mod_.name);
        for (uint32_t s = 0; s < mod_.signals().size(); ++s) {
            design_.vcd_plan_var(rows, static_cast<Signal>(s));
        }
        rows.add({ .kind = RT_VCD_ROW_UPSCOPE });
    } else {
        for (const InstanceScope& top : tops) {
            design_.vcd_plan_scope_tree(rows, top);
        }
        design_.vcd_plan_packages(rows);
    }
    auto* const arr   = llvm::ArrayType::get(rows.ty, rows.rows.size());
    auto* const table = new llvm::GlobalVariable(env_->llmod, arr, /*isConstant=*/true, llvm::GlobalValue::PrivateLinkage,
                                                 llvm::ConstantArray::get(arr, rows.rows), "clotho.vcd.rows");

    decls_.vcd_register_fn = llvm::Function::Create(llvm::FunctionType::get(b_.getVoidTy(), { raw_ptr_ty() }, false),
                                                    llvm::Function::InternalLinkage,
                                                    "clotho.vcd.register",
                                                    env_->llmod);
    LlvmBuilder tb(ctx_);
    tb.SetInsertPoint(llvm::BasicBlock::Create(ctx_, "entry", decls_.vcd_register_fn));
    tb.CreateCall(RUNTIME_FN(rt_vcd_dumpvars),
                  { decls_.vcd_register_fn->getArg(0),
                    tb.getInt64(mod_.tick_fs),
                    table,
                    tb.getInt32(static_cast<uint32_t>(rows.rows.size())) });
    tb.CreateRetVoid();

    design_.verifying_ = verifying;
    design_.recording_ = recording;
    return decls_.vcd_register_fn;
}

// Each package and `$unit` is a scope beside the top instances (LRM 21.7.1.2:
// "all the variables in the model").
void DesignEmitter::vcd_plan_packages(VcdRows& rows) {
    const auto plan_node = [&](auto&& self, const DumpNode& n) -> void {
        for (const DumpNode::Item& item : n.items) {
            vcd_plan_var(rows, item.sig);
        }
        for (const DumpNode& sub : n.nodes) {
            rows.add({ .kind = RT_VCD_ROW_SCOPE, .flags = vcd_scope_kind(sub.step.kind) }, sub.step.name);
            self(self, sub);
            rows.add({ .kind = RT_VCD_ROW_UPSCOPE });
        }
    };
    plan_node(plan_node, dump_package_tree(mod_, [&](Ref type) { return vcd_package_form(type); }));
}

void DesignEmitter::vcd_plan_scope_tree(VcdRows& rows, const InstanceScope& sc) {
    rows.add({ .kind = RT_VCD_ROW_SCOPE, .flags = RT_VCD_SCOPE_MODULE }, dump_leaf(sc.name));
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
            rows.add({ .kind = RT_VCD_ROW_SCOPE, .flags = vcd_scope_kind(sub.step.kind) }, sub.step.name);
            self(self, sub, false);
            rows.add({ .kind = RT_VCD_ROW_UPSCOPE });
        }
        for (const InstanceScope* child : n.instances) {
            vcd_plan_scope_tree(rows, *child);
        }
    };
    plan_node(plan_node, dump_tree(mod_, sc), true);
    rows.add({ .kind = RT_VCD_ROW_UPSCOPE });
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
        rows.add(
          { .kind = RT_VCD_ROW_ALIAS, .width = 1, .flags = RT_VCD_FLAG_EVENT, .index = static_cast<uint32_t>(index) },
          leaf);
        return;
    }
    const SignalSlot& s     = slot_of(a.target);
    const uint32_t    flags = (s.four_state ? RT_VCD_FLAG_FOUR_STATE : 0u) | (a.info.is_net ? RT_VCD_FLAG_NET : 0u) |
                              (s.is_real ? RT_VCD_FLAG_REAL : 0u);
    if (!s.is_array) {
        rows.add({ .kind = RT_VCD_ROW_ALIAS, .width = s.width, .flags = flags, .index = static_cast<uint32_t>(index) },
                 leaf);
        return;
    }
    const Type& at = std::get<Type>(mod_.pool.get(mod_.signal(a.target).type));
    for (uint32_t k = 0; k < s.elem_count; ++k) {
        const int64_t addr = at.left <= at.right ? at.left + static_cast<int64_t>(k) : at.left - static_cast<int64_t>(k);
        rows.add(
          { .kind = RT_VCD_ROW_ALIAS, .width = s.width, .flags = flags, .index = static_cast<uint32_t>(index) + k },
          std::string(leaf) + "[" + std::to_string(addr) + "]");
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
    const uint32_t    hide = hidden ? RT_VCD_FLAG_HIDDEN : 0u;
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
        rows.add({ .kind  = RT_VCD_ROW_VAR,
                   .width = 1,
                   .flags = RT_VCD_FLAG_EVENT | hide,
                   .index = static_cast<uint32_t>(vcd_index_[static_cast<uint32_t>(sig)]) },
                 leaf,
                 gep(slot_of(sig).slot_ty, storage_address(slot_of(sig)), { 0, 0 }));
        return;
    }
    const SignalSlot& s = slot_of(sig);
    // Compiler-synthesized temporaries (SourceLoc{0}) are skipped.
    if (const char* what = vcd_unrepresentable(info.type); what != nullptr) {
        if (info.loc == SourceLoc{ 0 }) {
            return;
        }
        throw BackendError{ ErrorReason::Unsupported,
                            std::string("VCD dump of ") + what + " signal '" + info.name + "' is not supported" };
    }
    const uint32_t  flags   = (s.four_state ? RT_VCD_FLAG_FOUR_STATE : 0u) | (info.is_net ? RT_VCD_FLAG_NET : 0u) |
                              (s.is_real ? RT_VCD_FLAG_REAL : 0u) | hide;
    const auto      index   = static_cast<uint32_t>(vcd_index_[static_cast<uint32_t>(sig)]);
    llvm::Constant* storage = storage_address(s);
    if (!s.is_array) {
        rows.add({ .kind = RT_VCD_ROW_VAR, .width = s.width, .flags = flags, .index = index },
                 leaf,
                 gep(s.slot_ty, storage, { 0, 0 }),
                 s.has_z ? gep(s.slot_ty, storage, { 0, 1 }) : nullptr);
        return;
    }

    // TODO: multidimensional arrays need per-dimension index naming.
    const Type& at = std::get<Type>(mod_.pool.get(info.type));
    if (std::get<Type>(mod_.pool.get(at.element)).kind == Type::Kind::UnpackedArray) {
        throw BackendError{ ErrorReason::Unsupported,
                            "VCD dump of multidimensional array '" + info.name + "' is not supported" };
    }
    const auto  stride = static_cast<uint32_t>(layout_of(s.slot_ty).extent().bytes);
    rows.add({ .kind   = RT_VCD_ROW_ARRAY,
               .width  = s.width,
               .flags  = flags,
               .count  = s.elem_count,
               .stride = stride,
               .left   = at.left,
               .right  = at.right,
               .index  = index },
             leaf,
             gep(s.slot_ty, storage, { 0, 0 }),
             s.has_z ? gep(s.slot_ty, storage, { 0, 1 }) : nullptr);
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
    throw BackendError{ ErrorReason::Internal, "internal: unknown dump control" };
}

} // namespace clotho::ir::backend
