
#include "ir/llvm/BodyEmitter.h"

namespace clotho::ir::backend {

llvm::Value* BodyEmitter::merge_bits(llvm::Value* old,
                                 llvm::Value* ins,
                                 llvm::Value* off,
                                 llvm::Value* mask,
                                 llvm::Value* nmask) {
    llvm::Value* shifted = b_.CreateAnd(b_.CreateShl(ins, off), mask);
    return b_.CreateOr(b_.CreateAnd(old, nmask), shifted);
}

// Poison-free (n >= W yields all ones).
llvm::Value* BodyEmitter::low_ones(uint32_t W, llvm::Value* n) {
    llvm::Value* ge   = b_.CreateICmpUGE(n, b_.getInt32(W));
    llvm::Value* safe = cast(b_.CreateSelect(ge, b_.getInt32(0), n), W, false);
    llvm::Value* one  = llvm::ConstantInt::get(int_ty(W), 1);
    llvm::Value* m    = b_.CreateSub(b_.CreateShl(one, safe), one);
    return b_.CreateSelect(ge, ones(W), m);
}

llvm::Value* BodyEmitter::range_bits(uint32_t W, llvm::Value* lo, llvm::Value* hi) {
    return b_.CreateAnd(low_ones(W, hi), b_.CreateNot(low_ones(W, lo)));
}

// Poison-free and saturating: |s| >= W yields 0.
llvm::Value* BodyEmitter::align_shl(llvm::Value* v, llvm::Value* s, uint32_t W) {
    auto*        st   = s->getType();
    llvm::Value* neg  = b_.CreateICmpSLT(s, llvm::ConstantInt::get(st, 0));
    llvm::Value* amt  = b_.CreateSelect(neg, b_.CreateNeg(s), s);
    llvm::Value* ovf  = b_.CreateICmpUGE(amt, llvm::ConstantInt::get(st, W));
    llvm::Value* samt = cast(b_.CreateSelect(ovf, llvm::ConstantInt::get(st, 0), amt), W, false);
    llvm::Value* pick = b_.CreateSelect(neg, b_.CreateLShr(v, samt), b_.CreateShl(v, samt));
    return b_.CreateSelect(ovf, zero(W), pick);
}

llvm::Value* BodyEmitter::smin(llvm::Value* a, llvm::Value* b) {
    return b_.CreateSelect(b_.CreateICmpSLT(a, b), a, b);
}

llvm::Value* BodyEmitter::smax(llvm::Value* a, llvm::Value* b) {
    return b_.CreateSelect(b_.CreateICmpSGT(a, b), a, b);
}

// LRM 11.5.1. `lv.nest_valid` propagates an enclosing select's invalidity.
BodyEmitter::SelectVerdict BodyEmitter::set_select_bounds(LValueInfo&  lv,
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
    llvm::Value* bad = idx_unknown;
    if (lv.nest_valid != nullptr) {
        bad           = b_.CreateOr(bad, b_.CreateNot(lv.nest_valid));
        lv.nest_valid = b_.CreateAnd(lv.nest_valid, v.fully);
    } else {
        lv.nest_valid = v.fully;
    }
    // Wide storage uses the runtime helper to avoid O(sw^2) mask legalization.
    if (wide_dyn_storage(sw)) {
        lv.wide_dyn    = true;
        lv.sel_base    = base;
        lv.sel_cwidth  = cwidth;
        lv.sel_unknown = bad;
        v.partial = selw == 1 ? nullptr
                              : b_.CreateAnd(b_.CreateNot(v.fully),
                                             b_.CreateAnd(b_.CreateAnd(b_.CreateICmpSLT(off, end),
                                                                       b_.CreateICmpSGT(top, base)),
                                                          b_.CreateNot(bad)));
        return v;
    }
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
    if (selw != 1 && sanitizer_on(config_.sanitizers, Sanitizer::Bounds)) {
        v.partial = b_.CreateAnd(b_.CreateNot(v.fully), b_.CreateICmpNE(window_mask(lv, sw), zero(sw)));
    }
    return v;
}

// LRM 11.5.1. Returns nullopt for dynamic selects.
std::optional<BodyEmitter::SelectVerdict> BodyEmitter::resolve_constant_select(Guarded&     lv,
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

// Operands wider than 64 bits are clamped to +-2^40 instead of truncating.
llvm::Value* BodyEmitter::select_index(Plane idx, ValueType t) {
    llvm::Value* m = must_of(idx, t.four_state);
    if (t.width <= 64) {
        return cast(m, 64, true);
    }
    auto*        ty = m->getType();
    llvm::Value* hi = llvm::ConstantInt::get(ty, uint64_t{ 1 } << 40);
    llvm::Value* lo = llvm::ConstantInt::getSigned(ty, -(int64_t{ 1 } << 40));
    return cast(smax(smin(m, hi), lo), 64, false);
}

// LRM 7.4.5. Normalize in a type wide enough to avoid wrapping on extension or subtraction.
BodyEmitter::ElemPos BodyEmitter::fixed_elem_pos(Plane idx, ValueType t, int32_t left, int32_t right) {
    const bool     ascending = left <= right;
    const int64_t  span      = int64_t{ right } - left;
    const uint32_t count     = static_cast<uint32_t>((ascending ? span : -span) + 1);
    const uint32_t ew        = std::max(64u, t.width + 2);
    llvm::Value*   v         = cast(must_of(idx, t.four_state), ew, true);
    llvm::Value*   bound     = llvm::ConstantInt::getSigned(int_ty(ew), left);
    llvm::Value*   norm      = ascending ? b_.CreateSub(v, bound) : b_.CreateSub(bound, v);
    return { cast(norm, 32, false), b_.CreateICmpULT(norm, llvm::ConstantInt::get(int_ty(ew), count)) };
}

// LRM 7.4.5.
BodyEmitter::ElemBelow BodyEmitter::elem_index_below(Plane idx, ValueType t, llvm::Value* len) {
    llvm::Value* m = must_of(idx, t.four_state);
    if (t.width <= 64) {
        llvm::Value* idx64 = cast(m, 64, true);
        return { idx64, b_.CreateICmpULT(idx64, len) };
    }
    return { cast(m, 64, false), b_.CreateICmpULT(m, cast(len, t.width, false)) };
}

// Uses the runtime helper above 256 bits to avoid quadratic LLVM shift legalization.
bool Emitter::wide_dyn_storage(uint32_t sw) {
    return sw > wide_dyn_select_bits;
}

llvm::Value* BodyEmitter::store_mask(const LValueInfo& lv, uint32_t sw) {
    if (lv.masked()) {
        llvm::Value* mask = window_mask(lv, sw);
        if (lv.range_mask_outer) {
            // LRM 11.5.1. place_val is poison-free when the outer index is out of range.
            return b_.CreateAnd(mask, place_val(lv, ones(lv.width), sw));
        }
        return mask;
    }
    return b_.CreateShl(cast(ones(lv.width), sw, false), cast(lv.bit_off, sw, false));
}

llvm::Value* BodyEmitter::place_val(const LValueInfo& lv, llvm::Value* v_iw, uint32_t sw) {
    if (lv.masked()) {
        // A select wider than its vector may start below it, and then the bits
        // that land inside come from above the vector's width in the value.
        const uint32_t W = std::max(sw, lv.width);
        return cast(align_shl(cast(v_iw, W, false), lv.bit_off, W), sw, false);
    }
    return b_.CreateShl(cast(v_iw, sw, false), cast(lv.bit_off, sw, false));
}

llvm::Value* BodyEmitter::window_mask(const LValueInfo& lv, uint32_t sw) {
    if (lv.range_mask != nullptr) {
        return lv.range_mask;
    }
    assert(lv.dyn_sel && "a mask is wanted of a select that has none");
    auto*        i64t = int_ty(64);
    llvm::Value* base = lv.sel_base;
    llvm::Value* end  = b_.CreateAdd(base, llvm::ConstantInt::get(i64t, lv.sel_cwidth));
    llvm::Value* off  = b_.CreateSExt(lv.sel_off, i64t);
    llvm::Value* top  = b_.CreateAdd(off, llvm::ConstantInt::get(i64t, lv.sel_width));
    const auto clamp = [&](llvm::Value* x) {
        return b_.CreateTrunc(
          smax(smin(smax(smin(x, end), base), llvm::ConstantInt::get(i64t, sw)), llvm::ConstantInt::get(i64t, 0)),
          int_ty(32));
    };
    llvm::Value* mask = range_bits(sw, clamp(off), clamp(top));
    return b_.CreateSelect(lv.sel_unknown, zero(sw), mask);
}

llvm::Value* BodyEmitter::merge_sel(llvm::Value*      old,
                                llvm::Value*      ins_iw,
                                const LValueInfo& lv,
                                uint32_t          sw,
                                llvm::Value*      mask) {
    llvm::Value* placed = b_.CreateAnd(place_val(lv, ins_iw, sw), mask);
    return b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(mask)), placed);
}

std::optional<Emitter::StaticWindow> Emitter::static_window(const LValueInfo& lv) {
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

static llvm::Value* bit_words(LlvmBuilder& b,
                              llvm::Value* ptr,
                              uint32_t     field_bits,
                              uint32_t     lo,
                              uint32_t     n,
                              llvm::Type*& ty,
                              uint32_t&    shift) {
    if (field_bits <= 64) {
        ty    = b.getIntNTy(field_bits);
        shift = lo;
        return ptr;
    }
    const uint32_t w0 = lo / 64;
    const uint32_t w1 = (lo + n - 1) / 64;
    ty                = b.getIntNTy(64 * (w1 - w0 + 1));
    shift             = lo % 64;
    return b.CreateConstInBoundsGEP1_64(b.getInt64Ty(), ptr, w0);
}

llvm::Value* BodyEmitter::load_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, uint32_t n) {
    llvm::Type*  ty;
    uint32_t     shift;
    llvm::Value* p = bit_words(b_, ptr, field_bits, lo, n, ty, shift);
    llvm::Value* v = b_.CreateAlignedLoad(ty, p, field_bits <= 64 ? llvm::MaybeAlign() : llvm::MaybeAlign(8));
    return cast(shift == 0 ? v : b_.CreateLShr(v, shift), n, false);
}

void BodyEmitter::store_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, llvm::Value* v) {
    const uint32_t n = bits_of(v);
    llvm::Type*    ty;
    uint32_t       shift;
    llvm::Value*   p     = bit_words(b_, ptr, field_bits, lo, n, ty, shift);
    const auto     width = ty->getIntegerBitWidth();
    const auto     align = field_bits <= 64 ? llvm::MaybeAlign() : llvm::MaybeAlign(8);
    llvm::Value*   old   = b_.CreateAlignedLoad(ty, p, align);
    llvm::Value* mask = llvm::ConstantInt::get(ctx_, llvm::APInt::getBitsSet(width, shift, shift + n));
    llvm::Value* put  = b_.CreateShl(cast(v, width, false), shift);
    b_.CreateAlignedStore(b_.CreateOr(b_.CreateAnd(old, b_.CreateNot(mask)), put), p, align);
}

void BodyEmitter::set_bits(llvm::Value* ptr, uint32_t field_bits, uint32_t lo, uint32_t n) {
    llvm::Type*  ty;
    uint32_t     shift;
    llvm::Value* p     = bit_words(b_, ptr, field_bits, lo, n, ty, shift);
    const auto   align = field_bits <= 64 ? llvm::MaybeAlign() : llvm::MaybeAlign(8);
    llvm::Value* mask =
      llvm::ConstantInt::get(ctx_, llvm::APInt::getBitsSet(ty->getIntegerBitWidth(), shift, shift + n));
    b_.CreateAlignedStore(b_.CreateOr(b_.CreateAlignedLoad(ty, p, align), mask), p, align);
}

Plane BodyEmitter::load_window(const LValue& lv, const StaticWindow& w) {
    const uint32_t W     = lv.store_width;
    const uint32_t n     = lv.width;
    llvm::Value*   mm    = lv_mm_ptr(lv);
    const auto     place = [&](llvm::Value* v) { return b_.CreateShl(cast(v, n, false), w.pad); };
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

void BodyEmitter::store_window(const LValueInfo& lv, const StaticWindow& w, llvm::Value* mm, llvm::Value* z, Plane rhs) {
    const uint32_t W    = lv.store_width;
    const auto     part = [&](llvm::Value* v) { return cast(b_.CreateLShr(v, w.pad), w.len, false); };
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

// LRM 11.5.1.
bool Emitter::selects_whole(const LValueInfo& lv) {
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

bool Emitter::is_zero_const(llvm::Value* v) {
    const auto* c = llvm::dyn_cast<llvm::ConstantInt>(v);
    return c != nullptr && c->isZero();
}

// LRM 6.6, Tables 6-2 to 6-4.
Plane BodyEmitter::lower_net_res(Index i) {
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
            llvm::Value* conflict = b_.CreateOr(b_.CreateAnd(d1, d0), dx);
            rmust                 = b_.CreateAnd(d1, b_.CreateNot(conflict));
            rmay = b_.CreateOr(rmust, b_.CreateOr(conflict, dz));
            break;
        }
        case Inst::Tag::WandRes:
            rmust = b_.CreateAnd(d1, b_.CreateAnd(b_.CreateNot(d0), b_.CreateNot(dx)));
            rmay  = b_.CreateNot(d0);
            break;
        case Inst::Tag::WorRes:
            rmust = d1;
            rmay  = b_.CreateOr(d1, b_.CreateOr(dx, dz));
            break;
        default:
            internal_error("internal: lower_net_res: not a resolution tag");
    }
    return packed(rmust, rmay, dz);
}

// LRM 6.6.1, 28.11, 28.12, 28.12.2, 28.12.3.
// Equal strengths of opposite value resolve to x (including x's strength components).
Plane BodyEmitter::lower_strength_res(Index i) {
    const Inst::Payload& p    = ir_->payload(i);
    const auto           info = ir_->extra_data<StrengthResInfo>(p.extra);
    const auto           vals = ir_->region(info.values);
    const auto           raw  = ir_->extra_raw();
    const auto           s_lo = static_cast<uint32_t>(info.strengths.start);

    const uint32_t W = type_of(vals[0]).width;
    // Index 0 (highz) is unused.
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
    llvm::Value* const rmay = b_.CreateOr(win1, b_.CreateOr(r_isx, r_z));
    return packed(win1, rmay, r_z);
}

// LRM 6.6.4.
Plane BodyEmitter::lower_net_pull(Plane a, bool four, uint32_t pull) {
    llvm::Value* must = must_of(a, four);
    llvm::Value* may  = may_of(a, four);
    llvm::Value* z    = z_of(a, four);
    if (pull == 0) {
        return packed(must, b_.CreateAnd(may, b_.CreateNot(z)), zero(width_of(a, four)));
    }
    return packed(b_.CreateOr(must, z), may, zero(width_of(a, four)));
}

llvm::Type* Emitter::fp_ty(uint32_t width) {
    return width == 64 ? static_cast<llvm::Type*>(b_.getDoubleTy()) : b_.getFloatTy();
}

Plane Emitter::real_plane(llvm::Value* fp) {
    return Plane{ .fp = fp };
}

llvm::Value* Emitter::fp_of(Plane a) {
    if (a.fp == nullptr) {
        internal_error("internal: real op on a non-real value");
    }
    return a.fp;
}

Plane BodyEmitter::real_to_planes(llvm::Value* fp) {
    const uint32_t w = fp->getType()->isDoubleTy() ? 64 : 32;
    return two_val(b_.CreateBitCast(fp, int_ty(w)));
}

llvm::Value* BodyEmitter::planes_to_real(Plane a, uint32_t width) {
    return b_.CreateBitCast(must_of(a, false), fp_ty(width));
}

Plane BodyEmitter::lower_real_arith(Inst::Tag tag, Plane a, Plane b) {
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
            // LRM 11.4.3.
            return real_plane(b_.CreateBinaryIntrinsic(llvm::Intrinsic::pow, x, y));
    }
}

// FNe is unordered so NaN != NaN yields 1.
Plane BodyEmitter::lower_real_compare(Inst::Tag tag, Plane a, Plane b) {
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

// LRM 6.12.1, 20.5, 10.7. Use fptosi.sat for |r| < 2^63, NaN, and infinity;
// the cold block shifts the mantissa for larger finite values.
Plane BodyEmitter::lower_ftoi(Inst::Tag tag, Plane v, ValueType to) {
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

// LRM 11.4.11. NaN arms compare unequal and fall to 0.0.
Plane BodyEmitter::lower_real_mux(Plane cond, bool cond_four, Plane a, Plane b) {
    llvm::Value* known = b_.CreateICmpEQ(must_of(cond, cond_four), may_of(cond, cond_four));
    llvm::Value* ctrue = b_.CreateICmpNE(must_of(cond, cond_four), zero(1));
    llvm::Value* x     = fp_of(a);
    llvm::Value* y     = fp_of(b);
    llvm::Value* sel   = b_.CreateSelect(ctrue, x, y);
    llvm::Value* eq    = b_.CreateFCmpOEQ(x, y);
    llvm::Value* amb   = b_.CreateSelect(eq, x, llvm::ConstantFP::get(x->getType(), 0.0));
    return real_plane(b_.CreateSelect(known, sel, amb));
}

// LRM 11.4.11, Table 7-1. Deliberate interpretation: on an x/z condition, unequal
// strings yield "" (matches real's 0.0 and slang's constant evaluator).
llvm::Value* BodyEmitter::lower_string_mux(Plane cond, bool cond_four, Index a, Index b) {
    llvm::Value* x   = str_of(a);
    llvm::Value* y   = str_of(b);
    llvm::Value* sel = b_.CreateSelect(b_.CreateICmpNE(must_of(cond, cond_four), zero(1)), x, y);
    if (!cond_four) {
        return sel;
    }
    llvm::Value* known = b_.CreateICmpEQ(must_of(cond, cond_four), may_of(cond, cond_four));
    llvm::Value* eq    = b_.CreateICmpEQ(b_.CreateCall(RUNTIME_FN(rt_string_cmp), { x, y }), b_.getInt32(0));
    llvm::Value* amb   = b_.CreateSelect(eq, x, str_empty_global());
    return b_.CreateSelect(known, sel, amb);
}

llvm::Value* BodyEmitter::libm_call(const char* name, llvm::Value* x, llvm::Value* y) {
    auto* dbl = b_.getDoubleTy();
    if (y != nullptr) {
        return b_.CreateCall(env_->llmod.getOrInsertFunction(name, dbl, dbl, dbl), { x, y });
    }
    return b_.CreateCall(env_->llmod.getOrInsertFunction(name, dbl, dbl), { x });
}

llvm::Value* BodyEmitter::rotl64(llvm::Value* x, unsigned k) {
    return b_.CreateOr(b_.CreateShl(x, k), b_.CreateLShr(x, 64 - k));
}

llvm::Value* BodyEmitter::emit_xoshiro_next(llvm::Value* rng) {
    auto* i64ty = b_.getInt64Ty();
    auto* arrty = llvm::ArrayType::get(i64ty, 4);
    llvm::Value* s[4];
    for (int k = 0; k < 4; ++k) {
        auto* ptr =
          b_.CreateInBoundsGEP(arrty, rng, { b_.getInt32(0), b_.getInt32(k) });
        s[k] = b_.CreateLoad(i64ty, ptr);
    }
    llvm::Value* result = b_.CreateAdd(rotl64(b_.CreateAdd(s[0], s[3]), 23), s[0]);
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

// LRM 18.13.1, 18.14.2. Null default because a non-static member cannot be a default argument.
Plane BodyEmitter::lower_urandom(llvm::Value* rng) {
    llvm::Value* draw = emit_xoshiro_next(rng != nullptr ? rng : rng_slot_);
    llvm::Value* hi   = b_.CreateTrunc(b_.CreateLShr(draw, 32), b_.getInt32Ty());
    return two_val(hi);
}

Plane BodyEmitter::lower_real_math_unary(Index i) {
    const auto&  p = ir_->payload(i).op_imm;
    llvm::Value* x = fp_of(value_of(p.op));
    using O = RealMathOp;
    namespace In = llvm::Intrinsic;
    switch (static_cast<O>(p.imm)) {
        // LRM Table 20-4.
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
    internal_error("internal: two-operand routine on RealMathUnary");
}

Plane BodyEmitter::lower_real_math_binary(Index i) {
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
            internal_error("internal: one-operand routine on RealMathBinary");
    }
}

// Operands spilled zero-extended to whole words; no suspend between the three accesses.
llvm::Value* BodyEmitter::wide_arith(llvm::FunctionCallee callee, llvm::Value* a, llvm::Value* b) {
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
    b_.CreateCall(callee, { out, a_buf, b_buf, b_.getInt32(w) });
    return cast(b_.CreateLoad(buf_ty, out), w, false);
}

llvm::Value* BodyEmitter::lower_mul(llvm::Value* a, llvm::Value* b) {
    return bits_of(a) > wide_arith_bits ? wide_arith(RUNTIME_FN(rt_wide_mul), a, b) : b_.CreateMul(a, b);
}

Plane BodyEmitter::lower_arith(Inst::Tag tag, Plane a, Plane b, bool four) {
    const uint32_t w = width_of(a, four);

    // LRM 5.7.
    if (!four) {
        switch (tag) {
            case Inst::Tag::Add: return two_val(b_.CreateAdd(a.mm, b.mm));
            case Inst::Tag::Sub: return two_val(b_.CreateSub(a.mm, b.mm));
            default:             return two_val(lower_mul(a.mm, b.mm)); // Mul
        }
    }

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

    auto* x_bb   = llvm::BasicBlock::Create(ctx_, "arith.x", fn_);
    auto* val_bb = llvm::BasicBlock::Create(ctx_, "arith.val", fn_);
    auto* end_bb = llvm::BasicBlock::Create(ctx_, "arith.end", fn_);

    llvm::CondBrInst* br = b_.CreateCondBr(unknown, x_bb, val_bb);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(x_bb);
    llvm::Value* x_word = x_mm(w);
    b_.CreateBr(end_bb);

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

// LRM 11.4.3.
Plane BodyEmitter::lower_divmod(Inst::Tag tag, Plane a, Plane b, bool four) {
    const uint32_t w      = width_of(a, four);
    const bool     is_div = tag == Inst::Tag::UDiv || tag == Inst::Tag::SDiv;
    const bool     sign   = tag == Inst::Tag::SDiv || tag == Inst::Tag::SMod;

    const llvm::FunctionCallee wide_routine =
      sign ? (is_div ? RUNTIME_FN(rt_wide_sdiv) : RUNTIME_FN(rt_wide_smod))
           : (is_div ? RUNTIME_FN(rt_wide_udiv) : RUNTIME_FN(rt_wide_umod));

    // 2-state div/mod by 0 yields 0. Guard divisor and INT_MIN / -1 against poison.
    if (!four) {
        llvm::Value* dz = b_.CreateICmpEQ(b.mm, zero(w));
        emit_divzero_check(dz);
        if (w > wide_arith_bits) {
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

    const auto& operands = ir_->payload(cur_inst_).binary;
    if (sanitizer_on(config_.sanitizers, Sanitizer::DivZero) && ir_->tag(operands.l) == Inst::Tag::ToFour &&
        ir_->tag(operands.r) == Inst::Tag::ToFour) {
        emit_divzero_check(b_.CreateICmpEQ(must_of(b, four), zero(w)));
    }

    if (w == 1) {
        return single_bit_lut(is_div ? DIV1_LUT : MOD1_LUT, a, b);
    }

    auto* wide = int_ty(2 * w);

    llvm::Value* am = must_of(a, four);
    llvm::Value* bm = must_of(b, four);

    llvm::Value* unknown = b_.CreateICmpNE(xz_mask(a, b, w), zero(w));
    llvm::Value* divzero = b_.CreateICmpEQ(bm, zero(w));
    llvm::Value* cold    = b_.CreateOr(unknown, divzero);

    auto* x_bb   = llvm::BasicBlock::Create(ctx_, "divmod.x", fn_);
    auto* val_bb = llvm::BasicBlock::Create(ctx_, "divmod.val", fn_);
    auto* end_bb = llvm::BasicBlock::Create(ctx_, "divmod.end", fn_);

    llvm::CondBrInst* br = b_.CreateCondBr(cold, x_bb, val_bb);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1, 1u << 20));

    b_.SetInsertPoint(x_bb);
    llvm::Value* x_word = x_mm(w);
    b_.CreateBr(end_bb);

    // Sanitize INT_MIN / -1 divisor to 1 and select the wrapped result to avoid poison.
    b_.SetInsertPoint(val_bb);
    llvm::Value* r = nullptr;
    if (w > wide_arith_bits) {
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

// LRM 11.4.3, Table 11-4, 6.3.1.
Plane BodyEmitter::lower_pow(Plane a, bool a_four, Plane b, bool b_four, bool base_signed, bool exp_signed) {
    const uint32_t w  = width_of(a, a_four);
    const uint32_t ew = width_of(b, b_four);

    // Unsigned 1-bit only (signed 1-bit base can be -1).
    if (w == 1 && ew == 1 && !base_signed && !exp_signed) {
        const Plane r = single_bit_lut(POW1_LUT, to_four(a, a_four), to_four(b, b_four));
        return a_four ? r : two_val(must_of(r, true));
    }

    const auto call = [&] {
        llvm::Value* out  = sel_plane_buf(w, "pow.out");
        llvm::Value* base = sel_plane_buf(w, "pow.base");
        llvm::Value* exp  = sel_plane_buf(ew, "pow.exp");
        b_.CreateStore(cast(must_of(a, a_four), sel_buf_bits(w), false), base);
        b_.CreateStore(cast(must_of(b, b_four), sel_buf_bits(ew), false), exp);
        const uint32_t flags = (base_signed ? uint32_t{ RT_POW_BASE_SIGNED } : 0u) | (exp_signed ? uint32_t{ RT_POW_EXP_SIGNED } : 0u);
        llvm::Value*   is_x  = b_.CreateICmpNE(
          b_.CreateCall(RUNTIME_FN(rt_pow), { out, base, exp, b_.getInt32(w), b_.getInt32(ew), b_.getInt32(flags) }),
          b_.getInt32(0));
        return std::pair{ cast(b_.CreateLoad(int_ty(sel_buf_bits(w)), out), w, false), is_x };
    };

    if (!a_four && !b_four) {
        return two_val(call().first);
    }

    auto* x_bb   = llvm::BasicBlock::Create(ctx_, "pow.x", fn_);
    auto* val_bb = llvm::BasicBlock::Create(ctx_, "pow.val", fn_);
    auto* end_bb = llvm::BasicBlock::Create(ctx_, "pow.end", fn_);

    llvm::Value*      unknown = b_.CreateOr(any_unknown(a, a_four), any_unknown(b, b_four));
    llvm::CondBrInst* br      = b_.CreateCondBr(unknown, x_bb, val_bb);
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

// idx = (a << 2) | b indexes the packed 2-bit-per-entry truth table.
Plane BodyEmitter::single_bit_lut(uint32_t lut, Plane a, Plane b) {
    llvm::Value* aw = b_.CreateZExt(a.mm, int_ty(32));
    llvm::Value* bw = b_.CreateZExt(b.mm, int_ty(32));
    llvm::Value* sh = b_.CreateOr(b_.CreateShl(aw, 3), b_.CreateShl(bw, 1));
    llvm::Value* t  = b_.CreateLShr(b_.getInt32(lut), sh);
    return { b_.CreateTrunc(t, int_ty(2)), zero(1) };
}

Plane BodyEmitter::lower_bitwise(Inst::Tag tag, Plane a, Plane b, bool four) {
    const uint32_t w = width_of(a, four);

    // LRM 5.7.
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
        return lower_bnot(lower_bitwise(Inst::Tag::Bxor, a, b, four), four);
    }
    if (w == 1) {
        return single_bit_lut(XOR1_LUT, a, b);
    }
    llvm::Value* u     = xz_mask(a, b, w);
    llvm::Value* known = b_.CreateICmpEQ(u, zero(w));

    auto* fast_bb = llvm::BasicBlock::Create(ctx_, "xor.known", fn_);
    auto* slow_bb = llvm::BasicBlock::Create(ctx_, "xor.x", fn_);
    auto* end_bb  = llvm::BasicBlock::Create(ctx_, "xor.end", fn_);

    llvm::CondBrInst* br = b_.CreateCondBr(known, fast_bb, slow_bb);
    br->setMetadata(llvm::LLVMContext::MD_prof, llvm::MDBuilder(ctx_).createBranchWeights(1u << 20, 1));

    b_.SetInsertPoint(fast_bb);
    llvm::Value* fast_mm = b_.CreateXor(a.mm, b.mm);
    b_.CreateBr(end_bb);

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

Plane BodyEmitter::lower_bnot(Plane a, bool four) {
    if (!four) {
        return two_val(b_.CreateNot(a.mm));
    }
    // Invert both packed planes and rotate by w to swap must/may (~may, ~must).
    const uint32_t w       = width_of(a, four);
    auto*          wide    = int_ty(2 * w);
    llvm::Value*   notted  = b_.CreateNot(a.mm);
    llvm::Value*   amount  = llvm::ConstantInt::get(wide, w);
    llvm::Value*   swapped = b_.CreateIntrinsic(llvm::Intrinsic::fshl, { wide }, { notted, notted, amount });
    return { swapped, zero(w) };
}

Plane BodyEmitter::lower_reduce(Inst::Tag tag, Plane a, bool four) {
    const uint32_t w = width_of(a, four);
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
        return bit_plane(b_.CreateICmpEQ(am, ones(w)), b_.CreateICmpEQ(aM, ones(w)));
    }
    return bit_plane(b_.CreateICmpNE(am, zero(w)), b_.CreateICmpNE(aM, zero(w)));
}

// LRM 20.8.1. Any x/z operand yields X for $clog2 (LRM leaves it unspecified).
Plane BodyEmitter::lower_bit_index(Inst::Tag tag, Plane a, bool four) {
    const uint32_t w   = width_of(a, four);
    llvm::Value*   val = must_of(a, four);  // definite-1 bits
    llvm::Value*   idx = nullptr;
    if (tag == Inst::Tag::Ctz) {
        idx = b_.CreateIntrinsic(llvm::Intrinsic::cttz, { int_ty(w) }, { val, b_.getFalse() });
    }
    else {
        llvm::Value* clz = b_.CreateIntrinsic(llvm::Intrinsic::ctlz, { int_ty(w) }, { val, b_.getFalse() });
        llvm::Value* hb  = b_.CreateSub(llvm::ConstantInt::get(int_ty(w), w - 1), clz);
        idx = b_.CreateSelect(b_.CreateICmpEQ(val, zero(w)), llvm::ConstantInt::get(int_ty(w), w), hb);
    }
    return two_val(cast(idx, 32, false));
}

// LRM 20.9.
llvm::Value* BodyEmitter::count_bits_pop(Plane a, bool four, uint32_t mask) {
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

Plane BodyEmitter::lower_count_bits(Plane a, bool four, uint32_t mask) {
    return two_val(count_bits_pop(a, four, mask));
}

// LRM 20.9.
Plane BodyEmitter::lower_onehot(Plane a, bool four, bool allow_zero) {
    llvm::Value* pop = count_bits_pop(a, four, CountOne);
    llvm::Value* r   = allow_zero ? b_.CreateICmpULE(pop, b_.getInt32(1))
                                  : b_.CreateICmpEQ(pop, b_.getInt32(1));
    return two_val(r);
}

// LRM 20.9.
Plane BodyEmitter::lower_isunknown(Plane a, bool four) {
    a = to_four(a, four);
    llvm::Value* unknown = b_.CreateAnd(may_of(a, true), b_.CreateNot(must_of(a, true)));
    return two_val(b_.CreateICmpNE(unknown, zero(width_of(a, true))));
}

Plane BodyEmitter::lower_clog2(Plane a, bool four) {
    const uint32_t w   = width_of(a, four);
    llvm::Value*   val = must_of(a, four); // operand treated as unsigned

    // ctlz zero_poison=false so val == 1 yields 0.
    const uint32_t cw    = std::max(w, 32u);
    llvm::Value*   vm1   = b_.CreateSub(val, llvm::ConstantInt::get(int_ty(w), 1));
    llvm::Value*   clz   = b_.CreateIntrinsic(llvm::Intrinsic::ctlz, { int_ty(w) }, { vm1, b_.getFalse() });
    llvm::Value*   count = b_.CreateSub(llvm::ConstantInt::get(int_ty(cw), w), cast(clz, cw, false));
    llvm::Value*   is_zero = b_.CreateICmpEQ(val, zero(w));
    llvm::Value*   known   = b_.CreateSelect(is_zero, zero(cw), count);
    llvm::Value*   res32   = cast(known, 32, false);

    llvm::Value* unknown = any_unknown(a, four);
    llvm::Value* must    = b_.CreateSelect(unknown, zero(32), res32);
    llvm::Value* may     = b_.CreateSelect(unknown, ones(32), res32);
    return packed(must, may, zero(32));
}

Plane BodyEmitter::lower_shift(Inst::Tag tag, Plane a, bool a_four, Plane amt, bool amt_four) {
    const uint32_t w  = width_of(a, a_four);
    const uint32_t aw = width_of(amt, amt_four);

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
        if (!arith) {
            r = b_.CreateSelect(oob, zero(w), r);
        }
        return two_val(b_.CreateSelect(any_unknown(amt, amt_four), zero(w), r));
    }

    llvm::Value*   am = must_of(a, a_four);
    llvm::Value*   aM = may_of(a, a_four);

    // LRM 11.4.10. Compare shift amount >= width before truncating to avoid aliasing.
    const uint32_t cw  = std::max(aw, w);
    llvm::Value*   oob = b_.CreateICmpUGE(cast(must_of(amt, amt_four), cw, false),
                                          llvm::ConstantInt::get(int_ty(cw), w));

    // Clamp to w-1 so LLVM shift is never poison.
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
            must = arith ? b_.CreateAShr(am, safe) : b_.CreateLShr(am, safe);
            may  = arith ? b_.CreateAShr(aM, safe) : b_.CreateLShr(aM, safe);
            z    = arith ? b_.CreateAShr(a.z, safe) : b_.CreateLShr(a.z, safe);
            break;
    }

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

bool Emitter::agg_eq_four(Ref type, AggEqMode mode) {
    return mode != AggEqMode::Case && types::any_leaf(mod_.pool, type, [&](Ref leaf) {
        return has_heap_leaf(leaf) || value_type_of(mod_.pool, leaf).four_state;
    });
}

// LRM 11.2.2, 11.4.5.
Plane BodyEmitter::lower_agg_eq(const Guarded& lhs, const Guarded& rhs, Ref type, AggEqMode mode) {
    const bool  cased = mode == AggEqMode::Case;
    const auto known = [&](Plane p, bool four) { return cased ? two_val(four ? must_of(p, true) : p.mm) : p; };
    const Type& t = std::get<Type>(mod_.pool.get(type));
    if (t.kind == Type::Kind::Struct && !t.is_packed) {
        const auto fields = mod_.pool.struct_fields(t.fields_id);
        Plane      acc{};
        bool       acc_four = false;
        for (uint32_t k = 0; k < fields.size(); ++k) {
            const Plane e      = lower_agg_eq(design_.agg_member(lhs, k), design_.agg_member(rhs, k), fields[k].type, mode);
            const bool  e_four = agg_eq_four(fields[k].type, mode);
            acc      = k == 0 ? e : lower_logical(Inst::Tag::Land, acc, acc_four, e, e_four);
            acc_four = acc_four || e_four;
        }
        return acc;
    }
    if (t.kind == Type::Kind::UnpackedArray) {
        // LRM 11.4.5.
        const uint32_t count = array_dim(t);
        const bool     four  = agg_eq_four(t.element, mode);
        Plane          acc{};
        for (uint32_t k = 0; k < count; ++k) {
            const Plane e = lower_agg_eq(agg_elem(lhs, b_.getInt32(k)), agg_elem(rhs, b_.getInt32(k)), t.element, mode);
            acc = k == 0 ? e : lower_logical(Inst::Tag::Land, acc, four, e, four);
        }
        return acc;
    }
    if (t.kind == Type::Kind::String) {
        llvm::Value* c = b_.CreateCall(
          RUNTIME_FN(rt_string_cmp), { lv_string_ptr(lhs, StringUse::Read), lv_string_ptr(rhs, StringUse::Read) });
        llvm::Value* bit = b_.CreateICmpEQ(c, b_.getInt32(0));
        return known(bit_plane(bit, bit), true);
    }
    if (t.kind == Type::Kind::Queue || t.kind == Type::Kind::DynArray) {
        return known(emit_container_eq_loop(lhs, rhs, type, mode), true);
    }
    if (t.kind == Type::Kind::Assoc) {
        return known(emit_assoc_eq_loop(lhs, rhs, type, mode), true);
    }
    const ValueType vt = value_type_of(mod_.pool, type);
    Plane           pa = load_guarded(lhs);
    Plane           pb = load_guarded(rhs);
    if (vt.is_real) {
        // Real leaves must use float compare (FEq), not integer lower_compare.
        return known(lower_real_compare(Inst::Tag::FEq, real_plane(planes_to_real(pa, vt.width)),
                                        real_plane(planes_to_real(pb, vt.width))),
                     false);
    }
    if (cased) {
        return known(lower_case_compare(Inst::Tag::CaseEq, pa, pb, vt.four_state), vt.four_state);
    }
    return lower_compare(Inst::Tag::Eq, pa, pb, vt.four_state);
}

Plane BodyEmitter::lower_compare(Inst::Tag tag, Plane a, Plane b, bool four) {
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
    if (!four) {
        return two_val(b_.CreateICmp(predicate(), a.mm, b.mm));
    }

    // LRM 11.4.5. Branchless mask form; unknown bits are must != may.
    if (tag == Inst::Tag::Eq || tag == Inst::Tag::Ne) {
        if (width_of(a, four) == 1) {
            return single_bit_lut(tag == Inst::Tag::Eq ? EQ1_LUT : NE1_LUT, a, b);
        }
        const uint32_t w    = width_of(a, four);
        llvm::Value*   am   = must_of(a, four);
        llvm::Value*   bm   = must_of(b, four);
        llvm::Value*   unk  = b_.CreateOr(b_.CreateXor(am, may_of(a, four)), b_.CreateXor(bm, may_of(b, four)));
        llvm::Value*   diff = b_.CreateICmpNE(b_.CreateAnd(b_.CreateXor(am, bm), b_.CreateNot(unk)), zero(w));
        llvm::Value*   ambiguous = b_.CreateAnd(b_.CreateNot(diff), b_.CreateICmpNE(unk, zero(w)));
        if (tag == Inst::Tag::Eq) {
            llvm::Value* eq = b_.CreateNot(diff);
            return bit_plane(b_.CreateAnd(eq, b_.CreateNot(ambiguous)), eq);
        }
        return bit_plane(diff, b_.CreateOr(diff, ambiguous));
    }

    // LRM 11.4.4. Do not sharpen: any x/z in a relational operand yields 1'bx.
    const llvm::CmpInst::Predicate pred = predicate();
    llvm::Value* unknown = b_.CreateOr(any_unknown(a, four), any_unknown(b, four));
    return branchy_bit(
      unknown, [&] { return llvm::ConstantInt::get(int_ty(2), 0b10); },
      [&] { return b_.CreateICmp(pred, must_of(a, four), must_of(b, four)); });
}

// -- Case-equality (case/casez/casex) -> definite 1-bit --
Plane BodyEmitter::lower_case_compare(Inst::Tag tag, Plane a, Plane b, bool four) {
    assert(width_of(a, four) == width_of(b, four) && "case-compare operands share a width (ir::verify: operand-width)");
    if (!four) {
        return two_val(b_.CreateICmpEQ(a.mm, b.mm));
    }

    llvm::Value* eq;
    if (tag == Inst::Tag::CaseEq) {
        eq = b_.CreateAnd(b_.CreateICmpEQ(a.mm, b.mm), b_.CreateICmpEQ(a.z, b.z));
    } else {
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

// LRM 11.4.6, 11.4.5, 11.4.13.
Plane BodyEmitter::lower_inside_set(Index i) {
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
        const Plane lo = value_of(rngs[k]);
        const Plane hi = value_of(rngs[k + 1]);
        const Plane ge = lower_compare(sign ? Inst::Tag::SGe : Inst::Tag::UGe, sel, lo, four);
        const Plane le = lower_compare(sign ? Inst::Tag::SLe : Inst::Tag::ULe, sel, hi, four);
        Plane       in = lower_logical(Inst::Tag::Land, ge, four, le, four);
        if (four) {
            // LRM 11.4.13 (docs/LRM_NOTES.md note 102): a reversed range is empty
            // even when sel contains x or z.
            const Plane ordered = lower_compare(sign ? Inst::Tag::SLe : Inst::Tag::ULe, lo, hi, four);
            in                  = lower_logical(Inst::Tag::Land, in, four, ordered, four);
        }
        add(in);
    }
    return *acc;
}

Plane BodyEmitter::lower_wildeq(Plane a, Plane b, bool four) {
    assert(width_of(a, four) == width_of(b, four) && "wildcard-equality operands share a width (ir::verify: operand-width)");
    const uint32_t w = width_of(a, four);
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

BodyEmitter::Truth BodyEmitter::truth_of(Plane a) {
    const uint32_t w = width_of(a, true);
    llvm::Value*   t = b_.CreateICmpNE(must_of(a, true), zero(w));
    llvm::Value*   f = b_.CreateICmpEQ(may_of(a, true), zero(w));
    return { t, f };
}

llvm::Value* BodyEmitter::nonzero(Plane a) {
    return b_.CreateICmpNE(a.mm, zero(width_of(a, false)));
}

Plane BodyEmitter::lower_logical(Inst::Tag tag, Plane a, bool a_four, Plane b, bool b_four) {
    if (!a_four && !b_four) {
        llvm::Value* at = nonzero(a);
        llvm::Value* bt = nonzero(b);
        return two_val(tag == Inst::Tag::Land ? b_.CreateAnd(at, bt) : b_.CreateOr(at, bt));
    }
    a = to_four(a, a_four);
    b = to_four(b, b_four);

    if (width_of(a, true) == 1 && width_of(b, true) == 1) {
        llvm::Value* mm =
          tag == Inst::Tag::Land ? b_.CreateAnd(a.mm, b.mm) : b_.CreateOr(a.mm, b.mm);
        return { mm, zero(1) };
    }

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
      });
}

Plane BodyEmitter::lower_lnot(Plane a, bool four) {
    if (!four) {
        return two_val(b_.CreateNot(nonzero(a)));
    }
    if (width_of(a, four) == 1) {
        return lower_bnot(a, four);
    }
    const Truth t = truth_of(a);
    return bit_plane(t.f, b_.CreateNot(t.t));
}

// LRM 11.4.7, 11.3.5. Reached only on the non-short-circuited path.
Plane BodyEmitter::lower_limplies(Plane a, bool a_four, Plane b, bool b_four) {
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

// LRM 11.4.7, 11.3.5. Not short-circuiting.
Plane BodyEmitter::lower_lequiv(Plane a, bool a_four, Plane b, bool b_four) {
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

Plane BodyEmitter::lower_select(Plane cond, bool cond_four, Plane a, Plane b, bool four) {
    // LRM 11.4.11.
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

    llvm::Value* lowmask = llvm::ConstantInt::get(ctx_, llvm::APInt::getLowBitsSet(2 * w, w));
    llvm::Value* merge   = b_.CreateOr(b_.CreateAnd(b_.CreateAnd(a.mm, b.mm), lowmask),
                                       b_.CreateAnd(b_.CreateOr(a.mm, b.mm), b_.CreateNot(lowmask)));

    return { b_.CreateSelect(cond_known, sel_mm, merge), b_.CreateSelect(cond_known, sel_z, zero(w)) };
}

// -- Concatenation (LRM 11.4.12): word-sized runs joined as a balanced tree --

namespace {

constexpr uint32_t concat_run_bits = 64;

struct Piece {
    llvm::Value* v = nullptr;
    uint32_t     w = 0;
};

struct Pieces {
    Piece must;
    Piece may;
    Piece z;
};

Piece piece_of(llvm::Value* v, uint32_t w) {
    return Piece{ v, w };
}

llvm::Value* widen(LlvmBuilder& b, llvm::Value* v, uint32_t to) {
    assert(v->getType()->getIntegerBitWidth() <= to);
    return v->getType()->getIntegerBitWidth() == to ? v : b.CreateZExt(v, b.getIntNTy(to));
}

Piece join_pieces(LlvmBuilder& b, Piece hi, Piece lo) {
    const uint32_t w = hi.w + lo.w;
    if (hi.v == nullptr) {
        return { lo.v != nullptr ? widen(b, lo.v, w) : nullptr, w };
    }
    llvm::Value* top = b.CreateShl(widen(b, hi.v, w), lo.w, "", /*HasNUW=*/true);
    return { lo.v != nullptr ? b.CreateOr(top, widen(b, lo.v, w), "", /*IsDisjoint=*/true) : top, w };
}

class ConcatPlane {
public:
    explicit ConcatPlane(LlvmBuilder& b)
      : b_(b) {}

    void open(uint32_t bits) {
        run_      = nullptr;
        run_bits_ = bits;
    }

    void append(Piece p) {
        if (run_ != nullptr) {
            run_ = b_.CreateShl(run_, p.w, "", /*HasNUW=*/true);
        }
        if (p.v != nullptr) {
            llvm::Value* low = widen(b_, p.v, run_bits_);
            run_             = run_ != nullptr ? b_.CreateOr(run_, low, "", /*IsDisjoint=*/true) : low;
        }
    }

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

    llvm::Value* finish() {
        while (depth_ >= 2) {
            --depth_;
            joined_[depth_ - 1] = join_pieces(b_, joined_[depth_ - 1], joined_[depth_]);
        }
        return depth_ == 1 ? joined_[0].v : nullptr;
    }

private:
    LlvmBuilder&            b_;
    llvm::Value*       run_      = nullptr;
    uint32_t           run_bits_ = 0;
    std::array<Piece, 33>   joined_{};
    std::array<uint8_t, 33> rank_{};
    size_t                  depth_ = 0;
};

} // namespace

Plane BodyEmitter::lower_concat(Index i) {
    const uint32_t       w    = type_of(i).width;
    const bool           four = type_of(i).four_state;
    const auto           parts = ir_->region(ir_->extra_data<ExtraSlice>(ir_->payload(i).extra));
    assert(!parts.empty());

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

// Pad odd byte counts with a top zero byte because llvm.bswap requires even bytes.
llvm::Value* BodyEmitter::byte_reverse(llvm::Value* v, uint32_t w) {
    return peepholes::byte_reverse(b_, v, w);
}

// LRM 11.4.14.2.
llvm::Value* BodyEmitter::reverse_blocks(llvm::Value* v, uint32_t w, uint32_t slice) {
    return peepholes::reverse_blocks(b_, v, w, slice);
}

void BodyEmitter::lower_stream_op(Index i) {
    const uint32_t imm  = ir_->payload(i).imm;
    const auto     site = [&] { return alloc_site_global(loc_text(i), "stream"); };
    switch (imm & ((1u << stream_step::kind_bits) - 1)) {
        case stream_step::begin:
            b_.CreateCall(RUNTIME_FN(rt_stream_begin), { site() });
            return;
        case stream_step::end:
            b_.CreateCall(RUNTIME_FN(rt_stream_end), {});
            return;
        case stream_step::join:
            b_.CreateCall(RUNTIME_FN(rt_stream_join), { site() });
            return;
        case stream_step::reorder:
            b_.CreateCall(RUNTIME_FN(rt_stream_reorder), { b_.getInt32(imm >> stream_step::kind_bits), site() });
            return;
        case stream_step::settle:
            b_.CreateCall(RUNTIME_FN(rt_stream_settle), { site() });
            return;
        case stream_step::trial_begin:
            assert(!in_trial_ && "a trial holds no other");
            in_trial_      = true;
            silent_before_ = std::exchange(silent_stores_, true);
            return;
        case stream_step::trial_end:
            assert(in_trial_);
            in_trial_      = false;
            silent_stores_ = silent_before_;
            return;
        default:
            internal_error("internal: unknown stream step");
    }
}

BodyEmitter::StreamElements BodyEmitter::stream_elements(Ref array) {
    return stream_layout(std::get<Type>(mod_.pool.get(array)).element);
}

BodyEmitter::StreamElements BodyEmitter::stream_layout(Ref element) {
    const Layout       lay     = mod_.pool.layout(element);
    const FieldLayout& planes  = layout_of(design_.agg_leaf_slot_ty(element));
    return { b_.getInt64(planes.extent().bytes),
             b_.getInt32(lay.width == 0 ? 1 : lay.width),
             b_.getInt32(planes.size() > 1 ? static_cast<uint32_t>(planes.offset(1)) : 0),
             b_.getInt32(lay.domain == Domain::Four ? 1 : 0) };
}

std::pair<llvm::Value*, llvm::Value*> BodyEmitter::stream_run(const StreamInfo& info, Ref array) {
    const Type&     t      = std::get<Type>(mod_.pool.get(array));
    const ValueType first  = type_of(info.first);
    const uint32_t  width  = std::max(first.width, 64u) + 2;
    llvm::Value*    at     = cast(must_of(info.first), width, true);
    const auto      number = [&](int64_t v) { return llvm::ConstantInt::getSigned(int_ty(width), v); };
    if (t.kind == Type::Kind::UnpackedArray) {
        at = t.left <= t.right ? b_.CreateSub(at, number(t.left)) : b_.CreateSub(number(t.left), at);
    }
    // Further out than any array reaches, and no sum with a count overflows.
    constexpr int64_t far = int64_t{ 1 } << 62;
    at                    = smin(smax(at, number(-far)), number(far));
    return { b_.CreateTrunc(at, b_.getInt64Ty()), must_of(info.count) };
}

// One call appends the elements of the array at `place_of`, of type `type`, read where they lie.
void BodyEmitter::put_stream_array(Index place_of, Ref type, const StreamInfo& info, llvm::Value* site) {
    const Guarded g = place(place_of, Access::Read);
    emit_bounds_reports(g, /*writes=*/false);
    const Type&          t = std::get<Type>(mod_.pool.get(g.type));
    const StreamElements e = stream_elements(g.type);
    llvm::Value*         data;
    llvm::Value*         head = b_.getInt64(0);
    llvm::Value*         cap;
    llvm::Value*         size;
    if (t.kind == Type::Kind::UnpackedArray) {
        // Storage runs from the left bound, whichever way the range counts. A slice's storage is
        // that of the array it is cut from, from its own first element; only `type` has its length.
        data = agg_read_ptr(g, g.type);
        size = cap = b_.getInt64(array_dim(std::get<Type>(mod_.pool.get(type))));
    } else {
        const SequenceFields s = load_sequence(lv_handle_ptr(g, HandleUse::Read), g.type);
        data                   = s.data;
        size                   = s.len;
        head                   = s.ring ? s.ring->head : head;
        cap                    = s.ring ? s.ring->cap : s.len;
    }
    llvm::Value* first = b_.getInt64(0);
    llvm::Value* count = size;
    if (info.kind == StreamInfo::Kind::Run) {
        std::tie(first, count) = stream_run(info, type);
    }
    b_.CreateCall(RUNTIME_FN(rt_stream_put_array),
                  { data, head, cap, size, first, count, e.stride, e.width, e.z_off, e.four_state, site });
}

void BodyEmitter::lower_stream_fill(Index i) {
    const auto&      p    = ir_->payload(i).op_extra;
    const StreamInfo info = ir_->extra_data<StreamInfo>(p.extra);
    const bool       run  = info.kind == StreamInfo::Kind::Run;
    const Guarded    g    = place(p.op, Access::Create);
    if (info.kind == StreamInfo::Kind::String) {
        llvm::Value* snap = str_chg_snapshot(g);
        b_.CreateCall(RUNTIME_FN(rt_stream_fill_string),
                      { lv_string_ptr(g, StringUse::Write),
                        must_of(info.pos),
                        must_of(info.count),
                        alloc_site_global(loc_text(i), "string") });
        str_chg_after(g, snap);
        return;
    }
    // A whole array is filled only in a temporary, where nothing is woken or marked changed.
    if (!run && (g.valid() != nullptr || g.ref_wake_fn != nullptr || g.chg != nullptr ||
                 (g.is_signal && design_.signal_has_waiters(g.sig)))) {
        internal_error("internal: stream_fill into storage that is not a temporary");
    }
    const Type&          t = std::get<Type>(mod_.pool.get(g.type));
    const StreamElements e = stream_elements(g.type);
    llvm::Value*         data;
    llvm::Value*         head = b_.getInt64(0);
    llvm::Value*         cap;
    llvm::Value*         size;
    if (t.kind == Type::Kind::UnpackedArray && !run) {
        data = agg_read_ptr(g, g.type);
        size = cap = b_.getInt64(array_dim(t));
    } else if (t.kind == Type::Kind::DynArray || (t.kind == Type::Kind::Queue && run)) {
        // A write to elements is a change of the container (LRM 9.4.3).
        llvm::Value* const   handle = lv_handle_ptr(g, run ? HandleUse::Mutate : HandleUse::Read);
        const SequenceFields s      = load_sequence(handle, g.type);
        data                        = s.data;
        size                        = s.len;
        head                        = s.ring ? s.ring->head : head;
        cap                         = s.ring ? s.ring->cap : s.len;
    } else {
        internal_error("internal: stream_fill into an array it has no form for");
    }
    // The value sweep keeps the z word of what a stream fills (mark_never_z).
    const Layout element = mod_.pool.layout(t.element);
    if (info.two_state == 0 && element.domain == Domain::Four && !element.may_z) {
        internal_error("internal: stream_fill into 4-state elements without a z word");
    }
    llvm::Value* first = b_.getInt64(0);
    llvm::Value* count = size;
    if (run) {
        std::tie(first, count) = stream_run(info, g.type);
    }
    b_.CreateCall(RUNTIME_FN(rt_stream_fill),
                  { must_of(info.pos),
                    data,
                    head,
                    cap,
                    size,
                    first,
                    count,
                    e.stride,
                    e.width,
                    e.z_off,
                    e.four_state,
                    b_.getInt32(info.two_state) });
}

// A packed value reaches and leaves a stream buffer as an array of one element, in the layout it
// is stored in, so that its planes are not taken apart here.
BodyEmitter::StreamCell BodyEmitter::stream_cell(uint32_t width, bool four_state, bool has_z, const char* name) {
    const uint32_t values = plane_bytes(four_state ? 2 * width : width);
    const uint32_t bytes  = values + (has_z ? plane_bytes(width) : 0);
    llvm::Value*   buf    = entry_alloca(llvm::ArrayType::get(b_.getInt8Ty(), bytes), name);
    return { .data   = buf,
             .z      = has_z ? b_.CreateConstInBoundsGEP1_64(b_.getInt8Ty(), buf, values) : nullptr,
             .layout = { b_.getInt64(bytes),
                         b_.getInt32(width),
                         b_.getInt32(has_z ? values : 0),
                         b_.getInt32(four_state ? 1 : 0) } };
}

void BodyEmitter::lower_stream_put(Index i) {
    const Index      op   = ir_->payload(i).op_extra.op;
    const StreamInfo info = ir_->extra_data<StreamInfo>(ir_->payload(i).op_extra.extra);
    llvm::Value*     site = alloc_site_global(loc_text(i), "stream");
    if (info.kind != StreamInfo::Kind::Value) {
        const Ref        placed = place_type(mod_, cur_fn_, *ir_, op);
        const Type::Kind kind   = std::get<Type>(mod_.pool.get(placed)).kind;
        if (kind == Type::Kind::UnpackedArray || kind == Type::Kind::Queue || kind == Type::Kind::DynArray) {
            put_stream_array(op, placed, info, site);
        } else {
            const Guarded g = place(op, Access::Read);
            emit_bounds_reports(g, /*writes=*/false);
            put_stream_elements(agg_read_ptr(g, g.type), stream_layout(g.type), site);
        }
        return;
    }
    const ValueType t = type_of(op);
    if (t.is_string) {
        b_.CreateCall(RUNTIME_FN(rt_stream_put_string), { str_of(op), site });
        return;
    }
    const Plane      v    = value_of(op);
    const StreamCell cell = stream_cell(t.width, t.four_state, t.four_state && v.z != nullptr, "stream.put");
    b_.CreateAlignedStore(v.mm, cell.data, llvm::Align(1));
    if (cell.z != nullptr) {
        b_.CreateAlignedStore(v.z, cell.z, llvm::Align(1));
    }
    put_stream_elements(cell.data, cell.layout, site);
}

void BodyEmitter::put_stream_elements(llvm::Value* data, const StreamElements& e, llvm::Value* site) {
    llvm::Value* one = b_.getInt64(1);
    b_.CreateCall(
      RUNTIME_FN(rt_stream_put_array),
      { data, b_.getInt64(0), one, one, b_.getInt64(0), one, e.stride, e.width, e.z_off, e.four_state, site });
}

void BodyEmitter::lower_stream_get(Index i) {
    const Inst::Payload& p    = ir_->payload(i);
    const ValueType      to   = value_type_of(mod_.pool, p.op_type.type);
    const StreamCell     cell = stream_cell(to.width, to.four_state, to.four_state, "stream.get");
    llvm::Value*         one  = b_.getInt64(1);
    const auto&          e    = cell.layout;
    b_.CreateCall(RUNTIME_FN(rt_stream_fill),
                  { must_of(p.op_type.op),
                    cell.data,
                    b_.getInt64(0),
                    one,
                    one,
                    b_.getInt64(0),
                    one,
                    e.stride,
                    e.width,
                    e.z_off,
                    e.four_state,
                    b_.getInt32(0) });
    const auto load = [&](llvm::Value* at, uint32_t bits) {
        return b_.CreateAlignedLoad(int_ty(bits), at, llvm::Align(1));
    };
    set_value(i,
              to.four_state ? Plane{ load(cell.data, 2 * to.width), load(cell.z, to.width) }
                            : known_plane(load(cell.data, to.width), false));
}

Plane BodyEmitter::lower_stream_reverse(Plane v, bool four, uint32_t slice) {
    const uint32_t w = width_of(v, four);
    if (!four) {
        return two_val(reverse_blocks(v.mm, w, slice));
    }
    return packed(reverse_blocks(must_of(v, four), w, slice), reverse_blocks(may_of(v, four), w, slice),
                  reverse_blocks(z_of(v, four), w, slice));
}

// LRM 11.4.12.1. Multiply for <=1 word parts; doubling chain for wider parts.
llvm::Value* BodyEmitter::replicate(llvm::Value* v, uint32_t pw, uint32_t count) {
    return peepholes::replicate(b_, v, pw, count);
}

Plane BodyEmitter::lower_repl(Plane v, bool four, uint32_t part_width, uint32_t count) {
    // TODO: `{0{x}}` returns a 1-bit zero instead of a 0-width value.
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
