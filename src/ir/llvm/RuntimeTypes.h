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

template<auto... M>
struct MemberList {};

// The members of C struct `S`, as pointers to members in declaration order: a MemberList base
// (RuntimeLayouts.h).
template<class S>
struct Members;

template<class S>
llvm::StructType* literal_struct(llvm::LLVMContext& ctx);

// The LLVM type of a value of C type `T` in memory: a struct member or an array element.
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
    } else if constexpr (std::is_bounded_array_v<U>) {
        return llvm::ArrayType::get(storage_type<std::remove_extent_t<U>>(ctx), std::extent_v<U>);
    } else if constexpr (std::is_class_v<U>) {
        return literal_struct<U>(ctx);
    } else {
        static_assert(kUnsupported<U>, "a mirrored member must be a scalar, a pointer, a struct or an array of those");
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

template <class M>
struct MemberOf;

template <class S, class T>
struct MemberOf<T S::*> {
    using Owner = S;
    using Type  = T;
};

template<auto M>
struct MemberTag {};

template<auto M, auto... Ms>
constexpr unsigned index_in(MemberList<Ms...>) {
    static_assert((std::is_same_v<MemberTag<M>, MemberTag<Ms>> + ...) == 1, "the struct's list has the member once");
    unsigned index = 0;
    (void)((std::is_same_v<MemberTag<M>, MemberTag<Ms>> || (++index, false)) || ...);
    return index;
}

// The place of member `M` in its struct's mirror, for a GEP or a constant's operand.
template<auto M>
inline constexpr unsigned field_index = index_in<M>(Members<typename MemberOf<decltype(M)>::Owner>{});

// An initializer that converts to any scalar or pointer, but not to an array or a struct, so
// aggregate initialization with it brace-elides those member by member.
struct AnyInit {
    template<class T>
        requires(!std::is_class_v<T>)
    constexpr operator T()
      const noexcept; // NOLINT(google-explicit-constructor): never defined, only used in unevaluated contexts
};

template <class S, size_t... I>
constexpr bool initializable_with(std::index_sequence<I...>) {
    return requires { S{ (static_cast<void>(I), AnyInit{})... }; };
}

// The most initializers aggregate initialization of `S` accepts: its scalar members, those of an
// array or struct member included.
template <class S, size_t Lo = 0, size_t Hi = 1024>
constexpr size_t flat_member_count() {
    if constexpr (Lo == Hi) {
        return Lo;
    } else {
        constexpr size_t mid = (Lo + Hi + 1) / 2;
        if constexpr (initializable_with<S>(std::make_index_sequence<mid>{})) {
            return flat_member_count<S, mid, Hi>();
        } else {
            return flat_member_count<S, Lo, mid - 1>();
        }
    }
}

template <class T>
constexpr size_t flat_count() {
    if constexpr (std::is_bounded_array_v<T>) {
        return std::extent_v<T> * flat_count<std::remove_extent_t<T>>();
    } else if constexpr (std::is_class_v<T>) {
        return flat_member_count<T>();
    } else {
        return 1;
    }
}

template<auto... Ms>
std::array<llvm::Type*, sizeof...(Ms)> field_types(llvm::LLVMContext& ctx, MemberList<Ms...>) {
    return { storage_type<typename MemberOf<decltype(Ms)>::Type>(ctx)... };
}

template<class S>
llvm::StructType* literal_struct(llvm::LLVMContext& ctx) {
    return llvm::StructType::get(ctx, field_types(ctx, Members<S>{}));
}

template<class S, auto... Ms>
void check_mirror(const llvm::DataLayout& dl, llvm::StructType* st, MemberList<Ms...>) {
    static_assert(std::is_standard_layout_v<S> && std::is_trivially_default_constructible_v<S> &&
                    std::is_aggregate_v<S>,
                  "a mirrored struct is a plain C struct");
    static_assert((std::is_same_v<typename MemberOf<decltype(Ms)>::Owner, S> && ...),
                  "every member listed belongs to the struct mirrored");
    static_assert((flat_count<typename MemberOf<decltype(Ms)>::Type>() + ...) == flat_member_count<S>(),
                  "the members listed are not all of the struct's members");

    const S                                                    probe{};
    const auto*                                                base = reinterpret_cast<const char*>(&probe);
    [[maybe_unused]] const std::array<uint64_t, sizeof...(Ms)> offsets{ static_cast<uint64_t>(
      reinterpret_cast<const char*>(&(probe.*Ms)) - base)... };
    [[maybe_unused]] const llvm::StructLayout* layout = dl.getStructLayout(st);
    assert(layout->getSizeInBytes() == sizeof(S) && "the mirror's size differs from the C struct's");
    for (size_t k = 0; k < offsets.size(); ++k) {
        assert(layout->getElementOffset(static_cast<unsigned>(k)) == offsets[k] &&
               "a mirror member's offset differs from the C struct's (members out of order?)");
    }
    const auto check_nested = [&]<class T>(std::type_identity<T>) {
        if constexpr (std::is_class_v<T>) {
            check_mirror<T>(dl, literal_struct<T>(st->getContext()), Members<T>{});
        }
    };
    (check_nested(std::type_identity<typename MemberOf<decltype(Ms)>::Type>{}), ...);
}

// The LLVM struct `name` mirroring C struct `S`. The list of its members is checked at compile
// time, and the layout on `dl` against the host compiler's layout of `S` when the mirror is built.
template<class S>
llvm::StructType* mirror(llvm::LLVMContext& ctx, const llvm::DataLayout& dl, llvm::StringRef name) {
    llvm::StructType* st = llvm::StructType::create(ctx, field_types(ctx, Members<S>{}), name);
    check_mirror<S>(dl, st, Members<S>{});
    return st;
}

// Same checks as `mirror`, returning an unnamed literal struct type.
template<class S>
llvm::StructType* mirror_literal(llvm::LLVMContext& ctx, const llvm::DataLayout& dl) {
    llvm::StructType* st = literal_struct<S>(ctx);
    check_mirror<S>(dl, st, Members<S>{});
    return st;
}

} // namespace clotho::ir::backend::rt_types
