
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// Container handles are boundaries (traced via rt_elem_ops). `chandle` is excluded.
void Emitter::collect_class_handles(Ref type, uint64_t base, std::vector<uint32_t>& out) {
    [[maybe_unused]] static constexpr uint32_t kWalkStepsMax = 1u << 24;
    struct Node {
        Ref      type;
        uint64_t base;
    };
    std::vector<Node>         work{ { type, base } };
    [[maybe_unused]] uint32_t steps = 0;
    while (!work.empty()) {
        ++steps;
        assert(steps < kWalkStepsMax && "class storage walk did not converge");
        const Node  n = work.back();
        work.pop_back();
        const Type& t = std::get<Type>(mod_.pool.get(n.type));
        if (types::is_object_handle(mod_.pool, n.type)) {
            assert(n.base % 8 == 0 && "a handle word is 8-byte aligned");
            out.push_back(static_cast<uint32_t>(n.base));
            continue;
        }
        if (t.kind == Type::Kind::UnpackedArray) {
            const uint64_t stride = storage_.extent(t.element).bytes;
            for (uint64_t k = 0; k < array_dim(t); ++k) {
                work.push_back({ t.element, n.base + k * stride });
            }
            continue;
        }
        if (t.kind == Type::Kind::Struct && !t.is_packed) {
            const FieldLayout& members = storage_.members(n.type);
            uint32_t           f       = 0;
            for (const Field& fld : mod_.pool.struct_fields(t.fields_id)) {
                work.push_back({ fld.type, n.base + members.offset(f++) });
            }
        }
    }
}

void DesignEmitter::build_rng_global() {
    auto* arrty = llvm::ArrayType::get(llvm::Type::getInt64Ty(ctx_), 4);
    rng_global_ = new llvm::GlobalVariable(env_->llmod, arrty, false,
                                           llvm::GlobalValue::InternalLinkage,
                                           llvm::ConstantAggregateZero::get(arrty), "clotho.rng");
}

} // namespace clotho::ir::backend
