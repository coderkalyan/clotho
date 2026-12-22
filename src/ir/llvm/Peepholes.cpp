#include "ir/llvm/Backend.h"
#include "ir/llvm/Peepholes.h"

#include <algorithm>

#include <llvm/IR/Constants.h>
#include <llvm/IR/Intrinsics.h>

namespace clotho::ir::backend::peepholes {

namespace {

llvm::Value* zext_or_trunc(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t to) {
    const auto from = llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth();
    if (from == to) {
        return v;
    }
    llvm::Type* ty = b.getIntNTy(to);
    return from > to ? b.CreateTrunc(v, ty) : b.CreateZExt(v, ty);
}

} // namespace

bool is_const_zero(const llvm::Value* v) {
    const auto* c = llvm::dyn_cast<llvm::ConstantInt>(v);
    return c != nullptr && c->isZero();
}

ConstZeroBranch classify_zero_branch(const llvm::Value* v) {
    const auto* c = llvm::dyn_cast<llvm::ConstantInt>(v);
    if (c == nullptr) {
        return ConstZeroBranch::Dynamic;
    }
    return c->isZero() ? ConstZeroBranch::Zero : ConstZeroBranch::NonZero;
}

llvm::Value* align_shl_const(llvm::IRBuilder<>& b, llvm::Value* v, const llvm::Value* s, uint32_t width) {
    const auto* c = llvm::dyn_cast<llvm::ConstantInt>(s);
    if (c == nullptr) {
        return nullptr;
    }
    const int64_t k = c->getSExtValue();
    if (k <= -int64_t{ width } || k >= int64_t{ width }) {
        return llvm::ConstantInt::get(b.getIntNTy(width), 0);
    }
    return k == 0 ? v : k > 0 ? b.CreateShl(v, k) : b.CreateLShr(v, -k);
}

bool guard_is_const_zero(const llvm::Value* ok) {
    return is_const_zero(ok);
}

bool check_is_statically_false(const llvm::Value* bad) {
    return is_const_zero(bad);
}

ConstZeroBranch classify_assoc_key_unknown(const llvm::Value* ux) {
    return classify_zero_branch(ux);
}

bool agg_key_is_statically_valid(const llvm::Value* valid) {
    return valid != nullptr && llvm::isa<llvm::Constant>(valid);
}

llvm::Value* mul_by_stride(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t stride) {
    return stride == 1 ? v : b.CreateMul(v, b.getInt32(stride));
}

llvm::Value* add_const_offset(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t off) {
    if (off == 0) {
        return v;
    }
    llvm::Value* c = b.getInt32(off);
    return v != nullptr ? b.CreateAdd(v, c) : c;
}

llvm::Value* scale_time_ticks(llvm::IRBuilder<>& b, llvm::Value* now, uint64_t scale) {
    if (scale <= 1) {
        return now;
    }
    return b.CreateUDiv(b.CreateAdd(now, b.getInt64(scale / 2)), b.getInt64(scale));
}

llvm::Value* lshr_const(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t width, uint32_t shift) {
    if (shift == 0) {
        return v;
    }
    return b.CreateLShr(v, llvm::ConstantInt::get(b.getIntNTy(width), shift));
}

llvm::Value* nonzero_i1(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t width) {
    return width == 1 ? v : b.CreateICmpNE(v, llvm::ConstantInt::get(b.getIntNTy(width), 0));
}

llvm::Value* gep_i8_off32(llvm::IRBuilder<>& b, llvm::Value* base, uint32_t off, const char* name) {
    if (off == 0) {
        return base;
    }
    return b.CreateConstInBoundsGEP1_32(b.getInt8Ty(), base, off, name);
}

llvm::Value* gep_i8_off64(llvm::IRBuilder<>& b, llvm::Value* base, uint64_t off) {
    return off == 0 ? base : b.CreateConstInBoundsGEP1_64(b.getInt8Ty(), base, off);
}

llvm::Value* bit_words_gep(llvm::IRBuilder<>& b, llvm::Value* ptr, uint32_t word_idx) {
    return word_idx == 0 ? ptr : b.CreateConstInBoundsGEP1_64(b.getInt64Ty(), ptr, word_idx);
}

bool store_bits_is_full(uint32_t shift, uint32_t n, uint32_t width) {
    return shift == 0 && n == width;
}

llvm::Value* window_place_bits(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t len, uint32_t pad, uint32_t n) {
    return len == n ? v : b.CreateShl(zext_or_trunc(b, v, n), pad);
}

llvm::Value* window_extract_bits(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t pad) {
    return pad == 0 ? v : b.CreateLShr(v, pad);
}

bool block_commit_is_whole(bool dynamic, const llvm::APInt& mask) {
    return !dynamic && mask.isAllOnes();
}

bool array_init_needs_z_store(const llvm::APInt& zbits) {
    return !zbits.isAllOnes();
}

llvm::Value* bnot_swap_4s(llvm::IRBuilder<>& b, llvm::Value* mm, uint32_t width) {
    auto*        wide   = b.getIntNTy(2 * width);
    llvm::Value* notted = b.CreateNot(mm);
    llvm::Value* amount = llvm::ConstantInt::get(wide, width);
    return b.CreateIntrinsic(llvm::Intrinsic::fshl, { wide }, { notted, notted, amount });
}

llvm::Value* byte_reverse(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t width) {
    assert(width % 8 == 0 && llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth() == width);
    const uint32_t padded  = (width + 15) / 16 * 16;
    llvm::Value*   swapped = b.CreateUnaryIntrinsic(llvm::Intrinsic::bswap, zext_or_trunc(b, v, padded));
    return padded == width ? swapped : zext_or_trunc(b, b.CreateLShr(swapped, padded - width), width);
}

llvm::Value* reverse_blocks(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t width, uint32_t slice) {
    assert(slice > 0 && llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth() == width);
    if (slice >= width) {
        return v; // A single block.
    }
    if (slice == 1) {
        return b.CreateUnaryIntrinsic(llvm::Intrinsic::bitreverse, v);
    }
    if (slice == 8 && width % 8 == 0) {
        return byte_reverse(b, v, width);
    }
    llvm::Value* acc    = nullptr;
    uint32_t     offset = width;
    for (uint32_t lo = 0; lo < width; lo += slice) {
        const uint32_t bw = std::min(slice, width - lo);
        offset -= bw;
        llvm::Value* moved = v;
        if (offset > lo) {
            moved = b.CreateShl(v, offset - lo);
        } else if (offset < lo) {
            moved = b.CreateLShr(v, lo - offset);
        }
        llvm::Value* term =
          b.CreateAnd(moved, llvm::ConstantInt::get(b.getContext(), llvm::APInt::getBitsSet(width, offset, offset + bw)));
        acc = acc != nullptr ? b.CreateOr(acc, term) : term;
    }
    assert(offset == 0);
    return acc;
}

llvm::Value* replicate(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t pw, uint32_t count) {
    assert(count > 0 && llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth() == pw);
    const uint32_t w = pw * count;
    if (count == 1) {
        return v;
    }
    if (pw == 1) {
        return b.CreateSExt(v, b.getIntNTy(w));
    }
    if (pw <= 64) {
        llvm::APInt copies(w, 0);
        for (uint32_t c = 0; c < count; ++c) {
            copies.setBit(c * pw);
        }
        return b.CreateMul(zext_or_trunc(b, v, w), llvm::ConstantInt::get(b.getContext(), copies));
    }
    llvm::Value* r = zext_or_trunc(b, v, w);
    for (uint32_t have = 1; have < count; have *= 2) {
        r = b.CreateOr(r, b.CreateShl(r, have * pw));
    }
    return r;
}

} // namespace clotho::ir::backend::peepholes

namespace clotho::ir::backend {

// Emission-time IR-triple peephole: match `[Concat, lvalue leaf, Store]` to build
// directly into the target (alias-safe). Skip waited-on strings because the
// before-value is needed to detect changes.
bool Backend::forwarded_string_store(Index j) {
    if (ir_->tag(j) != Inst::Tag::Store) {
        return false;
    }
    const Inst::Payload& p  = ir_->payload(j);
    const auto           ji = static_cast<uint32_t>(j);
    if (static_cast<uint32_t>(p.binary.r) + 2 != ji || static_cast<uint32_t>(p.binary.l) + 1 != ji) {
        return false;
    }
    if (ir_->tag(p.binary.r) != Inst::Tag::Concat || !type_of(p.binary.r).is_string) {
        return false;
    }
    switch (ir_->tag(p.binary.l)) {
        case Inst::Tag::Signal: {
            const Signal      sig = ir_->payload(p.binary.l).signal;
            const SignalSlot& s   = slot_of(sig);
            return s.is_string && !s.is_array && !signal_has_waiters(sig);
        }
        case Inst::Tag::Local: {
            const uint32_t idx = ir_->payload(p.binary.l).local.index;
            if (idx >= frame_slots_.size() || !frame_slots_[idx].is_string) {
                return false;
            }
            // A `ref` formal's actual may be one (the call passes the thunk that wakes it
            // or touches its dump, in a design where some ref actual has waiters or is dumped).
            return !(frame_slots_[idx].is_ref && design_ref_wake_);
        }
        default:
            return false;
    }
}

} // namespace clotho::ir::backend
