// LLVM types derived from the runtime's C declarations. A runtime function's LLVM declaration
// comes from the type of its C declaration, and a struct mirror from the types of the C struct's
// members, so neither can disagree with the C the runtime is compiled from.

#pragma once

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

#include <llvm/ADT/StringRef.h>
#include <llvm/IR/DataLayout.h>
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/Module.h>

namespace clotho::ir::backend::rt_types {

template <class>
inline constexpr bool kUnsupported = false;

template<class S>
llvm::StructType* literal_struct(llvm::LLVMContext& ctx);

// The LLVM type of a value of C type `T` in memory, as a struct member.
template <class T>
llvm::Type* storage_type(llvm::LLVMContext& ctx) {
    using U = std::remove_cv_t<T>;
    if constexpr (std::is_enum_v<U>) {
        return storage_type<std::underlying_type_t<U>>(ctx);
    } else if constexpr (std::is_pointer_v<U>) {
        return llvm::PointerType::getUnqual(ctx);
    } else if constexpr (std::is_same_v<U, bool>) {
        static_assert(sizeof(bool) == 1);
        return llvm::Type::getInt8Ty(ctx);
    } else if constexpr (std::is_integral_v<U>) {
        return llvm::IntegerType::get(ctx, 8 * sizeof(U));
    } else if constexpr (std::is_same_v<U, double>) {
        return llvm::Type::getDoubleTy(ctx);
    } else if constexpr (std::is_same_v<U, float>) {
        return llvm::Type::getFloatTy(ctx);
    } else if constexpr (std::is_class_v<U>) {
        return literal_struct<U>(ctx);
    } else {
        static_assert(kUnsupported<U>, "a mirrored member must be a scalar, a pointer or a struct");
        return nullptr;
    }
}

// The LLVM type of a parameter or return value of C type `T`. The declarations carry no
// zeroext/signext attributes. That is correct for 32- and 64-bit integers on x86-64 and AArch64,
// and wrong for narrower ones on some ABIs (Apple AArch64 makes the caller extend them), so those
// are rejected.
template <class T>
llvm::Type* abi_type(llvm::LLVMContext& ctx) {
    using U = std::remove_cv_t<T>;
    if constexpr (std::is_void_v<U>) {
        return llvm::Type::getVoidTy(ctx);
    } else if constexpr (std::is_enum_v<U>) {
        return abi_type<std::underlying_type_t<U>>(ctx);
    } else if constexpr (std::is_integral_v<U>) {
        static_assert(sizeof(U) >= 4, "a runtime function passes or returns an integer narrower than 32 bits");
        return llvm::IntegerType::get(ctx, 8 * sizeof(U));
    } else if constexpr (std::is_pointer_v<U> || std::is_floating_point_v<U>) {
        return storage_type<U>(ctx);
    } else {
        static_assert(kUnsupported<U>, "a runtime function takes or returns this type by value; pass a pointer");
        return nullptr;
    }
}

template <class F>
struct Signature {
    static_assert(kUnsupported<F>, "not a pointer to a non-variadic function");
};

template <class R, class... A, bool NoExcept>
struct Signature<R (*)(A...) noexcept(NoExcept)> {
    static llvm::FunctionType* get(llvm::LLVMContext& ctx) {
        const std::array<llvm::Type*, sizeof...(A)> params{ abi_type<A>(ctx)... };
        return llvm::FunctionType::get(abi_type<R>(ctx), params, /*isVarArg=*/false);
    }
};

// Declares the runtime function `name` in `mod`, typed from `Fn`, its C declaration. `name` must
// be the C name of `Fn` (RUNTIME_FN in Emitter.h passes both from one identifier).
template <auto Fn>
llvm::FunctionCallee declare(llvm::Module& mod, llvm::StringRef name) {
    llvm::FunctionType* ty = Signature<decltype(Fn)>::get(mod.getContext());
    [[maybe_unused]] const llvm::Function* existing = mod.getFunction(name);
    assert((existing == nullptr || existing->getFunctionType() == ty) &&
           "the module already declares this runtime function with another type");
    return mod.getOrInsertFunction(name, ty);
}

// An initializer that converts to the type of any member of `S` but an array.
template<class S>
struct AnyInit {
    template<class T>
        requires(!std::is_same_v<T, S>)
    constexpr operator T()
      const noexcept; // NOLINT(google-explicit-constructor): never defined, only used in unevaluated contexts
};

template<class S, size_t... I>
constexpr bool initializable_with(std::index_sequence<I...>) {
    return requires { S{ (static_cast<void>(I), AnyInit<S>{})... }; };
}

inline constexpr size_t max_members = 16;

// The number of members of `S`: the most initializers it takes. One more than max_members stands
// for any greater number.
template<class S, size_t N = max_members + 1>
constexpr size_t member_count() {
    if constexpr (initializable_with<S>(std::make_index_sequence<N>{})) {
        return N;
    } else {
        return member_count<S, N - 1>();
    }
}

// Calls `f` with every member of `s`, in declaration order. A struct with an array member does not
// compile: its count includes the array's elements.
template<class S, class F>
constexpr auto with_members(const S& s, F f) {
    constexpr size_t n = member_count<S>();
    static_assert(n <= max_members, "a struct this large needs another case here");
    if constexpr (n == 1) {
        const auto& [m0] = s;
        return f(m0);
    } else if constexpr (n == 2) {
        const auto& [m0, m1] = s;
        return f(m0, m1);
    } else if constexpr (n == 3) {
        const auto& [m0, m1, m2] = s;
        return f(m0, m1, m2);
    } else if constexpr (n == 4) {
        const auto& [m0, m1, m2, m3] = s;
        return f(m0, m1, m2, m3);
    } else if constexpr (n == 5) {
        const auto& [m0, m1, m2, m3, m4] = s;
        return f(m0, m1, m2, m3, m4);
    } else if constexpr (n == 6) {
        const auto& [m0, m1, m2, m3, m4, m5] = s;
        return f(m0, m1, m2, m3, m4, m5);
    } else if constexpr (n == 7) {
        const auto& [m0, m1, m2, m3, m4, m5, m6] = s;
        return f(m0, m1, m2, m3, m4, m5, m6);
    } else if constexpr (n == 8) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7);
    } else if constexpr (n == 9) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7, m8);
    } else if constexpr (n == 10) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7, m8, m9);
    } else if constexpr (n == 11) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10);
    } else if constexpr (n == 12) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11);
    } else if constexpr (n == 13) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12);
    } else if constexpr (n == 14) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13);
    } else if constexpr (n == 15) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14);
    } else if constexpr (n == 16) {
        const auto& [m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14, m15] = s;
        return f(m0, m1, m2, m3, m4, m5, m6, m7, m8, m9, m10, m11, m12, m13, m14, m15);
    }
}

template<class S>
inline constexpr S zero{};

template<class M>
struct MemberOf;

template<class S, class T>
struct MemberOf<T S::*> {
    using Owner = S;
};

template<auto M>
constexpr unsigned index_of() {
    constexpr const auto& s = zero<typename MemberOf<decltype(M)>::Owner>;
    return with_members(s, [&](const auto&... m) {
        unsigned index = 0;
        (void)((static_cast<const void*>(&m) == static_cast<const void*>(&(s.*M)) || (++index, false)) || ...);
        return index;
    });
}

// The place of member `M` in its struct's mirror, for a GEP or a constant's operand.
template<auto M>
inline constexpr unsigned field_index = index_of<M>();

template<class S>
auto field_types(llvm::LLVMContext& ctx) {
    return with_members(zero<S>, [&](const auto&... m) {
        return std::array<llvm::Type*, sizeof...(m)>{ storage_type<std::remove_cvref_t<decltype(m)>>(ctx)... };
    });
}

template<class S>
llvm::StructType* literal_struct(llvm::LLVMContext& ctx) {
    return llvm::StructType::get(ctx, field_types<S>(ctx));
}

template<class S>
void check_mirror(const llvm::DataLayout& dl, llvm::StructType* st) {
    static_assert(std::is_standard_layout_v<S> && std::is_trivially_default_constructible_v<S> &&
                    std::is_aggregate_v<S>,
                  "a mirrored struct is a plain C struct");
    [[maybe_unused]] const llvm::StructLayout* layout = dl.getStructLayout(st);
    assert(layout->getSizeInBytes() == sizeof(S) && "the mirror's size differs from the C struct's");
    with_members(zero<S>, [&](const auto&... m) {
        unsigned   k     = 0;
        const auto check = [&]<class T>(const T& member) {
            [[maybe_unused]] const auto offset =
              reinterpret_cast<const char*>(&member) - reinterpret_cast<const char*>(&zero<S>);
            assert(layout->getElementOffset(k) == static_cast<uint64_t>(offset) &&
                   "a mirror member's offset differs from the C struct's");
            ++k;
            if constexpr (std::is_class_v<T>) {
                check_mirror<T>(dl, literal_struct<T>(st->getContext()));
            }
        };
        (check(m), ...);
    });
}

// The LLVM struct `name` mirroring C struct `S`. Its layout on `dl` is checked against the host
// compiler's layout of `S` when it is built.
template<class S>
llvm::StructType* mirror(llvm::LLVMContext& ctx, const llvm::DataLayout& dl, llvm::StringRef name) {
    llvm::StructType* st = llvm::StructType::create(ctx, field_types<S>(ctx), name);
    check_mirror<S>(dl, st);
    return st;
}

// Same checks as `mirror`, returning an unnamed literal struct type.
template<class S>
llvm::StructType* mirror_literal(llvm::LLVMContext& ctx, const llvm::DataLayout& dl) {
    llvm::StructType* st = literal_struct<S>(ctx);
    check_mirror<S>(dl, st);
    return st;
}

} // namespace clotho::ir::backend::rt_types
