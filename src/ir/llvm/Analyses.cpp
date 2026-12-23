
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

// Container handles are boundaries (traced via rt_elem_ops). `chandle` is excluded.
void Emitter::collect_class_handles(Ref type, uint64_t base, std::vector<uint32_t>& out) {
    storage_.for_each_leaf(
      type, base, [&](Ref leaf) { return types::is_object_handle(mod_.pool, leaf); },
      [&](Ref /*leaf*/, uint64_t offset) {
          assert(offset % 8 == 0 && "a handle word is 8-byte aligned");
          out.push_back(static_cast<uint32_t>(offset));
      });
}

void DesignEmitter::build_rng_global() {
    auto* arrty = llvm::ArrayType::get(llvm::Type::getInt64Ty(ctx_), 4);
    rng_global_ = new llvm::GlobalVariable(env_->llmod, arrty, false,
                                           llvm::GlobalValue::InternalLinkage,
                                           llvm::ConstantAggregateZero::get(arrty), "clotho.rng");
}

} // namespace clotho::ir::backend
