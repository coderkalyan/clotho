#include "Ir.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <vector>

namespace clotho::ir {

namespace {

template<class T>
bool same_bytes(const Array<T>& a, const Array<T>& b) {
    return a.size() == b.size() && (a.size() == 0 || std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0);
}

} // namespace

bool Ir::operator==(const Ir& other) const {
    return pool_ == other.pool_ && static_cast<uint32_t>(root_.start) == static_cast<uint32_t>(other.root_.start) &&
           static_cast<uint32_t>(root_.end) == static_cast<uint32_t>(other.root_.end) &&
           same_bytes(tags_, other.tags_) && same_bytes(payloads_, other.payloads_) && same_bytes(locs_, other.locs_) &&
           same_bytes(extra_, other.extra_) && ends_ == other.ends_ && override_marks_ == other.override_marks_;
}

Index select_base(const Ir& ir, Index i) {
    switch (ir.tag(i)) {
        case Inst::Tag::BitSelect:
            return ir.payload(i).binary.l;
        case Inst::Tag::PartSelect:
        case Inst::Tag::DynPartSelect:
        case Inst::Tag::ElemSelect:
        case Inst::Tag::ArrSlice:
        case Inst::Tag::MemberSelect:
            return ir.payload(i).op_extra.op;
        default:
            return kNoIndex;
    }
}

Index written_place(const Ir& ir, Index i) {
    switch (ir.tag(i)) {
        case Inst::Tag::Store:
        case Inst::Tag::StoreNb:
            return ir.payload(i).binary.l;
        case Inst::Tag::AggCopy:
            return ir.payload(i).op_extra.op;
        default:
            return kNoIndex;
    }
}

LvalueRoot lvalue_root(const Ir& ir, Index lv) {
    bool whole = true;
    for (Index base = select_base(ir, lv); base != kNoIndex; base = select_base(ir, lv)) {
        lv    = base;
        whole = false;
    }
    return { lv, whole };
}

namespace {

// Overwrite the record at `at` in a copied extra table.
template<ExtraPayload T>
void put_extra(std::vector<uint32_t>& extra, ExtraIndex at, const T& value) {
    constexpr size_t n     = sizeof(T) / sizeof(uint32_t);
    const auto       words = std::bit_cast<std::array<uint32_t, n>>(value);
    std::copy(words.begin(), words.end(), extra.begin() + static_cast<uint32_t>(at));
}

// The family of a handle, by its type.
constexpr HandleFamily family_of(Signal) {
    return HandleFamily::Signal;
}
constexpr HandleFamily family_of(LayoutSignal) {
    return HandleFamily::Layout;
}
constexpr HandleFamily family_of(FunctionId) {
    return HandleFamily::Function;
}
constexpr HandleFamily family_of(IfaceScopeId) {
    return HandleFamily::IfaceScope;
}
constexpr HandleFamily family_of(MonitorId) {
    return HandleFamily::Monitor;
}
constexpr HandleFamily family_of(CoverTypeId) {
    return HandleFamily::CoverType;
}
constexpr HandleFamily family_of(DisableTarget) {
    return HandleFamily::DisableTarget;
}

template<class T>
concept Handle = requires(T h) { family_of(h); };

// `h` mapped through `m`; a sentinel names nothing and stays as it is.
template<Handle H>
H mapped(HandleMapper& m, H h) {
    if constexpr (std::is_same_v<H, DisableTarget>) {
        if (h == kNoDisableTarget || h == kDisableOwnTarget) {
            return h;
        }
    }
    if constexpr (std::is_same_v<H, CoverTypeId>) {
        if (h == kNoCoverType) {
            return h;
        }
    }
    return std::bit_cast<H>(m.map(family_of(h), std::bit_cast<uint32_t>(h)));
}

// Maps the handles of the record at `at`, and of its runs, reading them from `from` and
// writing them to `to`: a record two instructions share is mapped once, not twice.
template<class R>
void rebase_record(HandleMapper& m, std::span<const uint32_t> from, std::vector<uint32_t>& to, ExtraIndex at) {
    R record = decode_extra<R>(from, at);
    if constexpr (std::is_same_v<R, WaitEdge>) {
        // A wait on an event handle carries a placeholder signal that names nothing
        // (lower_event_list), so it stays as it is.
        if (record.handle != kNoWaitHandle) {
            return;
        }
    }

    bool rewrite = false;
    for_each_field(record, [&]<class T>(T& field) {
        if constexpr (Handle<T>) {
            field   = mapped(m, field);
            rewrite = true;
        } else if constexpr (requires { typename T::element; }) {
            using E          = typename T::element;
            const auto begin = static_cast<uint32_t>(field.start);
            const auto end   = static_cast<uint32_t>(field.end);
            if constexpr (std::is_same_v<E, FunctionId>) {
                for (uint32_t w = begin; w < end; ++w) {
                    to[w] = static_cast<uint32_t>(mapped(m, static_cast<FunctionId>(from[w])));
                }
            } else if constexpr (requires { E::fields; }) {
                for (uint32_t w = begin; w < end; w += sizeof(E) / sizeof(uint32_t)) {
                    rebase_record<E>(m, from, to, static_cast<ExtraIndex>(w));
                }
            }
        }
    });
    if (rewrite) {
        put_extra(to, at, record);
    }
}

} // namespace

Ir Ir::rebased(HandleMapper& m) const {
    // A reserved slot whose body was never built (a recovered lowering failure)
    // has no pool and nothing to rebase.
    if (pool_ == nullptr) {
        return Ir{};
    }

    std::vector<Inst::Tag>     tags(tags_.data(), tags_.data() + tags_.size());
    std::vector<Inst::Payload> payloads(payloads_.data(), payloads_.data() + payloads_.size());
    std::vector<SourceLoc>     locs(locs_.data(), locs_.data() + locs_.size());
    std::vector<uint32_t>      extra(extra_.data(), extra_.data() + extra_.size());

    // Records are read from this body and written into the copy.
    for (uint32_t i = 0; i < tags.size(); ++i) {
        const Inst::PayloadKind kind = payload_kind(tags[i]);
        Inst::Payload&          p    = payloads[i];
        if (kind == Inst::PayloadKind::Signal) {
            p.signal = mapped(m, p.signal);
        } else if (kind == Inst::PayloadKind::Label) {
            p.label = mapped(m, p.label);
        } else if (kind == Inst::PayloadKind::OpMonitor) {
            p.op_monitor.monitor = mapped(m, p.op_monitor.monitor);
        } else if (has_record(kind)) {
            with_record(tags[i], [&]<class R>(std::type_identity<R>) {
                rebase_record<R>(m, extra_raw(), extra, record_at(kind, p));
            });
        }
    }

    // The marks name instructions of this body, which a rebased copy keeps at the same indices.
    return Ir(*pool_, std::move(tags), std::move(payloads), std::move(locs), ends_, override_marks_, std::move(extra), root_);
}

} // namespace clotho::ir
