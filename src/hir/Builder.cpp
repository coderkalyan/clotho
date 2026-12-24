#include "hir/Builder.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iterator>
#include <span>
#include <vector>

#include "ir/BuilderImpl.h"

template class clotho::ir::BasicBuilder<clotho::hir::Inst>;

namespace clotho::hir {

namespace {

inline constexpr size_t kSharedOpcodes = 0
#define OPCODE(...) +1
#include "ir/Opcodes.def"
#undef OPCODE
  ;

// finish() gives every instruction the MIR opcode of the same number.
static_assert(std::size(opcode_table) == kSharedOpcodes, "an opcode only HIR has needs a conversion");

// One value says that a record names no instruction, whatever the member.
static_assert(ir::kNoWaitHandle == ir::kNoIndex && ir::kNoFormatValue == ir::kNoIndex);

// The members of a payload record that name no instruction. A record may hold no other
// type the conversion does not handle: one it skipped would keep its HIR index.
template<class T>
concept NamesNoInstruction = (std::is_enum_v<T> && !std::is_same_v<T, ir::Index>) || std::is_integral_v<T> ||
                             std::is_same_v<T, ir::LayoutSignal> || std::is_same_v<T, ir::TickScale>;

// Converts the instruction indices an HIR body holds to those of its MIR body, whose extra
// table starts as a copy of the HIR one. It reads the HIR table and writes the MIR one, so
// a word two records view is converted once however often it is visited.
class Conversion {
public:
    Conversion(std::span<const uint32_t> from, std::vector<uint32_t>& to, size_t insts)
      : from_(from)
      , to_(to) {
        mir_.reserve(insts);
    }

    // Record that the next HIR instruction computes what the MIR instruction `mir` does.
    void add(ir::Index mir) {
        mir_.push_back(mir);
    }

    // The MIR index of the HIR index `i`; kNoIndex names no instruction and stays.
    ir::Index operator()(ir::Index i) const {
        if (i == ir::kNoIndex) {
            return i;
        }
        assert(static_cast<uint32_t>(i) < mir_.size() && "an instruction names one that does not precede it");
        return mir_[static_cast<uint32_t>(i)];
    }

    // A run of operands.
    void operands(ir::ExtraSlice s) {
        for (auto w = static_cast<uint32_t>(s.start); w < static_cast<uint32_t>(s.end); ++w) {
            to_[w] = static_cast<uint32_t>((*this)(static_cast<ir::Index>(from_[w])));
        }
    }

    // A region: the MIR list of what its members were converted to.
    ir::ExtraSlice region(ir::ExtraSlice r) {
        operands(r);
        return r;
    }

    // The record of type R at `at`, and those of its runs.
    template<class R>
    void record(ir::ExtraIndex at) {
        R    value   = ir::decode_extra<R>(from_, at);
        bool rewrite = false;
        ir::for_each_field(value, [&]<class T>(T& field) {
            if constexpr (std::is_same_v<T, ir::Index>) {
                field   = (*this)(field);
                rewrite = true;
            } else if constexpr (std::is_same_v<T, ir::RegionValue> || std::is_same_v<T, ir::VifValue>) {
                field.value = (*this)(field.value);
                rewrite     = true;
            } else if constexpr (std::is_same_v<T, ir::ExtraSlice>) {
                field   = region(field);
                rewrite = true;
            } else if constexpr (std::is_same_v<T, ir::ExtraRun<ir::Index>>) {
                operands(field);
            } else if constexpr (requires { T::element::fields; }) {
                constexpr uint32_t words = sizeof(typename T::element) / sizeof(uint32_t);
                for (auto w = static_cast<uint32_t>(field.start); w < static_cast<uint32_t>(field.end); w += words) {
                    record<typename T::element>(static_cast<ir::ExtraIndex>(w));
                }
            } else if constexpr (requires { typename T::element; }) {
                static_assert(NamesNoInstruction<typename T::element>, "a run the conversion does not map");
            } else {
                static_assert(NamesNoInstruction<T>, "a record member the conversion does not map");
            }
        });
        if (rewrite) {
            ir::encode_extra(to_, at, value);
        }
    }

private:
    std::span<const uint32_t> from_;
    // The vector itself: a MIR emit function may grow it.
    std::vector<uint32_t>& to_;
    // MIR index of each HIR instruction converted so far.
    std::vector<ir::Index> mir_;
};

} // namespace

void Builder::rollback(Mark m) {
    // Regions nest within one member's emission, so an abandoned run can only
    // have left regions OPEN, never closed one that was open at the mark. If that
    // is violated the mark is not a prefix of the current state and truncating
    // would splice unrelated instructions into a live region.
    assert(region_starts_.size() >= m.regions);
    assert(tags_.size() >= m.insts);
    assert(extra_.size() >= m.extra);
    assert(scratch_.size() >= m.scratch);
    // The instruction columns are parallel, so a mark taken from one is a mark
    // for all three.
    assert(payloads_.size() == tags_.size());
    assert(locs_.size() == tags_.size());

    region_starts_.resize(m.regions);
    tags_.resize(m.insts);
    payloads_.resize(m.insts);
    locs_.resize(m.insts);
    // The abandoned run's extents would otherwise point at instructions the
    // next emission reuses those indices for.
    std::erase_if(ends_, [&](const auto& kv) { return kv.first >= m.insts; });
    // Nor may a mark of the abandoned run name an instruction of the next one.
    std::erase_if(override_marks_, [&](const auto& kv) { return kv.first >= m.insts; });
    extra_.resize(m.extra);
    scratch_.resize(m.scratch);
    // The memo covers instructions that no longer exist past the mark.
    types_.resize(std::min<size_t>(types_.size(), m.insts));
}

ir::Ir Builder::finish() {
    ir::Builder  mir(mod_);
    const size_t insts = tags_.size();
    mir.tags_.reserve(insts);
    mir.payloads_.reserve(insts);
    mir.locs_.reserve(insts);
    mir.scratch_.reserve(insts);
    // Names, keys and flags hold no index and stay where the records say they are.
    // mir.finish() appends the root region.
    mir.extra_.reserve(extra_.size() + scratch_.size());
    mir.extra_.assign(extra_.begin(), extra_.end());

    Conversion convert(extra_, mir.extra_, insts);
    for (size_t k = 0; k < insts; ++k) {
        const Tag             tag  = tags_[k];
        const ir::PayloadKind kind = ir::payload_kind(tag);
        ir::InstPayload       p    = payloads_[k];
        ir::for_each_payload_operand(
          kind,
          p,
          [&](ir::Index& op) { op = convert(op); },
          [&] {
              with_record(tag, [&]<class R>(std::type_identity<R>) { convert.record<R>(ir::record_at(kind, p)); });
          });
        convert.add(mir.emit({ static_cast<ir::Inst::Tag>(tag), p }, locs_[k]));
    }

    // emit() put every instruction in the open region; the root holds what this one's does.
    mir.scratch_.clear();
    for (const ir::Index i : scratch_) {
        mir.scratch_.push_back(convert(i));
    }
    mir.ends_.reserve(ends_.size());
    for (const auto& [i, end] : ends_) {
        mir.set_end(convert(static_cast<ir::Index>(i)), end);
    }
    mir.override_marks_.reserve(override_marks_.size());
    for (const auto& [i, mark] : override_marks_) {
        mir.override_marks_.emplace(
          static_cast<uint32_t>(convert(static_cast<ir::Index>(i))),
          ir::OverrideMark{ .kind = mark.kind, .state = convert(mark.state), .shadow = convert(mark.shadow) });
    }

    return mir.finish();
}

} // namespace clotho::hir
