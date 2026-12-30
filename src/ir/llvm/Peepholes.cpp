#include "ir/llvm/BodyEmitter.h"
#include "ir/llvm/Peepholes.h"

#include <algorithm>

#include <llvm/ADT/APInt.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Intrinsics.h>

namespace clotho::ir::backend::peepholes {

namespace {

llvm::Value* zext_or_trunc(LlvmBuilder& b, llvm::Value* v, uint32_t to) {
    const auto from = llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth();
    if (from == to) {
        return v;
    }
    llvm::Type* ty = b.getIntNTy(to);
    return from > to ? b.CreateTrunc(v, ty) : b.CreateZExt(v, ty);
}

// The bits of a `width`-bit word whose position modulo `period` is in [first, first + count).
llvm::APInt periodic_mask(uint32_t width, uint32_t period, uint32_t first, uint32_t count) {
    assert(first + count <= period && width % period == 0);
    return llvm::APInt::getSplat(width, llvm::APInt::getBitsSet(period, first, first + count));
}

llvm::Value* and_mask(LlvmBuilder& b, llvm::Value* v, const llvm::APInt& mask) {
    return b.CreateAnd(v, llvm::ConstantInt::get(b.getContext(), mask));
}

// Swaps each run of `run` bits of `v` with its neighbour above or below, pairing them from bit 0.
llvm::Value* swap_runs(LlvmBuilder& b, llvm::Value* v, uint32_t width, uint32_t run) {
    const llvm::APInt low  = periodic_mask(width, 2 * run, 0, run);
    llvm::Value*      down = and_mask(b, b.CreateLShr(v, run), low);
    return b.CreateOr(down, b.CreateShl(and_mask(b, v, low), run));
}

// Reverses the order of the blocks of 2, 3 or 4 bits of `v`, which is made of whole blocks, by
// reversing all of its bits or bytes and then putting the parts of each block back in order.
llvm::Value* reverse_narrow_blocks(LlvmBuilder& b, llvm::Value* v, uint32_t width, uint32_t slice) {
    assert(slice >= 2 && slice <= 4 && width % slice == 0);
    if (slice == 4 && width % 8 == 0) {
        // Byte reversal moves the blocks in pairs, and costs less than bit reversal.
        return swap_runs(b, byte_reverse(b, v, width), width, 4);
    }
    llvm::Value* x = b.CreateUnaryIntrinsic(llvm::Intrinsic::bitreverse, v);
    if (slice == 3) {
        // The end bits of each block trade places and the middle one stays.
        llvm::Value* up     = and_mask(b, b.CreateShl(x, 2), periodic_mask(width, 3, 2, 1));
        llvm::Value* down   = and_mask(b, b.CreateLShr(x, 2), periodic_mask(width, 3, 0, 1));
        llvm::Value* middle = and_mask(b, x, periodic_mask(width, 3, 1, 1));
        return b.CreateOr(b.CreateOr(up, down), middle);
    }
    for (uint32_t run = 1; run < slice; run *= 2) {
        x = swap_runs(b, x, width, run);
    }
    return x;
}

// Reverses the order of the `slice`-bit blocks of `v`, which is made of whole blocks.
llvm::Value* reverse_whole_blocks(LlvmBuilder& b, llvm::Value* v, uint32_t width, uint32_t slice) {
    assert(width % slice == 0);
    if (slice == width) {
        return v; // A single block.
    }
    if (slice == 1) {
        return b.CreateUnaryIntrinsic(llvm::Intrinsic::bitreverse, v);
    }
    if (slice == 8) {
        return byte_reverse(b, v, width);
    }
    // Blocks of whole bytes are the elements of a vector, whose order one shuffle reverses.
    if (slice % 8 == 0 && width / slice >= 16) {
        const uint32_t   count = width / slice;
        llvm::Value*     split = b.CreateBitCast(v, llvm::FixedVectorType::get(b.getIntNTy(slice), count));
        std::vector<int> order(count);
        for (uint32_t k = 0; k < count; ++k) {
            order[k] = static_cast<int>(count - 1 - k);
        }
        return b.CreateBitCast(b.CreateShuffleVector(split, order), v->getType());
    }
    // A term of the loop below costs `width`, so many narrow blocks take O(width^2) in all. Blocks
    // of up to 4 bits measured faster bit-reversed and put back in order than moved one by one, and
    // wider ones did not. The limit of 16 blocks is approximate: some widths below 100 bits run a
    // few ns faster on either side.
    if (slice <= 4 && width / slice >= 16) {
        return reverse_narrow_blocks(b, v, width, slice);
    }
    llvm::Value* acc = nullptr;
    for (uint32_t lo = 0; lo < width; lo += slice) {
        const uint32_t to    = width - slice - lo;
        llvm::Value*   moved = v;
        if (to > lo) {
            moved = b.CreateShl(v, to - lo);
        } else if (to < lo) {
            moved = b.CreateLShr(v, lo - to);
        }
        llvm::Value* term =
          b.CreateAnd(moved, llvm::ConstantInt::get(b.getContext(), llvm::APInt::getBitsSet(width, to, to + slice)));
        acc = acc != nullptr ? b.CreateOr(acc, term) : term;
    }
    return acc;
}

} // namespace

llvm::Value* byte_reverse(LlvmBuilder& b, llvm::Value* v, uint32_t width) {
    assert(width % 8 == 0 && llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth() == width);
    const uint32_t padded  = (width + 15) / 16 * 16;
    llvm::Value*   swapped = b.CreateUnaryIntrinsic(llvm::Intrinsic::bswap, zext_or_trunc(b, v, padded));
    return padded == width ? swapped : zext_or_trunc(b, b.CreateLShr(swapped, padded - width), width);
}

llvm::Value* reverse_blocks(LlvmBuilder& b, llvm::Value* v, uint32_t width, uint32_t slice) {
    assert(slice > 0 && llvm::cast<llvm::IntegerType>(v->getType())->getBitWidth() == width);
    if (slice >= width) {
        return v; // A single block.
    }
    // Blocks are cut from the least significant bit, so a short one is at the top and moves to the
    // bottom (LRM 11.4.14.2).
    const uint32_t rest = width % slice;
    if (rest == 0) {
        return reverse_whole_blocks(b, v, width, slice);
    }
    const uint32_t whole    = width - rest;
    llvm::Value*   reversed = reverse_whole_blocks(b, zext_or_trunc(b, v, whole), whole, slice);
    return b.CreateOr(b.CreateShl(zext_or_trunc(b, reversed, width), rest), b.CreateLShr(v, whole));
}

llvm::Value* replicate(LlvmBuilder& b, llvm::Value* v, uint32_t pw, uint32_t count) {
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
// directly into the target (alias-safe). Essential for linear string appends:
// makes dst == src so rt_string_concat appends in place with amortized growth
// (str_append: 896 ms O(n^2) -> 1.2 ms O(n)). Skip waited-on strings because the
// before-value is needed to detect changes.
bool BodyEmitter::forwarded_string_store(Index j) {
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
            const SignalSlot& s   = design_.slot_of(sig);
            return s.is_string && !s.is_array && !design_.signal_has_waiters(sig);
        }
        case Inst::Tag::Local: {
            const uint32_t idx = ir_->payload(p.binary.l).local.index;
            if (idx >= frame_slots_.size() || !frame_slots_[idx].is_string) {
                return false;
            }
            // A `ref` formal's actual may be one (the call passes the thunk that wakes it
            // or touches its dump, in a design where some ref actual has waiters or is dumped).
            return !(frame_slots_[idx].is_ref && design_.design_ref_wake_);
        }
        default:
            return false;
    }
}

} // namespace clotho::ir::backend
