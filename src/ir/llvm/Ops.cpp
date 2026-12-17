// Operators: 4-state arithmetic, logic, compare, select and concat, real math and net resolution.

#include "ir/llvm/Backend.h"

namespace clotho::ir::backend {

// (old & ~mask) | ((ins << off) & mask)
llvm::Value* Backend::merge_bits(llvm::Value* old,
                                 llvm::Value* ins,
                                 llvm::Value* off,
                                 llvm::Value* mask,
                                 llvm::Value* nmask) {
    llvm::Value* shifted = b_.CreateAnd(b_.CreateShl(ins, off), mask);
    return b_.CreateOr(b_.CreateAnd(old, nmask), shifted);
}

// Low `n` bits set: (1 << n) - 1 for n in [0, W]; poison-free (n >= W -> all
// ones). `n` is an i32.
llvm::Value* Backend::low_ones(uint32_t W, llvm::Value* n) {
    llvm::Value* ge   = b_.CreateICmpUGE(n, b_.getInt32(W));
    llvm::Value* safe = cast(b_.CreateSelect(ge, b_.getInt32(0), n), W, false);
    llvm::Value* one  = llvm::ConstantInt::get(int_ty(W), 1);
    llvm::Value* m    = b_.CreateSub(b_.CreateShl(one, safe), one);
    return b_.CreateSelect(ge, ones(W), m);
}

// W-bit mask with bits [lo, hi) set (lo <= hi, both i32 in [0, W]).
llvm::Value* Backend::range_bits(uint32_t W, llvm::Value* lo, llvm::Value* hi) {
    return b_.CreateAnd(low_ones(W, hi), b_.CreateNot(low_ones(W, lo)));
}

// `v` shifted by the signed `s`: left when s >= 0, right by |s| when
// s < 0. Poison-free and saturating — |s| >= W yields 0 (every bit leaves the
// W-bit word), the correct behavior when aligning an out-of-range selection.
// A constant `s` is one shift, or nothing left of `v`.
llvm::Value* Backend::align_shl(llvm::Value* v, llvm::Value* s, uint32_t W) {
    if (const auto* c = llvm::dyn_cast<llvm::ConstantInt>(s)) {
        const int64_t k = c->getSExtValue();
        if (k <= -int64_t{ W } || k >= int64_t{ W }) {
            return zero(W);
        }
        return k == 0 ? v : k > 0 ? b_.CreateShl(v, k) : b_.CreateLShr(v, -k);
    }
    auto*        st   = s->getType();
    llvm::Value* neg  = b_.CreateICmpSLT(s, llvm::ConstantInt::get(st, 0));
    llvm::Value* amt  = b_.CreateSelect(neg, b_.CreateNeg(s), s);
    llvm::Value* ovf  = b_.CreateICmpUGE(amt, llvm::ConstantInt::get(st, W));
    llvm::Value* samt = cast(b_.CreateSelect(ovf, llvm::ConstantInt::get(st, 0), amt), W, false);
    llvm::Value* pick = b_.CreateSelect(neg, b_.CreateLShr(v, samt), b_.CreateShl(v, samt));
    return b_.CreateSelect(ovf, zero(W), pick);
}

// Signed min / max on i64 (for clamping a select's range to its container).
llvm::Value* Backend::smin(llvm::Value* a, llvm::Value* b) {
    return b_.CreateSelect(b_.CreateICmpSLT(a, b), a, b);
}

llvm::Value* Backend::smax(llvm::Value* a, llvm::Value* b) {
    return b_.CreateSelect(b_.CreateICmpSGT(a, b), a, b);
}

// Set `lv.range_mask` for a select with a run-time index, per LRM 11.5.1. The
// select covers storage bits [lv.bit_off, lv.bit_off + selw); the in-range
// bits are that range clamped to the container [cbase, cbase + cwidth) (the
// whole slot for a direct select, the inner select's span for a nested one).
// An x/z index (`idx_unknown`) makes every bit out of range.
//
// A nested select (`a[i][j]`) is invalid when any level is, and `lv` still
// holds the enclosing select's state. An enclosing select is always one whole
// element (slang rejects a select after a range select), so an x/z or
// out-of-range `i` leaves nothing of its window in range, and `lv.nest_valid`
// says so in one bit. Without it `j` alone decided, and `a[i][j]` read and
// wrote a bit for an `i` that is x.
//
// Returns the verdict --sanitize=bounds reports on. It is read off the
// UNCLAMPED offsets rather than by counting mask bits, so it is three
// compares and cannot disagree with the mask the access then uses.
Backend::SelectVerdict Backend::set_select_bounds(LValueInfo&  lv,
                                                  llvm::Value* cbase,
                                                  uint32_t     cwidth,
                                                  uint32_t     selw,
                                                  llvm::Value* idx_unknown) {
    const uint32_t sw    = lv.store_width;
    auto*          i64t  = int_ty(64);
    llvm::Value*   base  = b_.CreateSExt(cbase, i64t);
    llvm::Value*   end   = b_.CreateAdd(base, llvm::ConstantInt::get(i64t, cwidth));
    llvm::Value*   off   = b_.CreateSExt(lv.bit_off, i64t);
    llvm::Value*   top   = b_.CreateAdd(off, llvm::ConstantInt::get(i64t, selw));

    SelectVerdict v;
    v.fully = b_.CreateAnd(b_.CreateAnd(b_.CreateICmpSGE(off, base), b_.CreateICmpSLE(top, end)),
                           b_.CreateNot(idx_unknown));
    // Whether the access is invalid outright: this level's index is x/z, or an
    // enclosing level is invalid. A null `nest_valid` is a direct select, which
    // adds no IR here; `v.fully` already is its validity.
    llvm::Value* bad = idx_unknown;
    if (lv.nest_valid != nullptr) {
        bad           = b_.CreateOr(bad, b_.CreateNot(lv.nest_valid));
        lv.nest_valid = b_.CreateAnd(lv.nest_valid, v.fully);
    } else {
        lv.nest_valid = v.fully;
    }
    // Storage too wide to shift inline: hand the container to the runtime helper
    // (which clamps per word) instead of building an sw-bit mask, whose own
    // construction is the O(sw^2) legalization this path exists to avoid.
    if (wide_dyn_storage(sw)) {
        lv.wide_dyn    = true;
        lv.sel_base    = base;
        lv.sel_cwidth  = cwidth;
        lv.sel_unknown = bad;
        // Some bit landed inside: compares only, no mask to count.
        v.partial = selw == 1 ? nullptr
                              : b_.CreateAnd(b_.CreateNot(v.fully),
                                             b_.CreateAnd(b_.CreateAnd(b_.CreateICmpSLT(off, end),
                                                                       b_.CreateICmpSGT(top, base)),
                                                          b_.CreateNot(bad)));
        return v;
    }
    // The mask is not built here but at the access that needs it (window_mask), so
    // that one that finds the select in range does without it. Its fast path needs
    // the select inside the vector as well as its container, which a container that
    // hangs over the vector, or lies in one that does, is not.
    const auto* cb      = llvm::dyn_cast<llvm::ConstantInt>(cbase);
    const bool  inside  = cb != nullptr ? cb->getSExtValue() >= 0 && cb->getSExtValue() + cwidth <= sw : lv.dyn_fast;
    lv.dyn_fast         = inside && (cb != nullptr || lv.dyn_sel);
    lv.dyn_sel          = true;
    lv.range_mask       = nullptr;
    lv.range_mask_outer = false;
    lv.sel_off          = lv.bit_off;
    lv.sel_width        = selw;
    lv.sel_base         = base;
    lv.sel_cwidth       = cwidth;
    lv.sel_unknown      = bad;
    // Only a bounds report wants the partial verdict, and it is the one thing that
    // reads the mask here.
    if (selw != 1 && sanitizer_on(config_.sanitizers, Sanitizer::Bounds)) {
        v.partial = b_.CreateAnd(b_.CreateNot(v.fully), b_.CreateICmpNE(window_mask(lv, sw), zero(sw)));
    }
    return v;
}

// Settle a select whose index and place are compile-time constants (`v[3]`,
// `v[7:4]`, `a[2][5]`), which needs none of the run-time check set_select_bounds
// builds: the bits of the container [cbase, cbase + cwidth) and of the vector
// [0, sw) that the select covers are known now (LRM 11.5.1).
//
//   - All of them are in range: the plain form, with no range mask.
//   - None is, or the index has an x/z bit: the place is never valid, so a read
//     gives the default and a write does nothing, and no code is emitted for either
//     (Guarded).
//   - Some are: a constant mask of those, which a load and a store apply as they do
//     a dynamic select's.
//
// Returns the verdict --sanitize=bounds reports on. A select with a run-time index,
// or inside one, is not settled here: nothing is touched and nullopt returned.
std::optional<Backend::SelectVerdict> Backend::resolve_constant_select(Guarded&     lv,
                                                                       llvm::Value* cbase,
                                                                       uint32_t     cwidth,
                                                                       llvm::Value* idx_unknown) {
    const auto* off     = llvm::dyn_cast<llvm::ConstantInt>(lv.bit_off);
    const auto* base    = llvm::dyn_cast<llvm::ConstantInt>(cbase);
    const auto* unknown = llvm::dyn_cast<llvm::ConstantInt>(idx_unknown);
    if (off == nullptr || base == nullptr || unknown == nullptr || lv.nest_valid != nullptr || lv.wide_dyn) {
        return std::nullopt;
    }
    const int64_t sw    = lv.store_width;
    const int64_t first = off->getSExtValue();
    const int64_t end   = first + lv.width;
    const int64_t c0    = base->getSExtValue();
    const int64_t lo    = std::max({ first, c0, int64_t{ 0 } });
    const int64_t hi    = std::min({ end, c0 + cwidth, sw });
    const bool    known = !unknown->isOne();
    const bool    fully = known && first >= c0 && end <= c0 + cwidth;

    SelectVerdict v;
    v.fully   = b_.getInt1(fully);
    v.partial = lv.width == 1 ? nullptr : b_.getInt1(known && !fully && lo < hi);

    lv.range_mask       = nullptr;
    lv.range_mask_outer = false;
    if (!known || hi <= lo) {
        lv.require(b_, b_.getFalse());
    } else if (lo != first || hi != end) {
        lv.range_mask = llvm::ConstantInt::get(
          ctx_,
          llvm::APInt::getBitsSet(static_cast<unsigned>(sw), static_cast<unsigned>(lo), static_cast<unsigned>(hi)));
    }
    return v;
}

// A bit / part-select index operand as the i64 that is added to a bit offset. The
// frontend has extended it by its own signedness, and an offset is a signed number, so
// an operand of up to 64 bits is that number. A wider one (the frontend builds one
// when a 64-bit offset could not hold its arithmetic) is checked: a value beyond
// +-2^40 is out of range in any container, and is narrowed to that bound rather than
// to its low bits, which would put a huge index back inside a vector.
llvm::Value* Backend::select_index(Plane idx, ValueType t) {
    llvm::Value* m = must_of(idx, t.four_state);
    if (t.width <= 64) {
        return cast(m, 64, true);
    }
    auto*        ty = m->getType();
    llvm::Value* hi = llvm::ConstantInt::get(ty, uint64_t{ 1 } << 40);
    llvm::Value* lo = llvm::ConstantInt::getSigned(ty, -(int64_t{ 1 } << 40));
    return cast(smax(smin(m, hi), lo), 64, false);
}

// The 0-based position of a fixed-size unpacked array element and whether the
// index is inside the declared range (LRM 7.4.5). The index is normalized in a
// type wide enough that neither its extension nor the subtraction of a bound can
// wrap, so an index of 2**32 + 1 or a signed -1 is out of range instead of
// aliasing a low element; LLVM narrows it again for the usual `int` index.
Backend::ElemPos Backend::fixed_elem_pos(Plane idx, ValueType t, uint32_t left, uint32_t right) {
    const bool     ascending = left <= right;
    const uint32_t count     = (ascending ? right - left : left - right) + 1;
    const uint32_t ew        = std::max(64u, t.width + 2);
    llvm::Value*   v         = cast(must_of(idx, t.four_state), ew, true);
    llvm::Value*   bound     = llvm::ConstantInt::getSigned(int_ty(ew), static_cast<int32_t>(left));
    llvm::Value*   norm      = ascending ? b_.CreateSub(v, bound) : b_.CreateSub(bound, v);
    // An unsigned compare also rejects a normalized index that went negative.
    return { cast(norm, 32, false), b_.CreateICmpULT(norm, llvm::ConstantInt::get(int_ty(ew), count)) };
}

// `idx < len` for a dynamic array or queue (LRM 7.4.5), the index compared at its
// own width and signedness. A negative index is a huge unsigned one, so a single
// compare covers both ends.
Backend::ElemBelow Backend::elem_index_below(Plane idx, ValueType t, llvm::Value* len) {
    llvm::Value* m = must_of(idx, t.four_state);
    if (t.width <= 64) {
        llvm::Value* idx64 = cast(m, 64, true);
        return { idx64, b_.CreateICmpULT(idx64, len) };
    }
    // Wider than the length: compare there, so the dropped high bits count.
    return { cast(m, 64, false), b_.CreateICmpULT(m, cast(len, t.width, false)) };
}

// Whether a runtime-offset select into `sw`-bit storage takes the runtime
// word-indexed path rather than shifting the whole value inline.
//
// The inline form asks LLVM for a variable shift on an i(2*sw) SSA value, which
// legalizes into O(sw/64) selects per word, so its cost grows with the vector: user
// instructions per iteration of a loop that makes one bit-select access whose index
// is in range (`perf stat -e instructions:u`, loop of N and 2N iterations; the loop
// itself is 19), inline against helper:
//
//                   128      256      384      512      1024
//   2-state read    35/35    54/53    67/119   66/120   96/119
//   2-state write   56/56    95/95    147/117  191/118  416/117
//   4-state read    56/57    79/77    95/139   102/140  184/141
//   4-state write   69/68   118/120   220/138  277/139  657/138
//
// The helper is flat (the 128 and 256 columns repeat it). A write crosses it between
// 256 and 384 bits, a read only at 1 Kbit, since a select whose index is in range
// takes the plain path (kernel.md) and pays no mask. The threshold stays at 256: the
// inline form's compile time is the other cost, 0.2 s per dynamic select at 4 Kbit,
// 21 s at 12 Kbit and over half an hour at 64 Kbit (ivtest pr722), and a helper select
// cannot yet take a nonblocking assignment with a delay or an event control
// (fill_intra_payload refuses it), which a vector of up to 256 bits can today. Above
// the threshold the cost is a call whose work is O(selw / 64) and independent of the
// vector's width. The selection's own width is unrestricted: its planes travel as
// ceil(selw/64)-word buffers, so `[i +: 128]` of a 64 Kbit vector costs what the same
// select of a 512-bit one does.
bool Backend::wide_dyn_storage(uint32_t sw) {
    return sw > wide_dyn_select_bits;
}

// Storage-width write mask for a partial store: the range-restricted mask for
// a bounds-checked dynamic select, or the naive shifted mask otherwise.
//
// A wide dynamic select never reaches here: both the blocking store and the NBA
// staging route to rt_wide_ins, which addresses words instead of needing a mask
// this wide -- building one is the O(width^2) legalization that path avoids.
llvm::Value* Backend::store_mask(const LValueInfo& lv, uint32_t sw) {
    if (lv.masked()) {
        llvm::Value* mask = window_mask(lv, sw);
        if (lv.range_mask_outer) {
            // A constant part-select inside a dynamic select's window writes
            // only its own in-range bits (LRM 11.5.1). place_val is poison-free,
            // which matters when the outer index is out of range.
            return b_.CreateAnd(mask, place_val(lv, ones(lv.width), sw));
        }
        return mask;
    }
    return b_.CreateShl(cast(ones(lv.width), sw, false), cast(lv.bit_off, sw, false));
}

// Align a select's iW value to its storage bit position (poison-free for a
// bounds-checked select, a plain left shift otherwise).
llvm::Value* Backend::place_val(const LValueInfo& lv, llvm::Value* v_iw, uint32_t sw) {
    llvm::Value* vW = cast(v_iw, sw, false);
    if (lv.masked()) {
        return align_shl(vW, lv.bit_off, sw);
    }
    return b_.CreateShl(vW, cast(lv.bit_off, sw, false));
}

// The storage-width mask of the bits a select can address: the constant one of a
// constant select that hangs over its place, or, for a dynamic one, built here from
// what set_select_bounds recorded. Building it where it is used is what lets a
// select that is in range never pay for it.
llvm::Value* Backend::window_mask(const LValueInfo& lv, uint32_t sw) {
    if (lv.range_mask != nullptr) {
        return lv.range_mask;
    }
    assert(lv.dyn_sel && "a mask is wanted of a select that has none");
    auto*        i64t = int_ty(64);
    llvm::Value* base = lv.sel_base;
    llvm::Value* end  = b_.CreateAdd(base, llvm::ConstantInt::get(i64t, lv.sel_cwidth));
    llvm::Value* off  = b_.CreateSExt(lv.sel_off, i64t);
    llvm::Value* top  = b_.CreateAdd(off, llvm::ConstantInt::get(i64t, lv.sel_width));
    // The container's base is any i64, so the bounds are clamped to the vector before
    // they are narrowed to the i32 range_bits takes.
    const auto clamp = [&](llvm::Value* x) {
        return b_.CreateTrunc(
          smax(smin(smax(smin(x, end), base), llvm::ConstantInt::get(i64t, sw)), llvm::ConstantInt::get(i64t, 0)),
          int_ty(32));
    };
    llvm::Value* mask = range_bits(sw, clamp(off), clamp(top));
    return b_.CreateSelect(lv.sel_unknown, zero(sw), mask);
}

// Merge one plane of a partial store: (old & ~mask) | (aligned ins & mask),
// with the alignment poison-free and the mask range-restricted for a
// bounds-checked dynamic select. `mask` is the shared store_mask(lv, sw).
llvm::Value* Backend::merge_sel(llvm::Value*      old,
                                llvm::Value*      ins_iw,
                                const LValueInfo& lv,
                                uint32_t          sw,
                                llvm::Value*      mask) {
    llvm::Value* placed = b_.CreateAnd(place_val(lv, ins_iw, sw), mask);
    return b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(mask)), placed);
}

// The window a constant select reads and writes, or nothing when it is not one or
// the slot is no wider than a word in each plane, where the whole slot already is the
// word. The in-range bits are the constant mask's, or all of them without one.
std::optional<Backend::StaticWindow> Backend::static_window(const LValueInfo& lv) {
    const auto*    off   = llvm::dyn_cast_or_null<llvm::ConstantInt>(lv.bit_off);
    const uint32_t field = lv.four_state ? 2 * lv.store_width : lv.store_width;
    if (off == nullptr || field <= 64 || lv.wide_dyn || lv.dyn_sel || lv.nest_valid != nullptr || lv.range_mask_outer ||
        lv.is_string || lv.is_handle) {
        return std::nullopt;
    }
    const int64_t first = off->getSExtValue();
    if (lv.range_mask == nullptr) {
        return StaticWindow{ static_cast<uint32_t>(first), 0, lv.width };
    }
    const auto* m = llvm::dyn_cast<llvm::ConstantInt>(lv.range_mask);
    if (m == nullptr) {
        return std::nullopt;
    }
    const llvm::APInt& bits = m->getValue();
    const uint32_t     lo   = bits.countr_zero();
    const uint32_t     hi   = bits.getBitWidth() - bits.countl_zero();
    return StaticWindow{ lo, static_cast<uint32_t>(lo - first), hi - lo };
}

// The 64-bit words [lo / 64, (lo + n - 1) / 64] of the plane, and where the run
// starts in them. A plane of at most a word is loaded whole: it is smaller than the
// word a window would address.
static llvm::Value* bit_words(llvm::IRBuilder<>& b,
                              llvm::Value*       ptr,
                              uint32_t           field_bits,
                              uint32_t           lo,
                              uint32_t           n,
                              llvm::Type*&       ty,
                              uint32_t&          shift) {
    if (field_bits <= 64) {
        ty    = b.getIntNTy(field_bits);
        shift = lo;
        return ptr;
    }
    const uint32_t w0 = lo / 64;
    const uint32_t w1 = (lo + n - 1) / 64;
    ty                = b.getIntNTy(64 * (w1 - w0 + 1));
    shift             = lo % 64;
    return w0 == 0 ? ptr : b.CreateConstInBoundsGEP1_64(b.getInt64Ty(), ptr, w0);
}

llvm::Value* Backend::load_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, uint32_t n) {
    llvm::Type*  ty;
    uint32_t     shift;
    llvm::Value* p = bit_words(b_, ptr, field_bits, lo, n, ty, shift);
    llvm::Value* v = b_.CreateAlignedLoad(ty, p, field_bits <= 64 ? llvm::MaybeAlign() : llvm::MaybeAlign(8));
    return cast(shift == 0 ? v : b_.CreateLShr(v, shift), n, false);
}

void Backend::store_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, llvm::Value* v) {
    const uint32_t n = bits_of(v);
    llvm::Type*    ty;
    uint32_t       shift;
    llvm::Value*   p     = bit_words(b_, ptr, field_bits, lo, n, ty, shift);
    const auto     width = ty->getIntegerBitWidth();
    const auto     align = field_bits <= 64 ? llvm::MaybeAlign() : llvm::MaybeAlign(8);
    if (shift == 0 && n == width) {
        b_.CreateAlignedStore(v, p, align);
        return;
    }
    llvm::Value* old  = b_.CreateAlignedLoad(ty, p, align);
    llvm::Value* mask = llvm::ConstantInt::get(ctx_, llvm::APInt::getBitsSet(width, shift, shift + n));
    llvm::Value* put  = b_.CreateShl(cast(v, width, false), shift);
    b_.CreateAlignedStore(b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(mask)), put), p, align);
}

void Backend::set_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, uint32_t n) {
    llvm::Type*  ty;
    uint32_t     shift;
    llvm::Value* p     = bit_words(b_, ptr, field_bits, lo, n, ty, shift);
    const auto   align = field_bits <= 64 ? llvm::MaybeAlign() : llvm::MaybeAlign(8);
    llvm::Value* mask =
      llvm::ConstantInt::get(ctx_, llvm::APInt::getBitsSet(ty->getIntegerBitWidth(), shift, shift + n));
    b_.CreateAlignedStore(b_.CreateOr(b_.CreateAlignedLoad(ty, p, align), mask), p, align);
}

// A constant select read through its window: each plane's in-range bits, placed at
// their position in the selection, with x (0 for a 2-state slot) below and above.
Plane Backend::load_window(const LValue& lv, const StaticWindow& w) {
    const uint32_t W     = lv.store_width;
    const uint32_t n     = lv.width;
    llvm::Value*   mm    = lv_mm_ptr(lv);
    const auto     place = [&](llvm::Value* v) { return w.len == n ? v : b_.CreateShl(cast(v, n, false), w.pad); };
    if (!lv.four_state) {
        return two_val(place(load_bits(mm, W, w.at, w.len)));
    }
    llvm::Value* must = place(load_bits(mm, 2 * W, w.at, w.len));
    llvm::Value* may  = place(load_bits(mm, 2 * W, W + w.at, w.len));
    if (w.len != n) {
        llvm::Value* inside = cast(ones(w.len), n, false);
        may                 = b_.CreateOr(may, b_.CreateNot(b_.CreateShl(inside, w.pad)));
    }
    llvm::Value* z = lv.has_z ? place(load_bits(lv_z_ptr(lv), W, w.at, w.len)) : zero(n);
    return packed(must, may, z);
}

void Backend::store_window(const LValueInfo& lv, const StaticWindow& w, llvm::Value* mm, llvm::Value* z, Plane rhs) {
    const uint32_t W    = lv.store_width;
    const auto     part = [&](llvm::Value* v) { return cast(w.pad == 0 ? v : b_.CreateLShr(v, w.pad), w.len, false); };
    if (!lv.four_state) {
        store_bits(mm, W, w.at, part(must_of(rhs, false)));
        return;
    }
    store_bits(mm, 2 * W, w.at, part(must_of(rhs, true)));
    store_bits(mm, 2 * W, W + w.at, part(may_of(rhs, true)));
    if (z != nullptr) {
        store_bits(z, W, w.at, part(rhs.z != nullptr ? rhs.z : zero(lv.width)));
    }
}

// Whether the lvalue is its whole storage and every bit of it is valid, so a
// load / store needs no select arithmetic. A bit-select of a one-bit vector has
// the whole storage's width and offset 0 whatever its index is, so the mask
// decides: a constant x index (`v1[PX]`) leaves it zero and the access is
// invalid (LRM 11.5.1), while a constant in-range index folds to all ones.
bool Backend::selects_whole(const LValueInfo& lv) {
    if (lv.width != lv.store_width || !is_zero_const(lv.bit_off)) {
        return false;
    }
    if (lv.wide_dyn) {
        return false;
    }
    if (lv.dyn_sel) {
        return false;
    }
    if (lv.range_mask == nullptr) {
        return true;
    }
    const auto* m = llvm::dyn_cast<llvm::ConstantInt>(lv.range_mask);
    return m != nullptr && m->isMinusOne();
}

bool Backend::is_zero_const(llvm::Value* v) {
    auto* c = llvm::dyn_cast<llvm::ConstantInt>(v);
    return c != nullptr && c->isZero();
}

// Multi-driver net resolution without drive strengths (LRM 6.6, Tables 6-2 to
// 6-4), over all of a net's drivers at once. One pass accumulates, per bit, a
// driven-0, a driven-1 and a driven-x mask (a driver that is z in a bit adds to
// none of them); the tag then resolves the three masks once. A 2-state slot
// (z-elided, must == may, z == 0) accumulates exactly like a 4-state one; the
// x / z encodings are must=0/may=1 with z=0 (x) or z=1 (z).
Plane Backend::lower_net_res(Index i) {
    const Inst::Tag tag     = ir_->tag(i);
    const auto      drivers = ir_->region(ir_->extra_data<ExtraSlice>(ir_->payload(i).extra));
    const uint32_t  w       = type_of(drivers[0]).width;

    llvm::Value* d0 = zero(w);
    llvm::Value* d1 = zero(w);
    llvm::Value* dx = zero(w);
    llvm::Value* dz = nullptr; // bits where every driver is z
    for (const Index drv : drivers) {
        const Plane  pl   = value_of(drv);
        const bool   four = type_of(drv).four_state;
        llvm::Value* must = must_of(pl, four);
        llvm::Value* may  = may_of(pl, four);
        llvm::Value* z    = z_of(pl, four);
        llvm::Value* on   = b_.CreateNot(z); // the driver actively drives the bit
        d1                = b_.CreateOr(d1, b_.CreateAnd(on, must));
        d0                = b_.CreateOr(d0, b_.CreateAnd(on, b_.CreateNot(may)));
        dx                = b_.CreateOr(dx, b_.CreateAnd(on, b_.CreateAnd(may, b_.CreateNot(must))));
        dz                = dz == nullptr ? z : b_.CreateAnd(dz, z);
    }

    llvm::Value* rmust = nullptr;
    llvm::Value* rmay  = nullptr;
    switch (tag) {
        case Inst::Tag::WireRes: {
            // Agreement keeps the value; a 0-vs-1 or any-x conflict is x.
            llvm::Value* conflict = b_.CreateOr(b_.CreateAnd(d1, d0), dx);
            rmust                 = b_.CreateAnd(d1, b_.CreateNot(conflict));
            // may = 1 for a resolved 1, x or z; only a resolved 0 has may 0.
            rmay = b_.CreateOr(rmust, b_.CreateOr(conflict, dz));
            break;
        }
        case Inst::Tag::WandRes:
            // Wired-AND: any 0 driver forces 0 (may = 0), else x on any x, else 1.
            rmust = b_.CreateAnd(d1, b_.CreateAnd(b_.CreateNot(d0), b_.CreateNot(dx)));
            rmay  = b_.CreateNot(d0);
            break;
        case Inst::Tag::WorRes:
            // Wired-OR: any 1 driver forces 1 (must = 1), else x on any x, else 0.
            rmust = d1;
            rmay  = b_.CreateOr(d1, b_.CreateOr(dx, dz));
            break;
        default:
            throw BackendError{ "lower_net_res: not a resolution tag" };
    }
    return packed(rmust, rmay, dz);
}

// Drive-strength multi-driver resolution (LRM 6.6.1, 28.11, 28.12). Strengths
// are compile-time constants, so the whole resolution is per-strength-level
// bitmask arithmetic on the driver planes — no per-bit strength storage.
//
// A driver of value 0 or 1 is a single strength (strength0 or strength1); a
// driver of value x is the range of both (LRM 28.12.2, 28.12.3: "a value x ...
// strength levels in both the strength1 and the strength0 parts"), so it can
// drive either value at its own strength; z drives nothing. Per bit the net is
//   0  when the strongest definite 0 is stronger than every strength a 1 can
//      have (a definite 1 or any x driver's strength1),
//   1  symmetrically,
//   z  when no driver drives (every strength highz, or every value z),
//   x  otherwise: the combined range holds both values.
// The tie, a 0 and a 1 (or an x's strength) at the same level, is x: LRM
// 28.12.2 makes equal strengths of opposite value x. 28.12.3 rule b read
// literally drops an ambiguous signal's levels "smaller than or equal to" an
// unambiguous one's, which would let a definite 1 at strong beat an x whose
// strength0 is strong; the rule speaks of combining the unambiguous signal "with
// a component" of the ambiguous one, and the component at strong0 meets it at
// equal strength and opposite value, so 28.12.2 applies. iverilog agrees, for
// every pair of drivers (value x/0/1/z, any legal strength pair).
//
// The pairwise rules of 28.12.3 are not associative, and the three-valued
// outcome here does not depend on driver order, so the N drivers resolve in one
// step. L / H (a range holding one value plus high-Z, as of a bufif with an
// unknown control) resolve to x, as LRM_NOTES note 37 says of gate outputs. At
// all-Strong and no x driver this reduces exactly to WireRes.
Plane Backend::lower_strength_res(Index i) {
    const Inst::Payload& p    = ir_->payload(i);
    const auto           info = ir_->extra_data<StrengthResInfo>(p.extra);
    const auto           vals = ir_->region(info.values);
    const auto           raw  = ir_->extra_raw();
    const auto           s_lo = static_cast<uint32_t>(info.strengths.start);

    const uint32_t W = type_of(vals[0]).width;
    // Per level (1..4) OR of the bits whose drivers are a definite 0 / 1 at that
    // strength (`def`) and of those that can be that value, a definite one or an
    // x (`may`). Index 0 (highz) is unused: a highz strength drives nothing.
    std::array<llvm::Value*, 5> def0{}, def1{}, may0{}, may1{};
    for (int L = 0; L < 5; ++L) {
        def0[L] = def1[L] = may0[L] = may1[L] = zero(W);
    }
    for (size_t k = 0; k < vals.size(); ++k) {
        const Plane        pl   = value_of(vals[k]);
        const bool         pf   = type_of(vals[k]).four_state;
        llvm::Value* const nz   = b_.CreateNot(z_of(pl, pf)); // actively driving
        llvm::Value* const is0  = b_.CreateAnd(nz, b_.CreateNot(may_of(pl, pf)));
        llvm::Value* const is1  = b_.CreateAnd(nz, must_of(pl, pf));
        llvm::Value* const can0 = b_.CreateAnd(nz, b_.CreateNot(must_of(pl, pf)));
        llvm::Value* const can1 = b_.CreateAnd(nz, may_of(pl, pf));
        const uint16_t     str  = static_cast<uint16_t>(raw[s_lo + k]);
        const uint8_t      s0   = static_cast<uint8_t>(str >> 8);
        const uint8_t      s1   = static_cast<uint8_t>(str & 0xff);
        if (s0 > 0) {
            def0[s0] = b_.CreateOr(def0[s0], is0);
            may0[s0] = b_.CreateOr(may0[s0], can0);
        }
        if (s1 > 0) {
            def1[s1] = b_.CreateOr(def1[s1], is1);
            may1[s1] = b_.CreateOr(may1[s1], can1);
        }
    }
    // Walk levels strongest -> weakest keeping, per bit, whether a 0 / a 1 is
    // possible at this level or above: a definite value at a level wins when the
    // other value is not possible at that level or above.
    llvm::Value* above0 = zero(W);
    llvm::Value* above1 = zero(W);
    llvm::Value* win0   = zero(W);
    llvm::Value* win1   = zero(W);
    for (int L = 4; L >= 1; --L) {
        above0 = b_.CreateOr(above0, may0[L]);
        above1 = b_.CreateOr(above1, may1[L]);
        win0   = b_.CreateOr(win0, b_.CreateAnd(def0[L], b_.CreateNot(above1)));
        win1   = b_.CreateOr(win1, b_.CreateAnd(def1[L], b_.CreateNot(above0)));
    }
    llvm::Value* const driven = b_.CreateOr(above0, above1);
    llvm::Value* const r_z    = b_.CreateNot(driven);
    llvm::Value* const r_isx  = b_.CreateAnd(driven, b_.CreateNot(b_.CreateOr(win0, win1)));
    // A resolved 0 is the only result with may = 0.
    llvm::Value* const rmay = b_.CreateOr(win1, b_.CreateOr(r_isx, r_z));
    return packed(win1, rmay, r_z);
}

// Resistive pull of a resolved tri0/tri1 net (LRM 6.6.4): a still-Z bit
// becomes `pull` (0 or 1), a definitely-driven or X bit is unchanged, and the
// result carries no Z. A Z bit is (must 0, may 1, z 1); pulling to 0 clears
// its may bit, pulling to 1 sets its must bit.
Plane Backend::lower_net_pull(Plane a, bool four, uint32_t pull) {
    llvm::Value* must = must_of(a, four);
    llvm::Value* may  = may_of(a, four);
    llvm::Value* z    = z_of(a, four);
    if (pull == 0) {
        return packed(must, b_.CreateAnd(may, b_.CreateNot(z)), zero(width_of(a, four)));
    }
    return packed(b_.CreateOr(must, z), may, zero(width_of(a, four)));
}

llvm::Type* Backend::fp_ty(uint32_t width) {
    return width == 64 ? static_cast<llvm::Type*>(b_.getDoubleTy()) : b_.getFloatTy();
}

Plane Backend::real_plane(llvm::Value* fp) {
    return Plane{ .fp = fp };
}

llvm::Value* Backend::fp_of(Plane a) {
    if (a.fp == nullptr) {
        throw BackendError{ "internal: real op on a non-real value" };
    }
    return a.fp;
}

// A real's bit pattern as a value: the 2-state word its storage and its ABI hold.
Plane Backend::real_to_planes(llvm::Value* fp) {
    const uint32_t w = fp->getType()->isDoubleTy() ? 64 : 32;
    return two_val(b_.CreateBitCast(fp, int_ty(w)));
}

// Storage word -> float value: the 2-state word is the IEEE-754 bit pattern.
llvm::Value* Backend::planes_to_real(Plane a, uint32_t width) {
    return b_.CreateBitCast(must_of(a, false), fp_ty(width));
}

Plane Backend::lower_real_arith(Inst::Tag tag, Plane a, Plane b) {
    llvm::Value* x = fp_of(a);
    llvm::Value* y = fp_of(b);
    switch (tag) {
        case Inst::Tag::FAdd:
            return real_plane(b_.CreateFAdd(x, y));
        case Inst::Tag::FSub:
            return real_plane(b_.CreateFSub(x, y));
        case Inst::Tag::FMul:
            return real_plane(b_.CreateFMul(x, y));
        case Inst::Tag::FDiv:
            return real_plane(b_.CreateFDiv(x, y));
        default:
            // FPow: C pow semantics cover the corners LRM 11.4.3 leaves
            // unspecified.
            return real_plane(b_.CreateBinaryIntrinsic(llvm::Intrinsic::pow, x, y));
    }
}

// Real comparison -> definite 1-bit (reals carry no x/z). Ordered
// predicates except FNe, which is unordered so NaN != NaN yields 1,
// matching C.
Plane Backend::lower_real_compare(Inst::Tag tag, Plane a, Plane b) {
    llvm::Value* x = fp_of(a);
    llvm::Value* y = fp_of(b);
    llvm::Value* c = nullptr;
    switch (tag) {
        case Inst::Tag::FEq:
            c = b_.CreateFCmpOEQ(x, y);
            break;
        case Inst::Tag::FNe:
            c = b_.CreateFCmpUNE(x, y);
            break;
        case Inst::Tag::FLt:
            c = b_.CreateFCmpOLT(x, y);
            break;
        case Inst::Tag::FLe:
            c = b_.CreateFCmpOLE(x, y);
            break;
        case Inst::Tag::FGt:
            c = b_.CreateFCmpOGT(x, y);
            break;
        default:
            c = b_.CreateFCmpOGE(x, y);
            break;
    }
    return two_val(c);
}

// Float -> integral. FtoI rounds half away from zero (LRM 6.12.1, the
// assignment / cast conversion); FtoITrunc truncates toward zero ($rtoi,
// LRM 20.5). The rounded real is an integer, and what the target gets is that
// integer cut to its width (LRM 10.7: the MSBs are discarded) and read in its
// signedness, so a value above 2**63 is exact in a 64-bit unsigned or an 80-bit
// target and keeps its low bits in a narrower one.
//
// |r| < 2**63 (and NaN / infinity, which have no integer value and keep the
// saturating i64 answer) goes through fptosi.sat, which avoids poison on
// out-of-range / NaN input; only a finite larger magnitude takes the cold block
// below, which shifts the 53-bit mantissa by the exponent in the target's width.
Plane Backend::lower_ftoi(Inst::Tag tag, Plane v, ValueType to) {
    llvm::Value* f = fp_of(v);
    if (tag == Inst::Tag::FtoI) {
        f = b_.CreateUnaryIntrinsic(llvm::Intrinsic::round, f);
    }
    llvm::Value* sat  = b_.CreateIntrinsic(llvm::Intrinsic::fptosi_sat, { int_ty(64), f->getType() }, { f });
    llvm::Value* fast = cast(sat, to.width, true);

    llvm::Value* mag   = b_.CreateUnaryIntrinsic(llvm::Intrinsic::fabs, f);
    llvm::Value* limit = llvm::ConstantFP::get(f->getType(), 9223372036854775808.0);
    llvm::Value* inf   = llvm::ConstantFP::getInfinity(f->getType());
    llvm::Value* big   = b_.CreateAnd(b_.CreateFCmpOGE(mag, limit), b_.CreateFCmpOLT(mag, inf));

    auto* fn     = b_.GetInsertBlock()->getParent();
    auto* entry  = b_.GetInsertBlock();
    auto* bigbb  = llvm::BasicBlock::Create(ctx_, "ftoi.big", fn);
    auto* contbb = llvm::BasicBlock::Create(ctx_, "ftoi.cont", fn);
    b_.CreateCondBr(big, bigbb, contbb);

    b_.SetInsertPoint(bigbb);
    // r = (-1)^sign * mant * 2^e with mant < 2**53 and e >= 11 here.
    llvm::Value* d     = f->getType()->isDoubleTy() ? f : b_.CreateFPExt(f, b_.getDoubleTy());
    llvm::Value* bits  = b_.CreateBitCast(d, b_.getInt64Ty());
    llvm::Value* expo  = b_.CreateAnd(b_.CreateLShr(bits, 52), b_.getInt64(0x7ff));
    llvm::Value* mant  = b_.CreateOr(b_.CreateAnd(bits, b_.getInt64((uint64_t{ 1 } << 52) - 1)),
                                     b_.getInt64(uint64_t{ 1 } << 52));
    llvm::Value* e     = b_.CreateSub(expo, b_.getInt64(1075));
    const uint32_t wc  = std::max(to.width, 64u);
    llvm::Value* ovf   = b_.CreateICmpUGE(e, b_.getInt64(wc)); // every bit shifted out
    llvm::Value* samt  = cast(b_.CreateSelect(ovf, b_.getInt64(0), e), wc, false);
    llvm::Value* mag_i = b_.CreateSelect(ovf, zero(wc), b_.CreateShl(cast(mant, wc, false), samt));
    llvm::Value* neg   = b_.CreateICmpSLT(bits, b_.getInt64(0));
    llvm::Value* exact = b_.CreateSelect(neg, b_.CreateNeg(mag_i), mag_i);
    llvm::Value* bigv  = cast(exact, to.width, false);
    b_.CreateBr(contbb);

    b_.SetInsertPoint(contbb);
    auto* phi = b_.CreatePHI(int_ty(to.width), 2);
    phi->addIncoming(fast, entry);
    phi->addIncoming(bigv, bigbb);
    return known_plane(phi, to.four_state);
}

// Mux with real alternatives. Definite condition selects normally; an
// ambiguous (x/z) condition compares the alternatives with == and yields
// the common value, else the real default 0.0 (LRM 11.4.11). NaN arms
// compare unequal, so they fall to 0.0.
Plane Backend::lower_real_mux(Plane cond, bool cond_four, Plane a, Plane b) {
    llvm::Value* known = b_.CreateICmpEQ(must_of(cond, cond_four), may_of(cond, cond_four));
    llvm::Value* ctrue = b_.CreateICmpNE(must_of(cond, cond_four), zero(1));
    llvm::Value* x     = fp_of(a);
    llvm::Value* y     = fp_of(b);
    llvm::Value* sel   = b_.CreateSelect(ctrue, x, y);
    llvm::Value* eq    = b_.CreateFCmpOEQ(x, y);
    llvm::Value* amb   = b_.CreateSelect(eq, x, llvm::ConstantFP::get(x->getType(), 0.0));
    return real_plane(b_.CreateSelect(known, sel, amb));
}

// Mux with string alternatives, the exact shape of lower_real_mux one level
// up: a string value is a borrowed rt_string handle pointer, so a definite
// condition selects a pointer and there is nothing to blend. An ambiguous
// (x/z) condition compares the alternatives and yields the common value,
// else "" — the string type's default (LRM Table 7-1). LRM 11.4.11 defines
// its bitwise merge for integral results only; slang's own constant
// evaluator falls back to type->getDefaultValue() the same way
// (ConditionalExpression::evalImpl), and that is what real does with 0.0.
// Note verilator instead takes the false arm here, and iverilog rejects a
// string ternary outright, so neither is an oracle for this case.
llvm::Value* Backend::lower_string_mux(Plane cond, bool cond_four, Index a, Index b) {
    llvm::Value* x   = str_of(a);
    llvm::Value* y   = str_of(b);
    llvm::Value* sel = b_.CreateSelect(b_.CreateICmpNE(must_of(cond, cond_four), zero(1)), x, y);
    // A 2-state condition can never be ambiguous, so it costs one select and
    // no rt_string_cmp call -- the common case (a comparison, a bit, a flag).
    if (!cond_four) {
        return sel;
    }
    llvm::Value* known = b_.CreateICmpEQ(must_of(cond, cond_four), may_of(cond, cond_four));
    llvm::Value* eq    = b_.CreateICmpEQ(b_.CreateCall(str_cmp_fn(), { x, y }), b_.getInt32(0));
    llvm::Value* amb   = b_.CreateSelect(eq, x, str_empty_global());
    return b_.CreateSelect(known, sel, amb);
}

// A double-typed libm routine, resolved from the host process by the JIT
// (DynamicLibrarySearchGenerator in run_jit).
llvm::Value* Backend::libm_call(const char* name, llvm::Value* x, llvm::Value* y) {
    auto* dbl = b_.getDoubleTy();
    if (y != nullptr) {
        return b_.CreateCall(env_->llmod.getOrInsertFunction(name, dbl, dbl, dbl), { x, y });
    }
    return b_.CreateCall(env_->llmod.getOrInsertFunction(name, dbl, dbl), { x });
}

// rotl64(x, k) = (x << k) | (x >> (64 - k)).
llvm::Value* Backend::rotl64(llvm::Value* x, unsigned k) {
    return b_.CreateOr(b_.CreateShl(x, k), b_.CreateLShr(x, 64 - k));
}

// One xoshiro256++ step against the state at `rng`: load the four state
// words, produce the 64-bit result, advance and store the state. Inlined at
// each $urandom site (no per-draw runtime call). `rng` is the body's own
// rng_slot_ everywhere except the seeding draw a detached body takes from the
// ramping context's state (lower_task).
llvm::Value* Backend::emit_xoshiro_next(llvm::Value* rng) {
    auto* i64ty = b_.getInt64Ty();
    auto* arrty = llvm::ArrayType::get(i64ty, 4);
    llvm::Value* s[4];
    for (int k = 0; k < 4; ++k) {
        auto* ptr =
          b_.CreateInBoundsGEP(arrty, rng, { b_.getInt32(0), b_.getInt32(k) });
        s[k] = b_.CreateLoad(i64ty, ptr);
    }
    // result = rotl(s0 + s3, 23) + s0.
    llvm::Value* result = b_.CreateAdd(rotl64(b_.CreateAdd(s[0], s[3]), 23), s[0]);
    // State update (order matters: reads see already-updated words).
    llvm::Value* t   = b_.CreateShl(s[1], 17);
    llvm::Value* n2  = b_.CreateXor(s[2], s[0]);
    llvm::Value* n3  = b_.CreateXor(s[3], s[1]);
    llvm::Value* n1  = b_.CreateXor(s[1], n2);
    llvm::Value* n0  = b_.CreateXor(s[0], n3);
    n2               = b_.CreateXor(n2, t);
    n3               = rotl64(n3, 45);
    llvm::Value* ns[4] = { n0, n1, n2, n3 };
    for (int k = 0; k < 4; ++k) {
        auto* ptr =
          b_.CreateInBoundsGEP(arrty, rng, { b_.getInt32(0), b_.getInt32(k) });
        b_.CreateStore(ns[k], ptr);
    }
    return result;
}

// $urandom (LRM §18.13.1): the high 32 bits of one xoshiro256++ draw. `rng`
// selects the state to advance and defaults to the body's own; ObjRandom
// passes an object's state instead (LRM §18.14.2). A null default rather than
// `rng_slot_` because a non-static member cannot be a default argument.
Plane Backend::lower_urandom(llvm::Value* rng) {
    llvm::Value* draw = emit_xoshiro_next(rng != nullptr ? rng : rng_slot_);
    llvm::Value* hi   = b_.CreateTrunc(b_.CreateLShr(draw, 32), b_.getInt32Ty());
    return two_val(hi);
}

Plane Backend::lower_real_math_unary(Index i) {
    const auto&  p = ir_->payload(i).op_imm;
    llvm::Value* x = fp_of(value_of(p.op));
    using O = RealMathOp;
    namespace In = llvm::Intrinsic;
    switch (static_cast<O>(p.imm)) {
        // LRM Table 20-4 names the C math function each maps to. The
        // classic routines lower to LLVM intrinsics (constant-foldable);
        // the inverse / hyperbolic ones call libm directly.
        case O::Ln:
            return real_plane(b_.CreateUnaryIntrinsic(In::log, x));
        case O::Log10:
            return real_plane(b_.CreateUnaryIntrinsic(In::log10, x));
        case O::Exp:
            return real_plane(b_.CreateUnaryIntrinsic(In::exp, x));
        case O::Sqrt:
            return real_plane(b_.CreateUnaryIntrinsic(In::sqrt, x));
        case O::Floor:
            return real_plane(b_.CreateUnaryIntrinsic(In::floor, x));
        case O::Ceil:
            return real_plane(b_.CreateUnaryIntrinsic(In::ceil, x));
        case O::Sin:
            return real_plane(b_.CreateUnaryIntrinsic(In::sin, x));
        case O::Cos:
            return real_plane(b_.CreateUnaryIntrinsic(In::cos, x));
        case O::Tan:
            return real_plane(libm_call("tan", x));
        case O::Asin:
            return real_plane(libm_call("asin", x));
        case O::Acos:
            return real_plane(libm_call("acos", x));
        case O::Atan:
            return real_plane(libm_call("atan", x));
        case O::Sinh:
            return real_plane(libm_call("sinh", x));
        case O::Cosh:
            return real_plane(libm_call("cosh", x));
        case O::Tanh:
            return real_plane(libm_call("tanh", x));
        case O::Asinh:
            return real_plane(libm_call("asinh", x));
        case O::Acosh:
            return real_plane(libm_call("acosh", x));
        case O::Atanh:
            return real_plane(libm_call("atanh", x));
        case O::Pow:
        case O::Atan2:
        case O::Hypot:
            break;
    }
    throw BackendError{ "internal: two-operand routine on RealMathUnary" };
}

Plane Backend::lower_real_math_binary(Index i) {
    const auto&  p    = ir_->payload(i).op_extra;
    const auto   info = ir_->extra_data<RealMathBinaryInfo>(p.extra);
    llvm::Value* x    = fp_of(value_of(p.op));
    llvm::Value* y    = fp_of(value_of(info.rhs));
    using O = RealMathOp;
    switch (static_cast<O>(info.fn)) {
        case O::Pow:
            return real_plane(b_.CreateBinaryIntrinsic(llvm::Intrinsic::pow, x, y));
        case O::Atan2:
            return real_plane(libm_call("atan2", x, y));
        case O::Hypot:
            return real_plane(libm_call("hypot", x, y));
        default:
            throw BackendError{ "internal: one-operand routine on RealMathBinary" };
    }
}

// A multiply, divide or modulo of two iW values through the runtime routine `routine`
// (rt_wide_mul, rt_wide_udiv, ...). Both operands are spilled zero-extended to whole
// words, which is the layout the routine reads and leaves nothing set above W, and the
// result is reloaded from a third buffer. The buffers are entry allocas, like the
// wide-select helpers', and the three accesses have no suspension point between them.
llvm::Value* Backend::wide_arith(const char* routine, llvm::Value* a, llvm::Value* b) {
    const uint32_t w    = bits_of(a);
    const uint32_t bits = sel_buf_bits(w);
    assert(w > wide_arith_bits);
    assert(bits_of(b) == w);
    auto*        buf_ty = int_ty(bits);
    llvm::Value* out    = entry_alloca(buf_ty, "warith.out");
    llvm::Value* a_buf  = entry_alloca(buf_ty, "warith.a");
    llvm::Value* b_buf  = entry_alloca(buf_ty, "warith.b");
    b_.CreateStore(cast(a, bits, false), a_buf);
    b_.CreateStore(cast(b, bits, false), b_buf);
    b_.CreateCall(wide_arith_fn(routine), { out, a_buf, b_buf, b_.getInt32(w) });
    return cast(b_.CreateLoad(buf_ty, out), w, false);
}

llvm::Value* Backend::lower_mul(llvm::Value* a, llvm::Value* b) {
    return bits_of(a) > wide_arith_bits ? wide_arith("rt_wide_mul", a, b) : b_.CreateMul(a, b);
}

Plane Backend::lower_arith(Inst::Tag tag, Plane a, Plane b, bool four) {
    const uint32_t w = width_of(a, four);

    // 2-state: a single native op on the value; no X rule, no plane duplication.
    // The IR has one domain for both operands (LRM 5.7: any 4-state operand makes
    // the result 4-state, and the frontend converts the other side; ir::verify:
    // operand-domain), so `four` is the domain of both and the packed-plane path
    // below sees both as i(2W).
    if (!four) {
        switch (tag) {
            case Inst::Tag::Add: return two_val(b_.CreateAdd(a.mm, b.mm));
            case Inst::Tag::Sub: return two_val(b_.CreateSub(a.mm, b.mm));
            default:             return two_val(lower_mul(a.mm, b.mm)); // Mul
        }
    }

    // Width-1 add/sub/mul: index the per-op truth table instead of branching.
    // Add/sub truncate the carry/borrow to a^b; mul is a&b. All three keep the
    // arithmetic X rule (any X operand -> X), which the LUTs bake in.
    if (w == 1) {
        switch (tag) {
            case Inst::Tag::Add:
                return single_bit_lut(ADD1_LUT, a, b);
            case Inst::Tag::Sub:
                return single_bit_lut(SUB1_LUT, a, b);
            default: // Mul (lower_arith only handles add/sub/mul)
                return single_bit_lut(MUL1_LUT, a, b);
        }
    }

    auto* wide = int_ty(2 * w);

    llvm::Value* unknown = b_.CreateICmpNE(xz_mask(a, b, w), zero(w));
    exp_xcount(0);
    if (exp_xsel()) {
        llvm::Value* am = must_of(a, four);
        llvm::Value* bm = must_of(b, four);
        llvm::Value* r  = tag == Inst::Tag::Add ? b_.CreateAdd(am, bm) : tag == Inst::Tag::Sub ? b_.CreateSub(am, bm) : lower_mul(am, bm);
        return { b_.CreateSelect(unknown, x_mm(w), packed(r, r, zero(w)).mm), zero(w) };
    }

    auto* x_bb   = llvm::BasicBlock::Create(ctx_, "arith.x", fn_);
    auto* val_bb = llvm::BasicBlock::Create(ctx_, "arith.val", fn_);
    auto* end_bb = llvm::BasicBlock::Create(ctx_, "arith.end", fn_);

    llvm::BranchInst* br = b_.CreateCondBr(unknown, x_bb, val_bb);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    // Cold: whole result is X.
    b_.SetInsertPoint(x_bb);
    llvm::Value* x_word = x_mm(w);
    b_.CreateBr(end_bb);

    // Hot: one W-bit op on the value, duplicated into both planes.
    b_.SetInsertPoint(val_bb);
    llvm::Value* am = must_of(a, four);
    llvm::Value* bm = must_of(b, four);
    llvm::Value* r  = nullptr;
    switch (tag) {
        case Inst::Tag::Add:
            r = b_.CreateAdd(am, bm);
            break;
        case Inst::Tag::Sub:
            r = b_.CreateSub(am, bm);
            break;
        default:
            r = lower_mul(am, bm);
            break;
    }
    llvm::Value* val_mm = packed(r, r, zero(w)).mm;
    b_.CreateBr(end_bb);

    b_.SetInsertPoint(end_bb);
    llvm::PHINode* mm = b_.CreatePHI(wide, 2);
    mm->addIncoming(x_word, x_bb);
    mm->addIncoming(val_mm, val_bb);
    return { mm, zero(w) };
}

// Divide and modulo. LRM 1800-2023 §11.4.3: integer division truncates toward
// zero, modulo takes the sign of the dividend, and a zero divisor or any X/Z
// bit in either operand makes the whole result X.
Plane Backend::lower_divmod(Inst::Tag tag, Plane a, Plane b, bool four) {
    const uint32_t w      = width_of(a, four);
    const bool     is_div = tag == Inst::Tag::UDiv || tag == Inst::Tag::SDiv;
    const bool     sign   = tag == Inst::Tag::SDiv || tag == Inst::Tag::SMod;

    // The runtime routine for operands wider than `wide_arith_bits`.
    const char* const wide_routine = sign ? (is_div ? "rt_wide_sdiv" : "rt_wide_smod")
                                          : (is_div ? "rt_wide_udiv" : "rt_wide_umod");

    // 2-state: divide/modulo by zero is x, which collapses to 0 in a 2-state
    // result (verified against iverilog: `int`/`bit` div/mod by 0 -> 0). Guard
    // the divisor to avoid poison, then select 0 on a zero divisor. Signed
    // INT_MIN / -1 is also poison, patched to the wrapped value like the
    // 4-state path.
    //
    // The IR has one domain for both operands (ir::verify: operand-domain), so `four`
    // is the domain of both.
    if (!four) {
        llvm::Value* dz = b_.CreateICmpEQ(b.mm, zero(w));
        emit_divzero_check(dz);
        if (w > wide_arith_bits) {
            // The routine gives 0 for a zero divisor and wraps MIN / -1 itself, so the
            // operands go in as they are.
            return two_val(wide_arith(wide_routine, a.mm, b.mm));
        }
        llvm::Value* r;
        if (!sign) {
            llvm::Value* safe = b_.CreateSelect(dz, ones(w), b.mm);
            r = is_div ? b_.CreateUDiv(a.mm, safe) : b_.CreateURem(a.mm, safe);
        } else {
            llvm::Value* neg1 = b_.CreateICmpEQ(b.mm, llvm::ConstantInt::getAllOnesValue(int_ty(w)));
            llvm::Value* bad  = b_.CreateOr(dz, neg1);
            llvm::Value* safe = b_.CreateSelect(bad, llvm::ConstantInt::get(int_ty(w), 1), b.mm);
            r = is_div ? b_.CreateSelect(neg1, b_.CreateNeg(a.mm), b_.CreateSDiv(a.mm, safe))
                       : b_.CreateSelect(neg1, zero(w), b_.CreateSRem(a.mm, safe));
        }
        return two_val(b_.CreateSelect(dz, zero(w), r));
    }

    // A 2-state divide of the source (`int / int`) reaches here with both operands lifted
    // by ToFour, and its result is converted back: it cannot have an x operand, so a zero
    // divisor is the only way to an x, which the 2-state result makes 0. That is what
    // --sanitize=divzero reports; a divide with a 4-state operand shows its x instead.
    const auto& operands = ir_->payload(cur_inst_).binary;
    if (sanitizer_on(config_.sanitizers, Sanitizer::DivZero) && ir_->tag(operands.l) == Inst::Tag::ToFour &&
        ir_->tag(operands.r) == Inst::Tag::ToFour) {
        emit_divzero_check(b_.CreateICmpEQ(must_of(b, four), zero(w)));
    }

    // Width-1: index the truth table instead of branching. DIV1/MOD1 bake in
    // the X rule and the divide-by-zero -> X case.
    if (w == 1) {
        return single_bit_lut(is_div ? DIV1_LUT : MOD1_LUT, a, b);
    }

    auto* wide = int_ty(2 * w);

    llvm::Value* am = must_of(a, four);
    llvm::Value* bm = must_of(b, four);

    // One cold branch folds the X/Z test and the divide-by-zero test together:
    // both map to an all-X result, so a single not-taken branch is optimal. For
    // 2-state operands the X/Z half is statically zero and instcombine drops it,
    // leaving just `divisor == 0`.
    llvm::Value* unknown = b_.CreateICmpNE(xz_mask(a, b, w), zero(w));
    llvm::Value* divzero = b_.CreateICmpEQ(bm, zero(w));
    llvm::Value* cold    = b_.CreateOr(unknown, divzero);
    exp_xcount(1);
    if (exp_xsel() && w <= wide_arith_bits) {
        // A divisor of 1 where the result is x anyway keeps the divide defined.
        llvm::Value* sb = b_.CreateSelect(cold, llvm::ConstantInt::get(int_ty(w), 1), bm);
        llvm::Value* r  = nullptr;
        if (!sign) {
            r = is_div ? b_.CreateUDiv(am, sb) : b_.CreateURem(am, sb);
        } else {
            llvm::Value* neg1 = b_.CreateICmpEQ(sb, llvm::ConstantInt::getAllOnesValue(int_ty(w)));
            llvm::Value* safe = b_.CreateSelect(neg1, llvm::ConstantInt::get(int_ty(w), 1), sb);
            r = is_div ? b_.CreateSelect(neg1, b_.CreateNeg(am), b_.CreateSDiv(am, safe))
                       : b_.CreateSelect(neg1, zero(w), b_.CreateSRem(am, safe));
        }
        return { b_.CreateSelect(cold, x_mm(w), packed(r, r, zero(w)).mm), zero(w) };
    }

    auto* x_bb   = llvm::BasicBlock::Create(ctx_, "divmod.x", fn_);
    auto* val_bb = llvm::BasicBlock::Create(ctx_, "divmod.val", fn_);
    auto* end_bb = llvm::BasicBlock::Create(ctx_, "divmod.end", fn_);

    llvm::BranchInst* br = b_.CreateCondBr(cold, x_bb, val_bb);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(x_bb);
    llvm::Value* x_word = x_mm(w);
    b_.CreateBr(end_bb);

    // Hot: divisor guaranteed nonzero. Unsigned is a direct udiv/urem. Signed
    // sdiv/srem are poison for INT_MIN / -1, so sanitize that divisor to 1 and
    // substitute the wrapped result (INT_MIN for /, 0 for %), which is the
    // two's-complement overflow value at width W.
    b_.SetInsertPoint(val_bb);
    llvm::Value* r = nullptr;
    if (w > wide_arith_bits) {
        // The branch above sent a zero divisor to x, and the routine wraps MIN / -1
        // itself, so the operands go in as they are.
        r = wide_arith(wide_routine, am, bm);
    }
    else if (!sign) {
        r = is_div ? b_.CreateUDiv(am, bm) : b_.CreateURem(am, bm);
    }
    else {
        llvm::Value* neg1 = b_.CreateICmpEQ(bm, llvm::ConstantInt::getAllOnesValue(int_ty(w)));
        llvm::Value* safe = b_.CreateSelect(neg1, llvm::ConstantInt::get(int_ty(w), 1), bm);
        if (is_div) {
            r = b_.CreateSelect(neg1, b_.CreateNeg(am), b_.CreateSDiv(am, safe));
        }
        else {
            r = b_.CreateSelect(neg1, zero(w), b_.CreateSRem(am, safe));
        }
    }
    llvm::Value* val_mm = packed(r, r, zero(w)).mm;
    b_.CreateBr(end_bb);

    b_.SetInsertPoint(end_bb);
    llvm::PHINode* mm = b_.CreatePHI(wide, 2);
    mm->addIncoming(x_word, x_bb);
    mm->addIncoming(val_mm, val_bb);
    return { mm, zero(w) };
}

// Power (**). LRM 1800-2023 §11.4.3: the exponent is self-determined (so it may be a
// different width from the base and the result), and an x or z bit in either operand makes
// the result x. The rest is a function of two values, which rt_pow computes -- Table 11-4
// and the wrap at the result's width -- so what is generated is the cases the operands'
// domains decide. An x in a 2-state result is 0 (LRM 6.3.1).
Plane Backend::lower_pow(Plane a, bool a_four, Plane b, bool b_four, bool base_signed, bool exp_signed) {
    const uint32_t w  = width_of(a, a_four);
    const uint32_t ew = width_of(b, b_four);

    // One-bit unsigned operands: a truth table (exp 0 -> 1, 1 ** n -> 1, 0 ** 1 -> 0, any x
    // -> x) in place of a call. It is for unsigned operands only: a signed one-bit base
    // is -1, which the routine handles.
    if (w == 1 && ew == 1 && !base_signed && !exp_signed) {
        const Plane r = single_bit_lut(POW1_LUT, to_four(a, a_four), to_four(b, b_four));
        return a_four ? r : two_val(must_of(r, true));
    }

    // The routine on the operands' values, each spilled zero-extended to whole words, as
    // wide_arith does: the result and whether it is x (zero then).
    const auto call = [&] {
        llvm::Value* out  = sel_plane_buf(w, "pow.out");
        llvm::Value* base = sel_plane_buf(w, "pow.base");
        llvm::Value* exp  = sel_plane_buf(ew, "pow.exp");
        b_.CreateStore(cast(must_of(a, a_four), sel_buf_bits(w), false), base);
        b_.CreateStore(cast(must_of(b, b_four), sel_buf_bits(ew), false), exp);
        const uint32_t flags = (base_signed ? uint32_t{ RT_POW_BASE_SIGNED } : 0u) | (exp_signed ? uint32_t{ RT_POW_EXP_SIGNED } : 0u);
        llvm::Value*   is_x  = b_.CreateICmpNE(
          b_.CreateCall(pow_fn(), { out, base, exp, b_.getInt32(w), b_.getInt32(ew), b_.getInt32(flags) }),
          b_.getInt32(0));
        return std::pair{ cast(b_.CreateLoad(int_ty(sel_buf_bits(w)), out), w, false), is_x };
    };

    // Nothing can be unknown.
    if (!a_four && !b_four) {
        return two_val(call().first);
    }

    // x or z in an operand: all x (0 in a 2-state result), and no call.
    auto* x_bb   = llvm::BasicBlock::Create(ctx_, "pow.x", fn_);
    auto* val_bb = llvm::BasicBlock::Create(ctx_, "pow.val", fn_);
    auto* end_bb = llvm::BasicBlock::Create(ctx_, "pow.end", fn_);

    llvm::Value*      unknown = b_.CreateOr(any_unknown(a, a_four), any_unknown(b, b_four));
    exp_xcount(2);
    llvm::BranchInst* br      = b_.CreateCondBr(unknown, x_bb, val_bb);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(x_bb);
    llvm::Value* x_value = a_four ? static_cast<llvm::Value*>(x_mm(w)) : zero(w);
    b_.CreateBr(end_bb);

    b_.SetInsertPoint(val_bb);
    const auto   [value, is_x] = call();
    llvm::Value* known         = a_four ? b_.CreateSelect(is_x, x_mm(w), packed(value, value, zero(w)).mm) : value;
    b_.CreateBr(end_bb);

    b_.SetInsertPoint(end_bb);
    llvm::PHINode* r = b_.CreatePHI(known->getType(), 2);
    r->addIncoming(x_value, x_bb);
    r->addIncoming(known, val_bb);
    return a_four ? Plane{ r, zero(w) } : two_val(r);
}

// Evaluate a single-bit binary op by indexing its packed truth table: the two
// 2-bit operand codes form idx = (a<<2)|b and the result code sits at bit
// idx*2. One variable shift of the i32 immediate selects it — no unpack, no
// branch. The shift count must match the LUT width, so widen the operands to
// i32 (free in codegen); the result truncs back to the 2-bit plane.
Plane Backend::single_bit_lut(uint32_t lut, Plane a, Plane b) {
    llvm::Value* aw = b_.CreateZExt(a.mm, int_ty(32));
    llvm::Value* bw = b_.CreateZExt(b.mm, int_ty(32));
    llvm::Value* sh = b_.CreateOr(b_.CreateShl(aw, 3), b_.CreateShl(bw, 1));
    llvm::Value* t  = b_.CreateLShr(b_.getInt32(lut), sh);
    return { b_.CreateTrunc(t, int_ty(2)), zero(1) };
}

Plane Backend::lower_bitwise(Inst::Tag tag, Plane a, Plane b, bool four) {
    const uint32_t w = width_of(a, four);

    // 2-state: one native bitwise op; xnor is ~(xor). The IR has one domain for
    // both operands (LRM 5.7; ir::verify: operand-domain).
    if (!four) {
        switch (tag) {
            case Inst::Tag::Band:  return two_val(b_.CreateAnd(a.mm, b.mm));
            case Inst::Tag::Bor:   return two_val(b_.CreateOr(a.mm, b.mm));
            case Inst::Tag::Bxor:  return two_val(b_.CreateXor(a.mm, b.mm));
            default:               return two_val(b_.CreateNot(b_.CreateXor(a.mm, b.mm))); // Bxnor
        }
    }
    if (tag == Inst::Tag::Band) {
        return { b_.CreateAnd(a.mm, b.mm), zero(w) };
    }
    if (tag == Inst::Tag::Bor) {
        return { b_.CreateOr(a.mm, b.mm), zero(w) };
    }
    if (tag == Inst::Tag::Bxnor) {
        if (w == 1) {
            return single_bit_lut(BXNOR1_LUT, a, b);
        }
        // Wider xnor = ~(xor): lower_bnot does must' = ~may, may' = ~must over
        // the xor result, which is exactly the negated value with the same X mask.
        return lower_bnot(lower_bitwise(Inst::Tag::Bxor, a, b, four), four);
    }
    if (w == 1) {
        return single_bit_lut(XOR1_LUT, a, b);
    }
    // Wider Bxor (non-monotone). When neither operand has an X/Z bit, XOR is
    // monotone like AND/OR — must == may in each operand, so the packed `a ^ b`
    // is already the answer. Real designs hit that case ~all the time per site,
    // so guard the cheap path and fall back to the full unpack only on X. The
    // combined X-mask `u` is computed once for the test and reused by the slow
    // path.
    llvm::Value* u     = xz_mask(a, b, w);
    llvm::Value* known = b_.CreateICmpEQ(u, zero(w));
    exp_xcount(5);
    if (exp_xsel()) {
        // The general formula, exact for known operands too (u = 0 gives must = may = a ^ b).
        llvm::Value* k = b_.CreateXor(must_of(a, four), must_of(b, four));
        return { packed(b_.CreateAnd(b_.CreateNot(u), k), b_.CreateOr(u, k), zero(w)).mm, zero(w) };
    }

    auto* fast_bb = llvm::BasicBlock::Create(ctx_, "xor.known", fn_);
    auto* slow_bb = llvm::BasicBlock::Create(ctx_, "xor.x", fn_);
    auto* end_bb  = llvm::BasicBlock::Create(ctx_, "xor.end", fn_);

    llvm::BranchInst* br = b_.CreateCondBr(known, fast_bb, slow_bb);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));

    // Hot: both operands known -> one packed xor carries both planes.
    b_.SetInsertPoint(fast_bb);
    llvm::Value* fast_mm = b_.CreateXor(a.mm, b.mm);
    b_.CreateBr(end_bb);

    // Cold: at least one X bit. Reuse `u`; value is the must-bit xor, X where u.
    b_.SetInsertPoint(slow_bb);
    llvm::Value* am      = must_of(a, four);
    llvm::Value* bm      = must_of(b, four);
    llvm::Value* k       = b_.CreateXor(am, bm);
    llvm::Value* slow_mm = packed(b_.CreateAnd(b_.CreateNot(u), k), b_.CreateOr(u, k), zero(w)).mm;
    b_.CreateBr(end_bb);

    b_.SetInsertPoint(end_bb);
    llvm::PHINode* mm = b_.CreatePHI(int_ty(2 * w), 2);
    mm->addIncoming(fast_mm, fast_bb);
    mm->addIncoming(slow_mm, slow_bb);
    return { mm, zero(w) };
}

Plane Backend::lower_bnot(Plane a, bool four) {
    // 2-state: a plain complement.
    if (!four) {
        return two_val(b_.CreateNot(a.mm));
    }
    // NOT is must' = ~may, may' = ~must: complement both planes and swap them.
    // Complement is one full ~ on the packed value; the swap is a rotate-left
    // by W (the two halves trade places), emitted as a funnel shift. NOT and
    // rotate commute, so order does not matter.
    const uint32_t w       = width_of(a, four);
    auto*          wide    = int_ty(2 * w);
    llvm::Value*   notted  = b_.CreateNot(a.mm);
    llvm::Value*   amount  = llvm::ConstantInt::get(wide, w);
    llvm::Value*   swapped = b_.CreateIntrinsic(llvm::Intrinsic::fshl, { wide }, { notted, notted, amount });
    return { swapped, zero(w) };
}

Plane Backend::lower_reduce(Inst::Tag tag, Plane a, bool four) {
    const uint32_t w = width_of(a, four);
    // 2-state operand: the result is a definite bit, one native reduction of the
    // value.
    if (!four) {
        switch (tag) {
            case Inst::Tag::RedXor:
                return two_val(b_.CreateTrunc(b_.CreateUnaryIntrinsic(llvm::Intrinsic::ctpop, a.mm), int_ty(1)));
            case Inst::Tag::RedAnd:
                return two_val(b_.CreateICmpEQ(a.mm, ones(w)));
            default: // RedOr
                return two_val(b_.CreateICmpNE(a.mm, zero(w)));
        }
    }
    llvm::Value* am = must_of(a, four);
    llvm::Value* aM = may_of(a, four);
    if (tag == Inst::Tag::RedXor) {
        llvm::Value* unknown = any_unknown(a, four);
        llvm::Value* pop     = b_.CreateUnaryIntrinsic(llvm::Intrinsic::ctpop, am);
        llvm::Value* parity  = b_.CreateTrunc(pop, int_ty(1));
        return bit_plane(b_.CreateAnd(b_.CreateNot(unknown), parity), b_.CreateOr(unknown, parity));
    }
    if (tag == Inst::Tag::RedAnd) {
        // must: all bits definitely 1; may: all bits could be 1.
        return bit_plane(b_.CreateICmpEQ(am, ones(w)), b_.CreateICmpEQ(aM, ones(w)));
    }
    // RedOr: must: any bit definitely 1; may: any bit could be 1.
    return bit_plane(b_.CreateICmpNE(am, zero(w)), b_.CreateICmpNE(aM, zero(w)));
}

// $clog2 (LRM §20.8.1): ceil(log2(operand)), operand unsigned, $clog2(0) == 0,
// -> a 32-bit `integer`. For a known operand of width W, the ceiling equals the
// bit index one past the top set bit of `operand - 1`, i.e. `W - clz(operand-1)`;
// `operand == 0` is special-cased to 0 (it would otherwise wrap to all-ones and
// yield W). Any x/z bit in the operand makes the whole result X, matching
// iverilog (the LRM does not define x/z operands here).
// Ctz / Clz: index of the lowest / highest definite-1 bit of the operand's
// must plane, or the operand width when it has none. x/z bits (must = 0)
// never count as set, matching `bit === 1'b1`. The result is always definite
// (the must plane is known), so no X-propagation.
Plane Backend::lower_bit_index(Inst::Tag tag, Plane a, bool four) {
    const uint32_t w   = width_of(a, four);
    llvm::Value*   val = must_of(a, four);  // definite-1 bits
    llvm::Value*   idx = nullptr;
    if (tag == Inst::Tag::Ctz) {
        // cttz(val, zero_poison=false) returns w when val == 0 (no set bit).
        idx = b_.CreateIntrinsic(llvm::Intrinsic::cttz, { int_ty(w) }, { val, b_.getFalse() });
    }
    else {
        // Highest set bit index = (w-1) - clz(val); w when val == 0.
        llvm::Value* clz = b_.CreateIntrinsic(llvm::Intrinsic::ctlz, { int_ty(w) }, { val, b_.getFalse() });
        llvm::Value* hb  = b_.CreateSub(llvm::ConstantInt::get(int_ty(w), w - 1), clz);
        idx = b_.CreateSelect(b_.CreateICmpEQ(val, zero(w)), llvm::ConstantInt::get(int_ty(w), w), hb);
    }
    return two_val(cast(idx, 32, false));
}

// $countbits / $countones / $onehot* / $isunknown (LRM 20.9): count the
// operand bits whose 4-state value is selected by `mask` (a CountBitsClass
// OR-mask). Per-bit codes from the planes: definite 1 = must; definite 0 =
// ~may; unknown = may & ~must; z = unknown & z-plane; x = unknown & ~z. The
// selected classes (disjoint per bit) OR together, then popcount. The result
// is definite (2-state) — counting never propagates X.
// 32-bit definite popcount of the operand bits whose 4-state class is in
// `mask` (LRM 20.9).
llvm::Value* Backend::count_bits_pop(Plane a, bool four, uint32_t mask) {
    a = to_four(a, four);
    const uint32_t w       = width_of(a, true);
    llvm::Value*   m       = must_of(a, true);
    llvm::Value*   M       = may_of(a, true);
    llvm::Value*   z       = z_of(a, true);
    llvm::Value*   unknown = b_.CreateAnd(M, b_.CreateNot(m));
    llvm::Value*   sel     = zero(w);
    if (mask & CountZero) {
        sel = b_.CreateOr(sel, b_.CreateNot(M));
    }
    if (mask & CountOne) {
        sel = b_.CreateOr(sel, m);
    }
    if (mask & CountX) {
        sel = b_.CreateOr(sel, b_.CreateAnd(unknown, b_.CreateNot(z)));
    }
    if (mask & CountZ) {
        sel = b_.CreateOr(sel, b_.CreateAnd(unknown, z));
    }
    llvm::Value* pop = b_.CreateUnaryIntrinsic(llvm::Intrinsic::ctpop, sel);
    return cast(pop, 32, false);
}

Plane Backend::lower_count_bits(Plane a, bool four, uint32_t mask) {
    return two_val(count_bits_pop(a, four, mask));
}

// $onehot / $onehot0 (LRM 20.9): popcount of the definite-1 bits compared
// against 1. x/z bits are never definite 1, so the result is definite.
Plane Backend::lower_onehot(Plane a, bool four, bool allow_zero) {
    llvm::Value* pop = count_bits_pop(a, four, CountOne);
    llvm::Value* r   = allow_zero ? b_.CreateICmpULE(pop, b_.getInt32(1))
                                  : b_.CreateICmpEQ(pop, b_.getInt32(1));
    return two_val(r);
}

// $isunknown (LRM 20.9): the union of the x and z classes is exactly the
// unknown plane, so this is one reduction, not a popcount-compare.
Plane Backend::lower_isunknown(Plane a, bool four) {
    a = to_four(a, four);
    llvm::Value* unknown = b_.CreateAnd(may_of(a, true), b_.CreateNot(must_of(a, true)));
    return two_val(b_.CreateICmpNE(unknown, zero(width_of(a, true))));
}

Plane Backend::lower_clog2(Plane a, bool four) {
    const uint32_t w   = width_of(a, four);
    llvm::Value*   val = must_of(a, four); // operand treated as unsigned

    // W - clz(val - 1), computed in a width that holds the count (<= W) and the
    // 32-bit result; ctlz's zero-is-poison flag is false so val == 1 (val-1 == 0)
    // yields clz == W and thus a count of 0.
    const uint32_t cw    = std::max(w, 32u);
    llvm::Value*   vm1   = b_.CreateSub(val, llvm::ConstantInt::get(int_ty(w), 1));
    llvm::Value*   clz   = b_.CreateIntrinsic(llvm::Intrinsic::ctlz, { int_ty(w) }, { vm1, b_.getFalse() });
    llvm::Value*   count = b_.CreateSub(llvm::ConstantInt::get(int_ty(cw), w), cast(clz, cw, false));
    llvm::Value*   is_zero = b_.CreateICmpEQ(val, zero(w));
    llvm::Value*   known   = b_.CreateSelect(is_zero, zero(cw), count);
    llvm::Value*   res32   = cast(known, 32, false);

    // X-propagate: any unknown operand bit -> all-X result (must = 0, may = 1s).
    llvm::Value* unknown = any_unknown(a, four);
    llvm::Value* must    = b_.CreateSelect(unknown, zero(32), res32);
    llvm::Value* may     = b_.CreateSelect(unknown, ones(32), res32);
    return packed(must, may, zero(32));
}

Plane Backend::lower_shift(Inst::Tag tag, Plane a, bool a_four, Plane amt, bool amt_four) {
    const uint32_t w  = width_of(a, a_four);
    const uint32_t aw = width_of(amt, amt_four);

    // 2-state value: one native shift with the same out-of-range handling. An
    // x/z in the (self-determined) amount makes the result x, which collapses
    // to 0 in a 2-state result.
    if (!a_four) {
        const bool     arith = tag == Inst::Tag::Sra;
        const uint32_t cw    = std::max(aw, w);
        llvm::Value*   av    = must_of(amt, amt_four);
        llvm::Value*   oob   = b_.CreateICmpUGE(cast(av, cw, false), llvm::ConstantInt::get(int_ty(cw), w));
        llvm::Value*   safe =
          b_.CreateSelect(oob, llvm::ConstantInt::get(int_ty(w), w == 0 ? 0 : w - 1), cast(av, w, false));
        llvm::Value* r;
        switch (tag) {
            case Inst::Tag::Sll: r = b_.CreateShl(a.mm, safe); break;
            case Inst::Tag::Srl: r = b_.CreateLShr(a.mm, safe); break;
            default:             r = arith ? b_.CreateAShr(a.mm, safe) : b_.CreateLShr(a.mm, safe); break;
        }
        // Logical shifts (and unsigned >>>) zero on out-of-range; arithmetic
        // >>> already yields sign fill from the clamp to w-1.
        if (!arith) {
            r = b_.CreateSelect(oob, zero(w), r);
        }
        return two_val(b_.CreateSelect(any_unknown(amt, amt_four), zero(w), r));
    }

    llvm::Value*   am = must_of(a, a_four);
    llvm::Value*   aM = may_of(a, a_four);

    // Detect a shift amount >= width at the amount's untruncated width. LLVM
    // shift ops are poison once the amount reaches the operand width (LRM
    // §11.4.10 instead defines the result), and truncating the amount to `w`
    // first would alias multiples of 2**w down to 0. Compare in a width that
    // holds both the amount and `w`.
    const uint32_t cw  = std::max(aw, w);
    llvm::Value*   oob = b_.CreateICmpUGE(cast(must_of(amt, amt_four), cw, false),
                                          llvm::ConstantInt::get(int_ty(cw), w));

    // Clamp to w-1 so every LLVM shift below is well-defined; the truncated
    // amount is exact whenever the shift is in range (a value < w fits in w
    // bits), and the out-of-range result is patched in afterwards.
    llvm::Value* sh   = cast(must_of(amt, amt_four), w, false);
    llvm::Value* safe = b_.CreateSelect(oob, llvm::ConstantInt::get(int_ty(w), w == 0 ? 0 : w - 1), sh);

    const bool   arith = tag == Inst::Tag::Sra;
    llvm::Value* must;
    llvm::Value* may;
    llvm::Value* z;
    switch (tag) {
        case Inst::Tag::Sll:
            must = b_.CreateShl(am, safe);
            may  = b_.CreateShl(aM, safe);
            z    = b_.CreateShl(a.z, safe);
            break;
        case Inst::Tag::Srl:
            must = b_.CreateLShr(am, safe);
            may  = b_.CreateLShr(aM, safe);
            z    = b_.CreateLShr(a.z, safe);
            break;
        default: // Sra: arithmetic (signed) replicates the sign and its
                 // unknown-ness; unsigned `>>>` is logical.
            must = arith ? b_.CreateAShr(am, safe) : b_.CreateLShr(am, safe);
            may  = arith ? b_.CreateAShr(aM, safe) : b_.CreateLShr(aM, safe);
            z    = arith ? b_.CreateAShr(a.z, safe) : b_.CreateLShr(a.z, safe);
            break;
    }

    // Out-of-range: logical shifts (and unsigned `>>>`) produce 0. The
    // arithmetic `>>>` already yields all sign bits from the clamp to w-1.
    if (!arith) {
        must = b_.CreateSelect(oob, zero(w), must);
        may  = b_.CreateSelect(oob, zero(w), may);
        z    = b_.CreateSelect(oob, zero(w), z);
    }

    llvm::Value* unknown = any_unknown(amt, amt_four);
    return packed(b_.CreateSelect(unknown, zero(w), must),
                  b_.CreateSelect(unknown, ones(w), may),
                  b_.CreateSelect(unknown, zero(w), z));
}

// Whether lower_agg_eq answers in the 4-state encoding for `type`. A leaf that can
// be x or z does, and so does one the runtime compares (a string, a container, an
// associative array), which hands back a 4-state bit; every other leaf answers
// 2-state. An aggregate's answer is 4-state when any member's is.
bool Backend::agg_eq_four(Ref type) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        for (const auto& f : mod_.pool.struct_fields(t.fields_id)) {
            if (agg_eq_four(f.type)) {
                return true;
            }
        }
        return false;
    }
    switch (t.kind) {
        case Type::Kind::UnpackedArray:
            return agg_eq_four(t.element);
        case Type::Kind::String:
        case Type::Kind::Queue:
        case Type::Kind::DynArray:
        case Type::Kind::Assoc:
            return true;
        default:
            return value_type_of(mod_.pool, type).four_state;
    }
}

// Whole-aggregate `==` (LRM 11.2.2): recursively AND-reduce per-leaf
// logical equality over the member walk. Any definite member mismatch is
// 0, else X if any member is unknown, else 1 — the Land reduction carries
// LRM 11.4.5 X-propagation exactly (docs/LRM_NOTES.md, note 13). The answer is in
// the domain agg_eq_four(type) says.
Plane Backend::lower_agg_eq(const Guarded& lhs, const Guarded& rhs, Ref type) {
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        const auto fields = mod_.pool.struct_fields(t.fields_id);
        Plane      acc{};
        bool       acc_four = false;
        for (uint32_t k = 0; k < fields.size(); ++k) {
            const Plane e = lower_agg_eq(agg_member(lhs, type, k), agg_member(rhs, type, k),
                                         fields[k].type);
            const bool  e_four = agg_eq_four(fields[k].type);
            acc      = k == 0 ? e : lower_logical(Inst::Tag::Land, acc, acc_four, e, e_four);
            acc_four = acc_four || e_four;
        }
        return acc;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        // Element-wise compare AND-reduced with Land (LRM 11.4.5 X-propagation,
        // same reduction as the struct case). Position order is irrelevant to
        // the reduction, so walk 0..count-1.
        const uint32_t count = (t.left >= t.right ? t.left - t.right : t.right - t.left) + 1;
        const bool     four  = agg_eq_four(t.element);
        Plane          acc{};
        for (uint32_t k = 0; k < count; ++k) {
            const Plane e = lower_agg_eq(agg_elem(lhs, type, k), agg_elem(rhs, type, k), t.element);
            acc = k == 0 ? e : lower_logical(Inst::Tag::Land, acc, four, e, four);
        }
        return acc;
    }
    if (t.kind == Type::Kind::String) {
        llvm::Value* c = b_.CreateCall(
          str_cmp_fn(), { lv_string_ptr(lhs, StringUse::Read), lv_string_ptr(rhs, StringUse::Read) });
        llvm::Value* bit = b_.CreateICmpEQ(c, b_.getInt32(0));
        return bit_plane(bit, bit);
    }
    if (t.kind == Type::Kind::Queue || t.kind == Type::Kind::DynArray) {
        const DynElem e = dynarr_elem(type);
        if (e.is_agg || e.is_handle || e.width > 64) {
            // The runtime comparator reads one element word from a flat
            // descriptor, which an aggregate / nested-container element does not
            // have and a wider-than-a-word element does not fit, so the walk
            // happens here: sizes must match, then each element pair compares with
            // this same recursion (which is also what makes a queue of queues
            // work).
            return emit_container_eq_loop(lhs, rhs, type, e);
        }
        // A queue / dynamic-array leaf of scalar elements compares element-wise
        // at runtime with §11.4.5 x-propagation; the runtime tristate (0 unequal,
        // 1 equal, 2 ambiguous) maps to a 1-bit 4-state plane (may = ts != 0,
        // must = ts == 1, so 2 -> must=0/may=1 = x).
        const ContainerFmt cf = container_fmt(type);
        llvm::Value*       ts   = b_.CreateCall(container_eq_fn(),
                                                { lv_handle_ptr(lhs, HandleUse::Read),
                                                  lv_handle_ptr(rhs, HandleUse::Read),
                                                  b_.getInt32(cf.is_queue),
                                                  b_.getInt32(cf.kind),
                                                  b_.getInt32(cf.width),
                                                  b_.getInt32(cf.is_signed),
                                                  b_.getInt32(cf.four),
                                                  b_.getInt32(cf.has_z),
                                                  b_.getInt32(cf.z_off),
                                                  b_.getInt64(cf.stride) });
        llvm::Value* may  = b_.CreateICmpNE(ts, b_.getInt8(0));
        llvm::Value* must = b_.CreateICmpEQ(ts, b_.getInt8(1));
        return bit_plane(must, may);
    }
    if (t.kind == Type::Kind::Assoc) {
        // LRM 11.4.5 / 7.9 (P4a): equal iff the same set of (key, value)
        // pairs. Reuses the P3 assoc-key-leaf canonical serializer (count ||
        // sorted (key, value) pairs) on each whole operand -- the same
        // property that makes that encoding "canonical" (two equal-content
        // maps produce identical bytes) is exactly what a byte compare here
        // needs. Bit-exact, so this answers === directly; the frontend
        // refuses plain == for a 4-state-capable value element, where the
        // X-propagating answer can differ from a flat byte compare.
        //
        // Both spans build into the SAME rt_keybuf_* region back to back, so
        // only the FINAL span (after both are written) is read -- an
        // intervening rt_keybuf_append can reallocate the buffer, which
        // would dangle a pointer captured mid-build; the byte offsets
        // (`mark0`/`mid`/`end`, plain u32s) stay valid regardless.
        llvm::Value* mark0     = b_.CreateCall(keybuf_begin_fn(), {});
        llvm::Value* xz_slot   = entry_alloca(b_.getInt1Ty(), "aeq.anyx");
        b_.CreateStore(b_.getInt1(false), xz_slot);
        emit_variable_agg_key_bytes(type, lhs, xz_slot, /*is_signed=*/false);
        llvm::Value* mid = b_.CreateCall(keybuf_begin_fn(), {});
        emit_variable_agg_key_bytes(type, rhs, xz_slot, /*is_signed=*/false);
        llvm::Value* end = b_.CreateCall(keybuf_begin_fn(), {});
        llvm::Value* ptr_slot = entry_alloca(raw_ptr_ty(), "aeq.ptr");
        llvm::Value* len_slot = entry_alloca(b_.getInt32Ty(), "aeq.len");
        b_.CreateCall(keybuf_span_fn(), { mark0, ptr_slot, len_slot });
        llvm::Value* aptr = b_.CreateLoad(raw_ptr_ty(), ptr_slot);
        llvm::Value* alen = b_.CreateSub(mid, mark0);
        llvm::Value* blen = b_.CreateSub(end, mid);
        llvm::Value* bptr = b_.CreateInBoundsGEP(b_.getInt8Ty(), aptr, alen);
        llvm::Value* eqb  = b_.CreateCall(key_span_eq_fn(), { aptr, alen, bptr, blen });
        b_.CreateCall(keybuf_end_fn(), { mark0 });
        llvm::Value* bit = b_.CreateICmpNE(eqb, b_.getInt8(0));
        return bit_plane(bit, bit);
    }
    const ValueType vt = value_type_of(mod_.pool, type);
    // A leaf reached through a deferred associative-array element (`a[k] == x`
    // over an aggregate value) resolves its map slot here -- lower_agg_eq
    // reads leaves inline, bypassing the Load dispatch. An absent key reads
    // the leaf default (load_guarded's invalid path).
    Plane pa = load_guarded(lhs.is_assoc ? assoc_elem_lvalue(lhs, /*for_write=*/false) : lhs);
    Plane pb = load_guarded(rhs.is_assoc ? assoc_elem_lvalue(rhs, /*for_write=*/false) : rhs);
    if (vt.is_real) {
        // A real leaf needs the FLOAT compare. `lower_compare` is the integer
        // one: handed a real plane it read the `double` bit pattern as an
        // integer image and walked planes that a real plane does not carry,
        // which segfaulted outright on `struct { real r; string s; }`. Reals
        // carry no x/z, so FEq's definite 1-bit result needs none of
        // lower_compare's unknown-plane machinery; this is the same helper the
        // scalar `==` reaches through Inst::Tag::FEq.
        return lower_real_compare(Inst::Tag::FEq, real_plane(planes_to_real(pa, vt.width)),
                                  real_plane(planes_to_real(pb, vt.width)));
    }
    // Each leaf was read from its own storage, the native slot of its type.
    return lower_compare(Inst::Tag::Eq, pa, pb, vt.four_state);
}

Plane Backend::lower_compare(Inst::Tag tag, Plane a, Plane b, bool four) {
    const auto predicate = [&] {
        switch (tag) {
            case Inst::Tag::Eq:
                return llvm::CmpInst::ICMP_EQ;
            case Inst::Tag::Ne:
                return llvm::CmpInst::ICMP_NE;
            case Inst::Tag::ULt:
                return llvm::CmpInst::ICMP_ULT;
            case Inst::Tag::ULe:
                return llvm::CmpInst::ICMP_ULE;
            case Inst::Tag::UGt:
                return llvm::CmpInst::ICMP_UGT;
            case Inst::Tag::UGe:
                return llvm::CmpInst::ICMP_UGE;
            case Inst::Tag::SLt:
                return llvm::CmpInst::ICMP_SLT;
            case Inst::Tag::SLe:
                return llvm::CmpInst::ICMP_SLE;
            case Inst::Tag::SGt:
                return llvm::CmpInst::ICMP_SGT;
            default:
                return llvm::CmpInst::ICMP_SGE;
        }
    };
    // 2-state operands carry no x or z, so the result is a definite bit from one
    // native compare. The IR has one domain for both operands (ir::verify:
    // operand-domain), and a 4-state pair is the packed encoding below.
    if (!four) {
        return two_val(b_.CreateICmp(predicate(), a.mm, b.mm));
    }

    // Equality keeps a branchless mask form (and a width-1 LUT). LRM 11.4.5:
    // the result is X only if unknown bits make the relation AMBIGUOUS. A bit
    // position where both operands are known and differ decides it outright
    // (== is 0, != is 1) no matter what the x/z bits are; only "no definite
    // difference but some x/z bit" yields X. Unknown bits are exactly
    // must != may (z included), so with 2-state operands `unk` is the zero
    // constant and everything below folds to a single native icmp.
    if (tag == Inst::Tag::Eq || tag == Inst::Tag::Ne) {
        if (width_of(a, four) == 1) {
            // One bit position: any x/z operand bit is ambiguous, which is
            // exactly the LUT's "either X -> X" rule.
            return single_bit_lut(tag == Inst::Tag::Eq ? EQ1_LUT : NE1_LUT, a, b);
        }
        const uint32_t w    = width_of(a, four);
        llvm::Value*   am   = must_of(a, four);
        llvm::Value*   bm   = must_of(b, four);
        llvm::Value*   unk  = b_.CreateOr(b_.CreateXor(am, may_of(a, four)), b_.CreateXor(bm, may_of(b, four)));
        llvm::Value*   diff = b_.CreateICmpNE(b_.CreateAnd(b_.CreateXor(am, bm), b_.CreateNot(unk)), zero(w));
        llvm::Value*   ambiguous = b_.CreateAnd(b_.CreateNot(diff), b_.CreateICmpNE(unk, zero(w)));
        // diff -> definite 0/1; else ambiguous -> X; else all bits known
        // equal -> definite 1/0.
        if (tag == Inst::Tag::Eq) {
            llvm::Value* eq = b_.CreateNot(diff);
            return bit_plane(b_.CreateAnd(eq, b_.CreateNot(ambiguous)), eq);
        }
        return bit_plane(diff, b_.CreateOr(diff, ambiguous));
    }

    // Ordered relationals: any x/z yields X, exactly like arithmetic, so guard
    // on it. The hot block is one native compare on the data (must) bits; the
    // cold block is the all-X word (must 0, may 1).
    //
    // NOTE: Unlike ==/!=, this pessimism is normative, not a shortcut. LRM
    // 11.4.4: "If either operand of a relational operator contains an
    // unknown (x) or high-impedance (z) value, then the result shall be
    // 1'bx" — even when known high bits alone would decide the relation
    // (iverilog agrees). Do not "sharpen" this path.
    const llvm::CmpInst::Predicate pred = predicate();
    llvm::Value* unknown = b_.CreateOr(any_unknown(a, four), any_unknown(b, four));
    return branchy_bit(
      unknown, [&] { return llvm::ConstantInt::get(int_ty(2), 0b10); },
      [&] { return b_.CreateICmp(pred, must_of(a, four), must_of(b, four)); });
}

// -- Case-equality (SV `case`/`casez`/`casex`) -> definite 1-bit. --
//
// Unlike `lower_compare`, the result is always known (must == may): the case
// statement compares 4-state planes bit-exactly rather than propagating X.
//   CaseEq  (===): every bit of must/may/z must be equal.
//   CasezEq:  z bits in either operand are don't-care (mask = z_a | z_b).
//   CasexEq:  x and z bits in either operand are don't-care
//             (mask = unknown_a | unknown_b, since both x and z have must!=may).
Plane Backend::lower_case_compare(Inst::Tag tag, Plane a, Plane b, bool four) {
    assert(width_of(a, four) == width_of(b, four) && "case-compare operands share a width (ir::verify: operand-width)");
    // 2-state operands carry no x or z, so every case form is a plain ==.
    if (!four) {
        return two_val(b_.CreateICmpEQ(a.mm, b.mm));
    }

    llvm::Value* eq;
    if (tag == Inst::Tag::CaseEq) {
        // === : bit-exact equality. The packed mm word carries both the must
        // and may planes, so a single icmp on the word covers them at once;
        // the z plane is compared alongside. One icmp per plane, no unpack.
        eq = b_.CreateAnd(b_.CreateICmpEQ(a.mm, b.mm), b_.CreateICmpEQ(a.z, b.z));
    } else {
        // casez/casex mask out don't-care bits, so they need the planes split.
        llvm::Value* am   = must_of(a, four);
        llvm::Value* aM   = may_of(a, four);
        llvm::Value* bm   = must_of(b, four);
        llvm::Value* bM   = may_of(b, four);
        llvm::Value* dc   = tag == Inst::Tag::CasezEq
                              ? b_.CreateOr(a.z, b.z)
                              : b_.CreateOr(b_.CreateXor(am, aM), b_.CreateXor(bm, bM));
        llvm::Value* keep = b_.CreateNot(dc);
        eq                = b_.CreateAnd(
          b_.CreateICmpEQ(b_.CreateAnd(am, keep), b_.CreateAnd(bm, keep)),
          b_.CreateICmpEQ(b_.CreateAnd(aM, keep), b_.CreateAnd(bM, keep)));
    }
    return two_val(eq);
}

// Wildcard equality `==?`. LRM 1800-2023 §11.4.6: x/z in the RIGHT operand are
// wildcards (that bit position is not compared); the remaining positions are
// compared "as for the logical equality" operator, i.e. with 11.4.5's
// ambiguity rule. Masking both operands to the kept (non-wildcard) bits and
// running `==` gives exactly that: the right is known on kept bits so only a
// left x/z can make a kept position unknown, and a definite mismatch on any
// kept position still decides the result.
// `inside` (LRM 11.4.13): OR-reduce the wildcard-eq singular members and
// the >=/<= range members. lower_logical carries the LRM 11.4.5
// X-propagation of the reduction.
Plane Backend::lower_inside_set(Index i) {
    const auto& p    = ir_->payload(i).op_extra;
    const auto  info = ir_->extra_data<InsideSetInfo>(p.extra);
    const Plane sel  = value_of(p.op);
    const bool  four = type_of(p.op).four_state;
    const bool  sign = info.ranges_signed != 0;

    std::optional<Plane> acc;
    const auto add = [&](Plane pred) {
        acc = acc ? lower_logical(Inst::Tag::Lor, *acc, four, pred, four) : pred;
    };
    for (const Index v : ir_->region(info.values)) {
        add(lower_wildeq(sel, value_of(v), four));
    }
    const std::span<const Index> rngs = ir_->region(info.ranges);
    for (size_t k = 0; k + 1 < rngs.size(); k += 2) {
        const Plane ge = lower_compare(sign ? Inst::Tag::SGe : Inst::Tag::UGe, sel, value_of(rngs[k]), four);
        const Plane le = lower_compare(sign ? Inst::Tag::SLe : Inst::Tag::ULe, sel, value_of(rngs[k + 1]), four);
        add(lower_logical(Inst::Tag::Land, ge, four, le, four));
    }
    return *acc;
}

Plane Backend::lower_wildeq(Plane a, Plane b, bool four) {
    assert(width_of(a, four) == width_of(b, four) && "wildcard-equality operands share a width (ir::verify: operand-width)");
    const uint32_t w = width_of(a, four);
    // 2-state operands have no wildcard (x/z) bits, so ==? is a plain ==.
    if (!four) {
        return two_val(b_.CreateICmpEQ(a.mm, b.mm));
    }
    auto*          wide  = int_ty(2 * w);
    llvm::Value*   unkb  = b_.CreateXor(must_of(b, four), may_of(b, four)); // x/z bits of b
    llvm::Value*   keep  = b_.CreateNot(unkb);
    llvm::Value*   keepW = b_.CreateOr(b_.CreateZExt(keep, wide),
                                       b_.CreateShl(b_.CreateZExt(keep, wide), w));
    Plane ma = { b_.CreateAnd(a.mm, keepW), b_.CreateAnd(a.z, keep) };
    Plane mb = { b_.CreateAnd(b.mm, keepW), b_.CreateAnd(b.z, keep) };
    return lower_compare(Inst::Tag::Eq, ma, mb, true);
}

// The truth of a 4-state operand: callers lift a 2-state one first.
Backend::Truth Backend::truth_of(Plane a) {
    const uint32_t w = width_of(a, true);
    llvm::Value*   t = b_.CreateICmpNE(must_of(a, true), zero(w));
    llvm::Value*   f = b_.CreateICmpEQ(may_of(a, true), zero(w));
    return { t, f };
}

// i1: whether a 2-state value is nonzero, its truth in a logical operator.
llvm::Value* Backend::nonzero(Plane a) {
    return width_of(a, false) == 1 ? a.mm : b_.CreateICmpNE(a.mm, zero(width_of(a, false)));
}

Plane Backend::lower_logical(Inst::Tag tag, Plane a, bool a_four, Plane b, bool b_four) {
    // 2-state operands carry no x or z: each truth is "nonzero" and the result is
    // a definite bit.
    if (!a_four && !b_four) {
        llvm::Value* at = nonzero(a);
        llvm::Value* bt = nonzero(b);
        return two_val(tag == Inst::Tag::Land ? b_.CreateAnd(at, bt) : b_.CreateOr(at, bt));
    }
    // A 4-state result. The operands are self-determined, so one can be 2-state
    // next to a 4-state one; lift it into the packed encoding.
    a = to_four(a, a_four);
    b = to_four(b, b_four);

    // At width 1 the truth of each operand is the bit itself, so &&/|| are the
    // monotone bitwise &/| — one packed op, no truth reduction. It also degrades
    // straight to a plain &/| once the may plane is elided, unlike a LUT.
    if (width_of(a, true) == 1 && width_of(b, true) == 1) {
        llvm::Value* mm =
          tag == Inst::Tag::Land ? b_.CreateAnd(a.mm, b.mm) : b_.CreateOr(a.mm, b.mm);
        return { mm, zero(1) };
    }

    // Multi-bit: with no x/z each operand's truth is just "nonzero", so &&/||
    // are a plain boolean on the data bits. An x/z is rarer and can still be
    // dominated (0 && x = 0), so the cold block keeps the full 3-valued logic.
    const uint32_t wa      = width_of(a, true);
    const uint32_t wb      = width_of(b, true);
    llvm::Value*   unknown = b_.CreateOr(any_unknown(a, true), any_unknown(b, true));
    return branchy_bit(
      unknown,
      [&] {
          const Truth ta = truth_of(a);
          const Truth tb = truth_of(b);
          return tag == Inst::Tag::Land
                   ? bit_plane(b_.CreateAnd(ta.t, tb.t), b_.CreateNot(b_.CreateOr(ta.f, tb.f))).mm
                   : bit_plane(b_.CreateOr(ta.t, tb.t), b_.CreateNot(b_.CreateAnd(ta.f, tb.f))).mm;
      },
      [&] {
          llvm::Value* at = b_.CreateICmpNE(must_of(a, true), zero(wa));
          llvm::Value* bt = b_.CreateICmpNE(must_of(b, true), zero(wb));
          return tag == Inst::Tag::Land ? b_.CreateAnd(at, bt) : b_.CreateOr(at, bt);
      }, 4);
}

Plane Backend::lower_lnot(Plane a, bool four) {
    // 2-state operand: !a is a == 0, a definite bit.
    if (!four) {
        return two_val(b_.CreateNot(nonzero(a)));
    }
    // At width 1, !a is the same operation as ~a (negate the single truth bit),
    // so reuse the bnot plane swap+complement — cheaper than a truth pair, and
    // already optimal (one not + one rotate), so no LUT is warranted.
    if (width_of(a, four) == 1) {
        return lower_bnot(a, four);
    }
    const Truth t = truth_of(a);
    // true -> 0, false -> 1, x -> x: must = was-false, may = not was-true.
    return bit_plane(t.f, b_.CreateNot(t.t));
}

// Logical implication a -> b (LRM 11.4.7). Reached only on the
// not-short-circuited path -- lower_short_circuit already skips lowering
// b entirely when a is definitely false (LRM 11.3.5), so by the time this
// runs both operands are real values needing only the combine. Direct
// truth table of (!a || b) without materializing an intermediate Lnot:
// definitely true when a is definitely false OR b is definitely true
// (either half of the OR is settled); definitely false only when a is
// definitely true AND b is definitely false; x otherwise.
Plane Backend::lower_limplies(Plane a, bool a_four, Plane b, bool b_four) {
    if (!a_four && !b_four) {
        return two_val(b_.CreateOr(b_.CreateNot(nonzero(a)), nonzero(b)));
    }
    a = to_four(a, a_four);
    b = to_four(b, b_four);
    const Truth ta = truth_of(a);
    const Truth tb = truth_of(b);
    llvm::Value* t = b_.CreateOr(ta.f, tb.t);
    llvm::Value* f = b_.CreateAnd(ta.t, tb.f);
    return bit_plane(t, b_.CreateNot(f));
}

// Logical equivalence a <-> b (LRM 11.4.7). Unlike && / || / ->, LRM
// 11.3.5 does not list <-> as short-circuiting, so the frontend always
// lowers both operands (lower_binary) before this runs. No domination
// shortcut exists either: definitely true when both operands share the
// same definite truth, definitely false when both are definite but
// differ, x whenever either operand is itself ambiguous (an ambiguous
// operand's two possible resolutions give different equivalence answers).
Plane Backend::lower_lequiv(Plane a, bool a_four, Plane b, bool b_four) {
    if (!a_four && !b_four) {
        return two_val(b_.CreateICmpEQ(nonzero(a), nonzero(b)));
    }
    a = to_four(a, a_four);
    b = to_four(b, b_four);
    const Truth ta = truth_of(a);
    const Truth tb = truth_of(b);
    llvm::Value* t = b_.CreateOr(b_.CreateAnd(ta.t, tb.t), b_.CreateAnd(ta.f, tb.f));
    llvm::Value* f = b_.CreateOr(b_.CreateAnd(ta.t, tb.f), b_.CreateAnd(ta.f, tb.t));
    return bit_plane(t, b_.CreateNot(f));
}

Plane Backend::lower_select(Plane cond, bool cond_four, Plane a, Plane b, bool four) {
    // The arms share one domain: the frontend converts both to the conditional's
    // type (LRM 11.4.11; ir::verify: select-arm-domain).
    // 2-state arms: a native select. A 4-state condition may be x (LRM
    // 1800-2023 11.4.11: bitwise merge, x where the arms disagree); in a
    // 2-state result that x collapses to 0, which is exactly `a & b`.
    if (!four) {
        llvm::Value* ct  = b_.CreateICmpNE(must_of(cond, cond_four), zero(1));
        llvm::Value* sel = b_.CreateSelect(ct, a.mm, b.mm);
        if (!cond_four) {
            return two_val(sel);
        }
        llvm::Value* known = b_.CreateICmpEQ(must_of(cond, cond_four), may_of(cond, cond_four));
        return two_val(b_.CreateSelect(known, sel, b_.CreateAnd(a.mm, b.mm)));
    }
    const uint32_t w          = width_of(a, four);
    llvm::Value*   cond_known = b_.CreateICmpEQ(must_of(cond, cond_four), may_of(cond, cond_four));
    llvm::Value*   cond_true  = b_.CreateICmpNE(must_of(cond, cond_four), zero(1));

    llvm::Value* sel_mm = b_.CreateSelect(cond_true, a.mm, b.mm);
    llvm::Value* sel_z  = b_.CreateSelect(cond_true, a.z, b.z);

    // Unknown condition: interval hull per bit. Low half (must) ANDs, high half
    // (may) ORs; a low-bit mask keeps each half's result.
    llvm::Value* lowmask = llvm::ConstantInt::get(ctx_, llvm::APInt::getLowBitsSet(2 * w, w));
    llvm::Value* merge   = b_.CreateOr(b_.CreateAnd(b_.CreateAnd(a.mm, b.mm), lowmask),
                                       b_.CreateAnd(b_.CreateOr(a.mm, b.mm), b_.CreateNot(lowmask)));

    return { b_.CreateSelect(cond_known, sel_mm, merge), b_.CreateSelect(cond_known, sel_z, zero(w)) };
}

// -- Concatenation: runs of a word, joined as independent terms --
//
// The result is the OR of its operands, each shifted to a constant offset of it (LRM
// 11.4.12). It is built a plane at a time (the value, or the must and may halves of a
// 4-state value, and the z plane) out of runs: the longest stretches of adjacent operands
// that fit a machine word together. The operands of a run chain through one accumulator
// the width of the run, a native shift and OR each, and the runs are joined pairwise as a
// balanced tree of constant shifts, so no join reads more than the two runs under it.
//
// The alternative is one accumulator the width of the result, shifted by each operand's
// width before the next is OR'd in: an operation of W bits for every operand, which took
// time quadratic in W to compile. Sixteen concatenations of 512 one-bit 4-state operands
// took 224 G instructions to compile that way and 14 G as runs; of 256 2-state operands,
// 21 G and 3.4 G. At a word or less the accumulator is the run, and nothing is lost. A
// term per operand, each shifted by its own offset, was measured as well and is worse:
// the optimizer rewrites every one (tests/perf timers, 16 concatenations of 32 one-bit
// 4-state operands, +6.6% instructions). What does pay inside a run is to join adjacent
// operands in pairs before they join the chain: a pair is built at the narrow width of its
// operands, and the chain has half as many steps (timers: -3%).

namespace {

// The widest run: one machine word.
constexpr uint32_t concat_run_bits = 64;

// A piece of a plane under construction: `w` bits held in `v`, an integer of exactly that
// width, or all zero when `v` is null. A plane that is zero, as z is of 2-state operands,
// costs nothing.
struct Piece {
    llvm::Value* v = nullptr;
    uint32_t     w = 0;
};

// The three planes of an operand, or of a pair of them.
struct Pieces {
    Piece must;
    Piece may;
    Piece z;
};

Piece piece_of(llvm::Value* v, uint32_t w) {
    const auto* c = llvm::dyn_cast<llvm::ConstantInt>(v);
    return c != nullptr && c->isZero() ? Piece{ nullptr, w } : Piece{ v, w };
}

llvm::Value* widen(llvm::IRBuilder<>& b, llvm::Value* v, uint32_t to) {
    assert(v->getType()->getIntegerBitWidth() <= to);
    return v->getType()->getIntegerBitWidth() == to ? v : b.CreateZExt(v, b.getIntNTy(to));
}

// `hi` above `lo`, as one piece. The shifted piece cannot overflow and the two do not
// overlap, which the optimizer would otherwise have to prove.
Piece join_pieces(llvm::IRBuilder<>& b, Piece hi, Piece lo) {
    const uint32_t w = hi.w + lo.w;
    if (hi.v == nullptr) {
        return { lo.v != nullptr ? widen(b, lo.v, w) : nullptr, w };
    }
    llvm::Value* top = b.CreateShl(widen(b, hi.v, w), lo.w, "", /*HasNUW=*/true);
    return { lo.v != nullptr ? b.CreateOr(top, widen(b, lo.v, w), "", /*IsDisjoint=*/true) : top, w };
}

// One plane of a concatenation, as its runs arrive in order, most significant first.
class ConcatPlane {
public:
    explicit ConcatPlane(llvm::IRBuilder<>& b)
      : b_(b) {}

    // Starts a run of `bits` bits.
    void open(uint32_t bits) {
        run_      = nullptr;
        run_bits_ = bits;
    }

    // Appends `p` to the run, below what it holds so far.
    void append(Piece p) {
        if (run_ != nullptr) {
            run_ = b_.CreateShl(run_, p.w, "", /*HasNUW=*/true);
        }
        if (p.v != nullptr) {
            llvm::Value* low = widen(b_, p.v, run_bits_);
            run_             = run_ != nullptr ? b_.CreateOr(run_, low, "", /*IsDisjoint=*/true) : low;
        }
    }

    // Ends the run and joins it to the runs before it. Two of one rank, a run being rank
    // 0, make one of the next, as a binary counter carries, which keeps the joins a
    // balanced tree and built as soon as their operands are.
    void close() {
        assert(depth_ < joined_.size());
        joined_[depth_] = Piece{ run_, run_bits_ };
        rank_[depth_++] = 0;
        while (depth_ >= 2 && rank_[depth_ - 1] == rank_[depth_ - 2]) {
            --depth_;
            joined_[depth_ - 1] = join_pieces(b_, joined_[depth_ - 1], joined_[depth_]);
            ++rank_[depth_ - 1];
        }
    }

    // The plane: what is left of the tree, joined smallest first. Null when it is all zero.
    llvm::Value* finish() {
        while (depth_ >= 2) {
            --depth_;
            joined_[depth_ - 1] = join_pieces(b_, joined_[depth_ - 1], joined_[depth_]);
        }
        return depth_ == 1 ? joined_[0].v : nullptr;
    }

private:
    llvm::IRBuilder<>& b_;
    llvm::Value*       run_      = nullptr;
    uint32_t           run_bits_ = 0;
    // Ranks fall strictly down the stack, so a plane of up to 2^32 runs needs 33 entries.
    std::array<Piece, 33>   joined_{};
    std::array<uint8_t, 33> rank_{};
    size_t                  depth_ = 0;
};

} // namespace

Plane Backend::lower_concat(Index i) {
    const uint32_t       w    = type_of(i).width;
    const bool           four = type_of(i).four_state;
    std::array<Index, 4> scratch;
    const auto           parts = ir_->operands(i, scratch);
    assert(!parts.empty());

    // An operand of no bits, {0{x}}, takes no part. With one left the result is that operand.
    size_t live = 0;
    Index  only = parts.front();
    for (Index part : parts) {
        if (type_of(part).width != 0) {
            only = part;
            ++live;
        }
    }
    if (live == 1) {
        assert(type_of(only).width == w);
        return four ? to_four(value_of(only), type_of(only).four_state) : value_of(only);
    }

    const auto pieces = [&](Index part) {
        const Plane    pv = value_of(part);
        const bool     pf = type_of(part).four_state;
        const uint32_t pw = type_of(part).width;
        return Pieces{ piece_of(must_of(pv, pf), pw),
                       four ? piece_of(may_of(pv, pf), pw) : Piece{},
                       four ? piece_of(z_of(pv, pf), pw) : Piece{} };
    };

    ConcatPlane must(b_);
    ConcatPlane may(b_);
    ConcatPlane z(b_);
    uint32_t    placed = 0;
    for (size_t at = 0; at < parts.size();) {
        // The run from here: operands up to a word in all. One that is wider is a run alone.
        std::array<Index, concat_run_bits> run;
        size_t                             n    = 0;
        uint32_t                           bits = 0;
        for (; at < parts.size(); ++at) {
            const uint32_t pw = type_of(parts[at]).width;
            if (pw == 0) {
                continue;
            }
            if (n != 0 && bits + pw > concat_run_bits) {
                break;
            }
            run[n++] = parts[at];
            bits += pw;
        }
        if (n == 0) {
            break;
        }
        must.open(bits);
        may.open(bits);
        z.open(bits);
        // Adjacent operands join in pairs before they join the chain.
        for (size_t k = 0; k < n; k += 2) {
            Pieces p = pieces(run[k]);
            if (k + 1 < n) {
                const Pieces q = pieces(run[k + 1]);
                p = { join_pieces(b_, p.must, q.must), join_pieces(b_, p.may, q.may), join_pieces(b_, p.z, q.z) };
            }
            must.append(p.must);
            may.append(p.may);
            z.append(p.z);
        }
        must.close();
        may.close();
        z.close();
        placed += bits;
    }
    assert(placed == w);

    llvm::Value* mv = must.finish();
    if (!four) {
        return two_val(mv != nullptr ? mv : zero(w));
    }
    llvm::Value* av = may.finish();
    llvm::Value* zv = z.finish();
    return packed(mv != nullptr ? mv : zero(w), av != nullptr ? av : zero(w), zv != nullptr ? zv : zero(w));
}

// -- Replication and block reversal: independent terms --
//
// Each result is the OR of terms, pieces of the operand shifted to constant offsets of
// the result, so no term reads another. The obvious alternative, an accumulator shifted
// by each piece's width before the next piece is OR'd in, is a chain of W-bit
// operations as long as there are pieces: W of them for a bit reversal, which took
// time quadratic in W to compile (79 s for 4096 bits). Where a piece pattern has an
// instruction of its own (bit reverse, byte swap, a sign extension, a multiply by a
// repeating constant) that is what is generated.

// The bytes of `v` in reverse order. llvm.bswap takes a whole number of 16-bit words, so
// an odd count of bytes goes in with a zero byte on top and comes back shifted down.
llvm::Value* Backend::byte_reverse(llvm::Value* v, uint32_t w) {
    assert(w % 8 == 0 && bits_of(v) == w);
    const uint32_t padded  = (w + 15) / 16 * 16;
    llvm::Value*   swapped = b_.CreateUnaryIntrinsic(llvm::Intrinsic::bswap, cast(v, padded, false));
    return padded == w ? swapped : cast(b_.CreateLShr(swapped, padded - w), w, false);
}

// {<<S{x}}: reverse the order of the operand's S-bit blocks (LRM 11.4.14.2), sliced
// from the LSB; a final partial block keeps its own width, and block 0 lands at the MSB.
// Applied to each plane independently, as a pure bit permutation. One-bit blocks are
// llvm.bitreverse, eight-bit blocks of whole bytes llvm.bswap; any other size is one
// term per block.
llvm::Value* Backend::reverse_blocks(llvm::Value* v, uint32_t w, uint32_t slice) {
    assert(slice > 0 && bits_of(v) == w);
    if (slice >= w) {
        return v; // A single block.
    }
    if (slice == 1) {
        return b_.CreateUnaryIntrinsic(llvm::Intrinsic::bitreverse, v);
    }
    if (slice == 8 && w % 8 == 0) {
        return byte_reverse(v, w);
    }
    // The block moves from [lo, lo + bw) to [offset, offset + bw) by one shift, and a mask
    // drops the bits that came along from the other blocks. The first and last block's
    // masks are redundant and instcombine removes them, which leaves two blocks as the
    // rotate they are.
    llvm::Value* acc    = nullptr;
    uint32_t     offset = w;
    for (uint32_t lo = 0; lo < w; lo += slice) {
        const uint32_t bw = std::min(slice, w - lo);
        offset -= bw;
        llvm::Value* moved = v;
        if (offset > lo) {
            moved = b_.CreateShl(v, offset - lo);
        } else if (offset < lo) {
            moved = b_.CreateLShr(v, lo - offset);
        }
        llvm::Value* term = b_.CreateAnd(moved, llvm::ConstantInt::get(ctx_, llvm::APInt::getBitsSet(w, offset, offset + bw)));
        acc               = acc != nullptr ? b_.CreateOr(acc, term) : term;
    }
    assert(offset == 0);
    return acc;
}

Plane Backend::lower_stream_reverse(Plane v, bool four, uint32_t slice) {
    const uint32_t w = width_of(v, four);
    if (!four) {
        return two_val(reverse_blocks(v.mm, w, slice));
    }
    return packed(reverse_blocks(must_of(v, four), w, slice), reverse_blocks(may_of(v, four), w, slice),
                  reverse_blocks(z_of(v, four), w, slice));
}

// `count` copies of `v`, a `pw`-bit value, as one iW value of W = pw * count bits (LRM
// 11.4.12.1). A bit replicated is a sign extension. A part of up to a word is one
// multiply by a 1 at the start of each copy: each copy of `v` lands in a field of its
// own, so no carry crosses one, and with a constant and one operand of a single word LLVM
// needs a word multiply per word of the result. A wider part would multiply every one of
// its words by every word of the constant, so the copies double instead: after the step
// that shifts by `have` copies there are 2 * have, and those shifted past W fall off the
// end, which makes the last step right for a count that is not a power of two. That is
// ceil(log2 count) steps, where a chain that adds one copy at a time takes count.
llvm::Value* Backend::replicate(llvm::Value* v, uint32_t pw, uint32_t count) {
    assert(count > 0 && bits_of(v) == pw);
    const uint32_t w = pw * count;
    if (count == 1) {
        return v;
    }
    if (pw == 1) {
        return b_.CreateSExt(v, int_ty(w));
    }
    if (pw <= 64) {
        llvm::APInt copies(w, 0);
        for (uint32_t c = 0; c < count; ++c) {
            copies.setBit(c * pw);
        }
        return b_.CreateMul(cast(v, w, false), llvm::ConstantInt::get(ctx_, copies));
    }
    llvm::Value* r = cast(v, w, false);
    for (uint32_t have = 1; have < count; have *= 2) {
        r = b_.CreateOr(r, b_.CreateShl(r, have * pw));
    }
    return r;
}

// {n{x}}: every plane of a 4-state operand replicates alike.
Plane Backend::lower_repl(Plane v, bool four, uint32_t part_width, uint32_t count) {
    // TODO: a zero replication count ({0{x}}) should yield a 0-width value; the
    // one-bit zero returned here (int_ty(0) is widened to i1) leaks one bit. A
    // concatenation skips it by the operand's type width, which is 0.
    if (part_width * count == 0) {
        return four ? packed(zero(0), zero(0), zero(0)) : two_val(zero(0));
    }
    if (!four) {
        return two_val(replicate(v.mm, part_width, count));
    }
    return packed(replicate(must_of(v, four), part_width, count), replicate(may_of(v, four), part_width, count),
                  replicate(z_of(v, four), part_width, count));
}

} // namespace clotho::ir::backend
