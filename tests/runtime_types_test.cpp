#include <doctest/doctest.h>

#include <cstdint>

#include <llvm/IR/DataLayout.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>

#include "ir/llvm/RuntimeTypes.h"
#include "runtime/Gc.h"
#include "runtime/Runtime.h"

namespace rt_types = clotho::ir::backend::rt_types;

namespace {

// x86-64 ELF. The layouts checked here are the same on every 64-bit target Clotho builds for.
constexpr const char* kLayout = "e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128";

struct WithArray {
    uint32_t n;
    uint8_t  bytes[5];
    void*    p;
};

} // namespace

TEST_CASE("a runtime function is declared with the LLVM type of its C declaration") {
    llvm::LLVMContext ctx;
    llvm::Module      mod("m", ctx);
    // void rt_fwrite(int32_t, const char*, uint32_t, const rt_arg*)
    llvm::FunctionCallee f = rt_types::declare<&rt_fwrite>(mod, "rt_fwrite");
    auto* ptr                    = llvm::PointerType::getUnqual(ctx);
    auto* i32                    = llvm::Type::getInt32Ty(ctx);
    CHECK(f.getFunctionType() == llvm::FunctionType::get(llvm::Type::getVoidTy(ctx), { i32, ptr, i32, ptr }, false));
    // A second declaration is the same function, not a renamed copy.
    CHECK(rt_types::declare<&rt_fwrite>(mod, "rt_fwrite").getCallee() == f.getCallee());
    CHECK(mod.getFunction("rt_fwrite") == f.getCallee());

    // uint32_t rt_key_span_eq(const uint8_t*, uint32_t, const uint8_t*, uint32_t)
    llvm::FunctionCallee ke = rt_types::declare<&rt_key_span_eq>(mod, "rt_key_span_eq");
    CHECK(ke.getFunctionType() == llvm::FunctionType::get(i32, { ptr, i32, ptr, i32 }, false));
}

TEST_CASE("a struct mirror has the C struct's member types and layout") {
    static_assert(rt_types::flat_member_count<rt_gc_frame>() == 6);
    static_assert(rt_types::flat_member_count<WithArray>() == 7, "an array member counts once per element");

    llvm::LLVMContext       ctx;
    const llvm::DataLayout  dl(kLayout);
    llvm::StructType* frame = rt_types::mirror<rt_gc_frame, &rt_gc_frame::prev, &rt_gc_frame::next,
                                               &rt_gc_frame::base, &rt_gc_frame::bytes, &rt_gc_frame::ran,
                                               &rt_gc_frame::open>(ctx, dl, "clotho.gcframe");
    auto* ptr = llvm::PointerType::getUnqual(ctx);
    auto* i8  = llvm::Type::getInt8Ty(ctx);
    CHECK(frame->getName() == "clotho.gcframe");
    CHECK(frame->elements() ==
          llvm::ArrayRef<llvm::Type*>({ ptr, ptr, ptr, llvm::Type::getInt64Ty(ctx), i8, i8 }));
    CHECK(dl.getTypeAllocSize(frame) == sizeof(rt_gc_frame));

    llvm::StructType* arr = rt_types::mirror<WithArray, &WithArray::n, &WithArray::bytes, &WithArray::p>(ctx, dl, "t");
    CHECK(arr->getElementType(1) == llvm::ArrayType::get(i8, 5));
    CHECK(dl.getStructLayout(arr)->getElementOffset(2) == offsetof(WithArray, p));
}
