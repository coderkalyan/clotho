#include "BodyEditor.h"

#include <array>
#include <bit>
#include <cassert>

namespace clotho::ir {
namespace {

template<ExtraPayload T>
ExtraIndex add_extra(std::vector<uint32_t>& extra, const T& value) {
    constexpr size_t n     = sizeof(T) / sizeof(uint32_t);
    const auto       words = std::bit_cast<std::array<uint32_t, n>>(value);
    const auto       start = static_cast<uint32_t>(extra.size());
    extra.insert(extra.end(), words.begin(), words.end());
    return static_cast<ExtraIndex>(start);
}

ExtraSlice add_slice(std::vector<uint32_t>& extra, std::span<const Index> indices) {
    const auto start = static_cast<uint32_t>(extra.size());
    for (const Index i : indices) {
        extra.push_back(static_cast<uint32_t>(i));
    }
    return { static_cast<ExtraIndex>(start), static_cast<ExtraIndex>(extra.size()) };
}

// The shape of an instruction the editor can copy.
enum class Shape : uint8_t { None, Leaf, Load, Unary, Binary, OpType, Repl, Concat };

Shape shape_of(Inst::Tag t) {
    using T = Inst::Tag;
    switch (t) {
        case T::Constant:
        case T::Signal:
            return Shape::Leaf;
        case T::Load:
            return Shape::Load;
        case T::Lnot:
        case T::Bnot:
        case T::RedAnd:
        case T::RedOr:
        case T::RedXor:
        case T::IsUnknown:
            return Shape::Unary;
        case T::Eq:
        case T::Ne:
        case T::CaseEq:
        case T::CasezEq:
        case T::CasexEq:
        case T::WildEq:
        case T::Land:
        case T::Lor:
        case T::Band:
        case T::Bor:
        case T::Bxor:
        case T::ULt:
        case T::SLt:
        case T::ULe:
        case T::SLe:
        case T::UGt:
        case T::SGt:
        case T::UGe:
        case T::SGe:
            return Shape::Binary;
        case T::ToFour:
        case T::ToTwo:
        case T::ZExt:
        case T::SExt:
        case T::Trunc:
            return Shape::OpType;
        case T::Repl:
            return Shape::Repl;
        case T::Concat:
            return Shape::Concat;
        default:
            return Shape::None;
    }
}

// The operands of a copyable instruction, or false when it is not one.
bool operands_of(const Ir& ir, Index i, std::vector<Index>& out) {
    out.clear();
    const Inst::Payload& p = ir.payload(i);
    switch (shape_of(ir.tag(i))) {
        case Shape::Leaf:
            return true;
        case Shape::Load:
            // Only a whole signal: a select would need its own operands copied.
            out.push_back(p.unary);
            return ir.tag(p.unary) == Inst::Tag::Signal;
        case Shape::Unary:
            out.push_back(p.unary);
            return true;
        case Shape::Binary:
            out.push_back(p.binary.l);
            out.push_back(p.binary.r);
            return true;
        case Shape::OpType:
            out.push_back(p.op_type.op);
            return true;
        case Shape::Repl:
            out.push_back(p.repl.value);
            return true;
        case Shape::Concat: {
            const ExtraSlice parts = ir.extra_data<ExtraSlice>(p.extra);
            for (const Index o : ir.region(parts)) {
                out.push_back(o);
            }
            return true;
        }
        case Shape::None:
            return false;
    }
    return false;
}

} // namespace

BodyEditor::BodyEditor(const Ir& body, InternPool& pool)
  : base_(&body)
  , pool_(&pool)
  , tags_(body.tags_.data(), body.tags_.data() + body.tags_.size())
  , payloads_(body.payloads_.data(), body.payloads_.data() + body.payloads_.size())
  , locs_(body.locs_.data(), body.locs_.data() + body.locs_.size())
  , extra_(body.extra_.data(), body.extra_.data() + body.extra_.size()) {}

Index BodyEditor::emit(Inst::Tag tag, const Inst::Payload& payload, SourceLoc loc) {
    tags_.push_back(tag);
    payloads_.push_back(payload);
    locs_.push_back(loc);
    const auto i = static_cast<Index>(tags_.size() - 1);
    added_.push_back(i);
    return i;
}

std::optional<Index> BodyEditor::copy_value(const Ir& src, Index v, std::vector<Signal>& loaded) {
    // The values to copy, operands first. Checked whole before anything is
    // emitted, so a value that cannot be copied leaves the body as it was.
    std::vector<Index>                     order;
    std::vector<Index>                     stack{ v };
    std::vector<Index>                     ops;
    ankerl::unordered_dense::set<uint32_t> seen;
    // Each instruction is visited once, so the walk is bounded by the body.
    uint32_t steps = 0;
    while (!stack.empty()) {
        const Index i = stack.back();
        ++steps;
        assert(steps <= 4 * src.inst_count() + 4 && "a value expression is a DAG");
        if (copied_.contains({ &src, static_cast<uint32_t>(i) })) {
            stack.pop_back();
            continue;
        }
        if (!operands_of(src, i, ops)) {
            return std::nullopt;
        }
        bool ready = true;
        for (const Index o : ops) {
            if (!copied_.contains({ &src, static_cast<uint32_t>(o) }) && !seen.contains(static_cast<uint32_t>(o))) {
                stack.push_back(o);
                ready = false;
            }
        }
        if (ready) {
            stack.pop_back();
            if (seen.insert(static_cast<uint32_t>(i)).second) {
                order.push_back(i);
            }
        }
    }
    // `order` lists each value after its operands. A value pushed twice before it
    // was ready is listed once, by `seen`.
    std::vector<Index> mapped;
    for (const Index i : order) {
        if (copied_.contains({ &src, static_cast<uint32_t>(i) })) {
            continue;
        }
        (void)operands_of(src, i, ops);
        mapped.clear();
        for (const Index o : ops) {
            mapped.push_back(copied_.at({ &src, static_cast<uint32_t>(o) }));
        }
        Inst::Payload p = src.payload(i);
        switch (shape_of(src.tag(i))) {
            case Shape::Leaf:
                break;
            case Shape::Load:
            case Shape::Unary:
                p.unary = mapped[0];
                break;
            case Shape::Binary:
                p.binary.l = mapped[0];
                p.binary.r = mapped[1];
                break;
            case Shape::OpType:
                p.op_type.op = mapped[0];
                break;
            case Shape::Repl:
                p.repl.value = mapped[0];
                break;
            case Shape::Concat: {
                const ExtraSlice slice = add_slice(extra_, mapped);
                p.extra                = add_extra(extra_, slice);
                break;
            }
            case Shape::None:
                assert(false && "checked above");
                break;
        }
        if (src.tag(i) == Inst::Tag::Signal) {
            loaded.push_back(p.signal);
        }
        copied_.emplace(Key{ &src, static_cast<uint32_t>(i) }, emit(src.tag(i), p, src.loc(i)));
    }
    return copied_.at({ &src, static_cast<uint32_t>(v) });
}

Index BodyEditor::logic_and(Index a, Index b) {
    return emit(Inst::Tag::Land, Inst::Payload{ .binary = { a, b } }, SourceLoc{ 0 });
}

Index BodyEditor::logic_or(Index a, Index b) {
    return emit(Inst::Tag::Lor, Inst::Payload{ .binary = { a, b } }, SourceLoc{ 0 });
}

Index BodyEditor::case_equal(Index value, uint32_t width, bool four_state, uint64_t key) {
    const Ref   type = pool_->int_type(width, four_state);
    const Index k    = emit(Inst::Tag::Constant, Inst::Payload{ .ref = pool_->put_int(type, key) }, SourceLoc{ 0 });
    return emit(Inst::Tag::CaseEq, Inst::Payload{ .binary = { value, k } }, SourceLoc{ 0 });
}

Index BodyEditor::load_signal(Signal s) {
    const Index place = emit(Inst::Tag::Signal, Inst::Payload{ .signal = s }, SourceLoc{ 0 });
    return emit(Inst::Tag::Load, Inst::Payload{ .unary = place }, SourceLoc{ 0 });
}

Index BodyEditor::is_unknown(Index a) {
    return emit(Inst::Tag::IsUnknown, Inst::Payload{ .unary = a }, SourceLoc{ 0 });
}

Index BodyEditor::logic_not(Index a) {
    return emit(Inst::Tag::Lnot, Inst::Payload{ .unary = a }, SourceLoc{ 0 });
}

// `flag = 1`: the place, the constant and the store, in the order they run.
std::array<Index, 3> BodyEditor::set_flag(Signal flag) {
    const Index place = emit(Inst::Tag::Signal, Inst::Payload{ .signal = flag }, SourceLoc{ 0 });
    const Index one =
      emit(Inst::Tag::Constant, Inst::Payload{ .ref = pool_->put_int(pool_->bit_type, 1) }, SourceLoc{ 0 });
    const ExtraIndex extra = add_extra(extra_, WriteInfo{ {}, one });
    const Index      store = emit(Inst::Tag::Write, Inst::Payload{ .op_extra = { place, extra } }, SourceLoc{ 0 });
    return { place, one, store };
}

Ir BodyEditor::guard(Index open, Signal flag) && {
    (void)set_flag(flag);
    const ExtraSlice then_   = base_->root_;
    const ExtraSlice empty   = add_slice(extra_, {});
    const ExtraIndex regions = add_extra(extra_, Regions{ then_, empty, 0 });
    (void)emit(Inst::Tag::Cond, Inst::Payload{ .op_extra = { open, regions } }, SourceLoc{ 0 });
    const ExtraSlice root = add_slice(extra_, added_);
    return Ir(*base_->pool_,
              std::move(tags_),
              std::move(payloads_),
              std::move(locs_),
              base_->ends_,
              base_->override_marks_,
              std::move(extra_),
              root);
}

Ir BodyEditor::prefixed(Signal flag) && {
    (void)set_flag(flag);
    std::vector<Index> all = added_;
    for (const Index i : base_->region(base_->root_)) {
        all.push_back(i);
    }
    const ExtraSlice root = add_slice(extra_, all);
    return Ir(*base_->pool_,
              std::move(tags_),
              std::move(payloads_),
              std::move(locs_),
              base_->ends_,
              base_->override_marks_,
              std::move(extra_),
              root);
}

} // namespace clotho::ir
