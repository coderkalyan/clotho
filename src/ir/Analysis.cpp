#include "Analysis.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

#include <ankerl/unordered_dense.h>

#include "Module.h"
#include "TypeModel.h"
#include "Typing.h"

namespace clotho::ir {

TagInfo tag_info(Inst::Tag tag) {
    // Named shorthands keep the table below scannable. `pure` is the comb-fusion
    // whitelist; `blocks` is the thunk-elision blacklist. Nothing is both: a
    // suspension point or a frame-resident RNG is never a pure value op.
    constexpr TagInfo none{};
    constexpr TagInfo pure{ .pure = true };
    constexpr TagInfo blocks{ .blocks_thunk = true };
    // `parks` is `blocks` plus a park (TagInfo::suspends); `arms` is a park that also arms
    // the process's wake word (TagInfo::arms_wake).
    constexpr TagInfo parks{ .blocks_thunk = true, .suspends = true };
    constexpr TagInfo arms{ .blocks_thunk = true, .arms_wake = true, .suspends = true };
    // `synth` is pure + maps to hardware, the common case for dataflow ops.
    // `hw` is synthesizable but not pure (the stores).
    constexpr TagInfo synth{ .pure = true, .synthesizable = true };
    constexpr TagInfo hw{ .synthesizable = true };

    switch (tag) {
        // -- Pure AND synthesizable: ordinary hardware dataflow. --
        case Inst::Tag::Constant:
        case Inst::Tag::Arg:
        case Inst::Tag::Signal:
        case Inst::Tag::Local:
        case Inst::Tag::BitSelect:
        case Inst::Tag::PartSelect:
        case Inst::Tag::DynPartSelect:
        case Inst::Tag::ElemSelect:
        case Inst::Tag::ArrSlice:
        case Inst::Tag::Add:
        case Inst::Tag::Sub:
        case Inst::Tag::Mul:
        case Inst::Tag::UDiv:
        case Inst::Tag::SDiv:
        case Inst::Tag::UMod:
        case Inst::Tag::SMod:
        case Inst::Tag::Pow:
        case Inst::Tag::Band:
        case Inst::Tag::Bor:
        case Inst::Tag::Bxor:
        case Inst::Tag::Bxnor:
        case Inst::Tag::WireRes:
        case Inst::Tag::WandRes:
        case Inst::Tag::WorRes:
        case Inst::Tag::Bnot:
        case Inst::Tag::RedAnd:
        case Inst::Tag::RedOr:
        case Inst::Tag::RedXor:
        case Inst::Tag::Ctz:
        case Inst::Tag::Clz:
        case Inst::Tag::CountBits:
        case Inst::Tag::OneHot:
        case Inst::Tag::OneHot0:
        case Inst::Tag::Sll:
        case Inst::Tag::Srl:
        case Inst::Tag::Sra:
        case Inst::Tag::Eq:
        case Inst::Tag::Ne:
        case Inst::Tag::ULt:
        case Inst::Tag::SLt:
        case Inst::Tag::ULe:
        case Inst::Tag::SLe:
        case Inst::Tag::UGt:
        case Inst::Tag::SGt:
        case Inst::Tag::UGe:
        case Inst::Tag::SGe:
        case Inst::Tag::CaseEq:
        case Inst::Tag::CasezEq:
        case Inst::Tag::CasexEq:
        case Inst::Tag::WildEq:
        case Inst::Tag::InsideSet:
        case Inst::Tag::Land:
        case Inst::Tag::Lor:
        case Inst::Tag::Lnot:
        case Inst::Tag::Limplies:
        case Inst::Tag::Lequiv:
        case Inst::Tag::Select:
        case Inst::Tag::SelectLazy:
        case Inst::Tag::Concat:
        case Inst::Tag::Repl:
        case Inst::Tag::StreamReverse:
        case Inst::Tag::ZExt:
        case Inst::Tag::SExt:
        case Inst::Tag::Trunc:
        case Inst::Tag::ToFour:
        case Inst::Tag::ToTwo:
        case Inst::Tag::Cond:
        case Inst::Tag::Switch:
        case Inst::Tag::Loop:
        case Inst::Tag::Break:
        case Inst::Tag::Continue:
        case Inst::Tag::Clog2:
            return synth;

        // -- Pure but NOT hardware: real/float math has no bit-level meaning
        // here, $isunknown is an X query synthesis has no answer for, and
        // strength / pull resolution is not target-independent. --
        case Inst::Tag::StrengthRes:
        case Inst::Tag::IsUnknown:
        case Inst::Tag::FAdd:
        case Inst::Tag::FSub:
        case Inst::Tag::FMul:
        case Inst::Tag::FDiv:
        case Inst::Tag::FPow:
        case Inst::Tag::FNeg:
        case Inst::Tag::FEq:
        case Inst::Tag::FNe:
        case Inst::Tag::FLt:
        case Inst::Tag::FLe:
        case Inst::Tag::FGt:
        case Inst::Tag::FGe:
        case Inst::Tag::UItoF:
        case Inst::Tag::SItoF:
        case Inst::Tag::FtoI:
        case Inst::Tag::FtoITrunc:
        case Inst::Tag::FBitcast:
        case Inst::Tag::FResize:
        case Inst::Tag::RealMathUnary:
        case Inst::Tag::RealMathBinary:
        case Inst::Tag::NetPull:
            return pure;

        // -- Blocks thunk elision, and parks without arming the wake word. --
        // A `#delay`, a task call (the callee may park) and a fork (its join).
        case Inst::Tag::Delay:
        case Inst::Tag::TaskCall:
        case Inst::Tag::TaskCallVirtual:
        case Inst::Tag::Fork:
            return parks;

        // -- Unconditionally blocks thunk elision. --
        // Scheduling side effects. A named-event trigger
        // wakes waiters and `.triggered` reads per-event state, both outside the
        // pure-function-of-signal-reads model thunk elision assumes.
        case Inst::Tag::EventNew:
        case Inst::Tag::EventTrigger:
        case Inst::Tag::EventTriggerNb:
        case Inst::Tag::EventTriggerNbDelayed:
        case Inst::Tag::EventTriggerNbEvent:
        case Inst::Tag::EventTriggered:
        // Frame-resident RNG: the per-process stream lives in the coroutine frame
        // (LRM 18.13 thread stability), which an elided coroutine has no room for.
        // $random / $dist_* stay eligible -- explicit seed var or global stream.
        case Inst::Tag::Urandom:
        case Inst::Tag::UrandomSeeded:
        case Inst::Tag::UrandomRange:
        // Shuffle draws from the same state for the same reason; the other
        // container-ordering methods stay eligible. NOTE: this covers a body that
        // draws ITSELF. A process that reaches a draw only through a call is
        // excluded by the backend (compute_fusion_groups), which is where the
        // call graph is.
        case Inst::Tag::DynArrayShuffle:
        case Inst::Tag::QueueShuffle:
        // Deferred stores need a record slot anchored on the coroutine.
        case Inst::Tag::StoreNbDelay:
        case Inst::Tag::StoreInertialDelay:
        case Inst::Tag::StoreNbEvent:
        // $strobe's pended body is ramped from the process's own thread state
        // (proc_arg, callee_home), and a reactive pend ramps its action block the
        // same way.
        case Inst::Tag::StrobePend:
        case Inst::Tag::ReactivePend:
        // An `expect`'s wake pushes onto the reactive ring from an Observed body
        // (ExpectWake), which is not a pure function of the signals a thunk reads.
        case Inst::Tag::ExpectWake:
        // Process control (LRM 9.7). Every one of these needs the calling thread's
        // control block, which a thunk-elided group does not have (no frame, no
        // handle -- docs/design/processes.md). So the whole family forces a
        // real coroutine rather than testing the payload: a body that mentions
        // `process` at all is testbench code, never the sensitivity-driven RTL shape
        // thunk elision targets. ProcWait, which parks, is in the group below.
        case Inst::Tag::ProcQuery:
        case Inst::Tag::ProcCtl:
        // The wait queue of a built-in `semaphore` / `mailbox` (LRM 15.3, 15.4).
        // SyncCtl leaves or wakes a queue, and both need the frame the waiter node
        // lives in, so neither can appear in a thunk-elided group either
        // (docs/design/events.md). SyncWait, which parks, is in
        // the group below.
        case Inst::Tag::SyncCtl:
        // Functional coverage (LRM 19). Sampling calls into the coverage runtime and
        // is testbench code by construction, never the sensitivity-driven RTL shape
        // thunk elision targets, so the family blocks elision rather than being
        // modelled (docs/design/functional-coverage.md).
        case Inst::Tag::CoverQuery:
        case Inst::Tag::CoverCtl:
            return blocks;

        // -- Blocks thunk elision, parks, and arms the wake word. --
        // Each parks the process in a queue of its own and stores 0 into its wake word
        // first (TagInfo::arms_wake). A `#delay`, a join and a task call also park,
        // but leave the word set, so they are `parks` above.
        //   Wait: an event control, or a `wait` (a loop around one).
        //   ExpectWait: an `expect` (LRM 16.17), in the queue of its monitor.
        //   ProcWait: `wait fork` and `await` (LRM 9.6.1, 9.7), whose waiters are lists
        //     of the thread control block.
        //   SyncWait: the wait queue of a built-in `semaphore` / `mailbox`.
        case Inst::Tag::Wait:
        case Inst::Tag::ExpectWait:
        case Inst::Tag::ProcWait:
        case Inst::Tag::SyncWait:
            return arms;

        // -- Synthesizable but not pure: the assignments, and the aggregate
        // accessors they assign through. --
        case Inst::Tag::Load:
        case Inst::Tag::Store:
        case Inst::Tag::StoreNb:
        case Inst::Tag::MemberSelect:
        case Inst::Tag::AggCopy:
        case Inst::Tag::AggEq:
        case Inst::Tag::Ret:
        case Inst::Tag::RetVoid:
        // The violation report `unique` / `priority` / `unique0` imply. Unlike
        // $display, this is not user-written I/O: it is the language's own
        // simulation-time assertion about a case, with no hardware of its own, and
        // its SYNTHESIS meaning is the full_case / parallel_case pair the pragma
        // already carries. Rejecting it would refuse every `unique case` in a
        // modern design over a check synthesis is defined to ignore.
        case Inst::Tag::CaseViol:
        // The LRM 11.9 tagged-union tag check. Same reasoning as CaseViol: it is
        // the language's own simulation-time assertion about an access, carries no
        // hardware of its own, and the access it guards (a part-select) is plain
        // dataflow. Treating it as unsynthesizable would refuse every tagged union
        // in a synthesizable design over a check synthesis simply ignores.
        case Inst::Tag::TaggedCheck:
            return hw;

        // -- Everything else: simulation-only, not hardware. --
        // Note the two polarities differ deliberately (see TagInfo): landing here
        // makes an op ineligible for fusion (fail safe) but still thunk-eligible.
        //
        // A `disable` and the block it leaves are pure control flow, and sv2v's
        // jump encoding could carry them, but the legalizer's guard narrowing
        // models only the two bare jumps today (Break / Continue,
        // docs/design/process-legalization.md), so claiming synthesizable
        // here would silently under-guard the stores after a disable.
        case Inst::Tag::NamedBlock:
        case Inst::Tag::Disable:
        case Inst::Tag::DisableRemote:
        case Inst::Tag::DisableAbort:
        case Inst::Tag::DeferFlush:
        // A nonblocking write a force or procedural `assign` can override: the
        // override is simulation semantics with no hardware form.
        case Inst::Tag::StoreNbGated:
        case Inst::Tag::ClassNew:
        case Inst::Tag::HandleDeref:
        case Inst::Tag::ClassIsA:
        case Inst::Tag::ClassImplements:
        case Inst::Tag::HandleIdentity:
        case Inst::Tag::IfaceRef:
        case Inst::Tag::InstPath:
        case Inst::Tag::IfaceSignal:
        case Inst::Tag::DynArrayNew:
        case Inst::Tag::DynArrayNewInit:
        case Inst::Tag::DynArraySize:
        case Inst::Tag::DynArrayDelete:
        case Inst::Tag::DynArrayCopy:
        case Inst::Tag::DynArrayCopyQueue:
        case Inst::Tag::QueueSize:
        case Inst::Tag::QueuePushBack:
        case Inst::Tag::QueuePushFront:
        case Inst::Tag::QueuePopBack:
        case Inst::Tag::QueuePopFront:
        case Inst::Tag::QueueInsert:
        case Inst::Tag::QueueDeleteIdx:
        case Inst::Tag::QueueDeleteAll:
        case Inst::Tag::QueueCopy:
        case Inst::Tag::HandleCopyNb:
        case Inst::Tag::QueueCopyDyn:
        case Inst::Tag::QueueAppendRange:
        case Inst::Tag::DynArrayReverse:
        case Inst::Tag::DynArraySort:
        case Inst::Tag::DynArrayRsort:
        case Inst::Tag::QueueReverse:
        case Inst::Tag::QueueSort:
        case Inst::Tag::QueueRsort:
        case Inst::Tag::AssocSelect:
        case Inst::Tag::AssocNum:
        case Inst::Tag::AssocExists:
        case Inst::Tag::AssocDeleteKey:
        case Inst::Tag::AssocDeleteAll:
        case Inst::Tag::AssocDefault:
        case Inst::Tag::ContainerReset:
        case Inst::Tag::AssocCopy:
        case Inst::Tag::AssocFirst:
        case Inst::Tag::AssocLast:
        case Inst::Tag::AssocNext:
        case Inst::Tag::AssocPrev:
        case Inst::Tag::Call:
        case Inst::Tag::CallVirtual:
        case Inst::Tag::StrLen:
        case Inst::Tag::StrGetc:
        case Inst::Tag::StrPutc:
        case Inst::Tag::StrCmp:
        case Inst::Tag::TaggedFmtP:
        case Inst::Tag::StrICmp:
        case Inst::Tag::StrRepl:
        case Inst::Tag::StrUpper:
        case Inst::Tag::StrLower:
        case Inst::Tag::StrSubstr:
        case Inst::Tag::EnumName:
        case Inst::Tag::ContainerFmtP:
        case Inst::Tag::StrFromPacked:
        case Inst::Tag::StrToPacked:
        case Inst::Tag::StrAppendPacked:
        case Inst::Tag::StrAtoi:
        case Inst::Tag::StrAtohex:
        case Inst::Tag::StrAtooct:
        case Inst::Tag::StrAtobin:
        case Inst::Tag::StrAtoreal:
        case Inst::Tag::StrItoa:
        case Inst::Tag::StrHextoa:
        case Inst::Tag::StrOctoa:
        case Inst::Tag::StrBintoa:
        case Inst::Tag::StrRealtoa:
        case Inst::Tag::Display:
        case Inst::Tag::FDisplay:
        case Inst::Tag::MonitorSet:
        case Inst::Tag::MonitorEmit:
        case Inst::Tag::MonitorOn:
        case Inst::Tag::MonitorOff:
        case Inst::Tag::FopenFd:
        case Inst::Tag::FopenMcd:
        case Inst::Tag::Fclose:
        case Inst::Tag::Fgetc:
        case Inst::Tag::Ungetc:
        case Inst::Tag::Feof:
        case Inst::Tag::Ftell:
        case Inst::Tag::Fseek:
        case Inst::Tag::Rewind:
        case Inst::Tag::Fgets:
        case Inst::Tag::Sformat:
        case Inst::Tag::Sformatf:
        case Inst::Tag::Ferror:
        case Inst::Tag::Fscanf:
        case Inst::Tag::Sscanf:
        case Inst::Tag::FreadWord:
        case Inst::Tag::FreadMem:
        case Inst::Tag::TimeFormat:
        case Inst::Tag::Finish:
        // `$exit` (LRM 24.7) ends threads, so it is simulation-only for the same
        // reason $finish is, and it is not a value op. It does NOT block thunk
        // elision: a thunk-elided body is an `always`, i.e. design code, where 24.7
        // says the call is ignored and the backend emits nothing at all.
        case Inst::Tag::ProgramExit:
        case Inst::Tag::Severity:
        case Inst::Tag::Fflush:
        case Inst::Tag::System:
        case Inst::Tag::ReadMem:
        case Inst::Tag::DumpFile:
        case Inst::Tag::DumpVars:
        case Inst::Tag::DumpLimit:
        case Inst::Tag::DumpControl:
        case Inst::Tag::SimTime:
        case Inst::Tag::Random:
        case Inst::Tag::DistUnary:
        case Inst::Tag::DistBinary:
        // The object RNG (LRM 18.14.2) and a `randc` property's cycle state (LRM
        // 18.6) live in the object, on the heap, and are reached through an lvalue
        // operand. So unlike the Urandom family above these do NOT block thunk
        // elision: a thunk-lowered body owns no stream here and restarts none.
        case Inst::Tag::ObjRandom:
        case Inst::Tag::ObjRandSeed:
        case Inst::Tag::RandcNext:
        case Inst::Tag::TestPlusArgs:
        case Inst::Tag::ValuePlusArgs:
            return none;
    }

    return none;
}

void inst_callees(const Ir& ir, Index i, std::vector<FunctionId>& out) {
    const Inst::Payload& p = ir.payload(i);
    switch (ir.tag(i)) {
        case Inst::Tag::TaskCall:
            out.push_back(ir.extra_data<TaskCallInfo>(p.extra).func);
            break;
        case Inst::Tag::Call:
            out.push_back(ir.extra_data<CallInfo>(p.extra).func);
            break;
        case Inst::Tag::TaskCallVirtual:
        case Inst::Tag::CallVirtual:
            // The statically bound target, not the one dispatch picks. See the
            // bound on the declaration -- consumers needing every override union
            // the vtable slots themselves.
            out.push_back(ir.extra_data<VirtualCallInfo>(p.extra).func);
            break;
        case Inst::Tag::Fork:
            // ForkInfo::children holds FunctionIds as raw u32s, one per parallel
            // child body.
            for (const Index kid : ir.region(ir.extra_data<ForkInfo>(p.extra).children)) {
                out.push_back(static_cast<FunctionId>(kid));
            }
            break;
        default:
            break;
    }
}

void collect_callees(const Ir& ir, std::vector<FunctionId>& out) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        inst_callees(ir, static_cast<Index>(k), out);
    }
}

namespace {

// ---------------------------------------------------------------------------
// Structural walk: one pass per body producing every fact that needs no
// fixpoint. Replaces what used to be eight separate whole-design walks
// (undriven, partial-undriven, may-z's own undriven call, ptr-arg, the
// subscription-order write scan, and five design_uses_* scans).
// ---------------------------------------------------------------------------

// The constant driven bit range of an lvalue select chain, in the flat bit
// coordinates of the root's storage: for a packed net, the bit within the
// vector; for a fixed unpacked array of packed elements, `leaf ordinal * element
// width + bit within the element`, leaves in row-major order (the backend's flat
// array storage model). Mirrors the frontend's net_region_of.
//
// `whole` marks a store whose bits cannot be pinned (a run-time index, an
// unpacked-struct member): the caller then marks every bit driven. `empty` marks
// a pinned store that addresses no storage at all, a constant select wholly
// outside its base: a write to one is a no-op (LRM 11.5.1, 7.4.5), so it drives
// nothing. Otherwise [lo, hi] are the bits written, inside the root.
//
// Every select of the chain is a window on its base, and a select that reaches
// past its base only affects the bits that are in range (LRM 11.5.1). So the
// chain is composed from the root outward, each select intersected with the
// window its base has left, never against the whole root: an out-of-range window
// nested in an element must not spill into the element beside it.
struct DriveRange {
    Index    root;
    bool     whole = true;
    bool     empty = false;
    uint32_t lo    = 0;
    uint32_t hi    = 0;
};

// Value of a definite integral constant, or nullopt if not a constant or if it
// carries x/z (an ambiguous index cannot pin a bit).
std::optional<uint64_t> const_index(const Module& m, const Ir& ir, Index c) {
    if (ir.tag(c) != Inst::Tag::Constant) {
        return std::nullopt;
    }
    const Ref                      ref   = ir.payload(c).ref;
    const Value&                   v     = std::get<Value>(m.pool.get(ref));
    const Layout                   lay   = m.pool.layout(v.type);
    const std::span<const uint8_t> bytes = m.pool.bytes(ref);
    const uint32_t                 pb    = plane_bytes(lay.width);
    if (lay.domain == Domain::Four) {
        // A definite index has an all-zero xz plane.
        for (uint32_t k = 0; k < pb; ++k) {
            if (bytes[pb + k] != 0) {
                return std::nullopt;
            }
        }
    }
    uint64_t val = 0;
    for (uint32_t k = 0; k < pb && k < 8; ++k) {
        val |= static_cast<uint64_t>(bytes[k]) << (8 * k);
    }

    return val;
}

// An operand that is a definite constant, or conversions over one, as the bits it
// holds and the width of its type. The frontend widens an unsigned array index by a
// zero bit (Lowerer::as_signed_number), so a constant index reaches the IR as
// ZExt(Constant) as often as a bare Constant, and no conversion changes which number
// it denotes. nullopt for anything else, for a constant with an x or z bit
// (const_index) or wider than 64 bits, and for a conversion to more than 128.
struct ConstBits {
    unsigned __int128 bits;
    uint32_t          width;
};

std::optional<ConstBits> const_bits(const Module& m, const Ir& ir, Index c) {
    const auto mask = [](uint32_t width) {
        return width >= 128 ? ~static_cast<unsigned __int128>(0) : (static_cast<unsigned __int128>(1) << width) - 1;
    };
    if (ir.tag(c) == Inst::Tag::Constant) {
        const uint32_t                w   = m.pool.layout(std::get<Value>(m.pool.get(ir.payload(c).ref)).type).width;
        const std::optional<uint64_t> raw = const_index(m, ir, c);
        if (!raw || w > 64) {
            return std::nullopt;
        }

        return ConstBits{ *raw & mask(w), w };
    }
    if (!is_conversion(ir.tag(c))) {
        return std::nullopt;
    }
    const std::optional<ConstBits> from = const_bits(m, ir, ir.payload(c).op_type.op);
    const uint32_t                 w    = m.pool.layout(ir.payload(c).op_type.type).width;
    if (!from || w > 128) {
        return std::nullopt;
    }
    unsigned __int128 bits = from->bits;
    if (ir.tag(c) == Inst::Tag::SExt && ((bits >> (from->width - 1)) & 1) != 0) {
        bits |= ~static_cast<unsigned __int128>(0) << from->width;
    }

    return ConstBits{ bits & mask(w), w };
}

// const_bits as the signed number the backend reads an array index as: a declared-
// range coordinate, sign-extended from the operand's own width. A value no int64
// holds saturates, which lies outside every array all the same.
std::optional<int64_t> const_signed_index(const Module& m, const Ir& ir, Index c) {
    const std::optional<ConstBits> k = const_bits(m, ir, c);
    if (!k) {
        return std::nullopt;
    }
    auto value = static_cast<__int128>(k->bits);
    if (k->width < 128 && ((k->bits >> (k->width - 1)) & 1) != 0) {
        value = static_cast<__int128>(k->bits | (~static_cast<unsigned __int128>(0) << k->width));
    }

    return static_cast<int64_t>(std::clamp(value, static_cast<__int128>(INT64_MIN), static_cast<__int128>(INT64_MAX)));
}

// The offset a packed select reads from a constant: the frontend folds a select
// offset into a 64-bit value (lower_packed_offset), and the backend takes it as a
// signed one, so a base below the vector (`x[-1+:4]`) arrives as 0xFFFF...FFFF.
std::optional<int64_t> const_offset(const Module& m, const Ir& ir, Index c) {
    const std::optional<ConstBits> k = const_bits(m, ir, c);
    if (!k || k->width > 64) {
        return std::nullopt;
    }
    const unsigned shift = 64 - k->width;

    return static_cast<int64_t>(static_cast<uint64_t>(k->bits) << shift) >> shift;
}

DriveRange drive_range(const Module& m, const Ir& ir, Index lv) {
    // One select of the chain: the bits it addresses, as [lo, lo + width) in the
    // coordinates of its base. Outermost first.
    struct Step {
        int64_t lo;
        int64_t width;
    };
    std::vector<Step> steps;
    bool              dyn = false, outside = false;
    for (;;) {
        switch (ir.tag(lv)) {
            case Inst::Tag::PartSelect: {
                const PartSelect ps = ir.extra_data<PartSelect>(ir.payload(lv).op_extra.extra);
                const auto       lsb = static_cast<int64_t>(static_cast<int32_t>(ps.lsb));
                const auto       msb = static_cast<int64_t>(static_cast<int32_t>(ps.msb));
                steps.push_back({ lsb, msb - lsb + 1 });
                lv = ir.payload(lv).op_extra.op;
                break;
            }
            case Inst::Tag::BitSelect: {
                if (const std::optional<int64_t> b = const_offset(m, ir, ir.payload(lv).binary.r)) {
                    steps.push_back({ *b, 1 });
                } else {
                    dyn = true;
                }
                lv = ir.payload(lv).binary.l;
                break;
            }
            case Inst::Tag::DynPartSelect: {
                const auto dps = ir.extra_data<DynPartSelect>(ir.payload(lv).op_extra.extra);
                if (const std::optional<int64_t> off = const_offset(m, ir, dps.offset)) {
                    steps.push_back({ *off, dps.width });
                } else {
                    dyn = true;
                }
                lv = ir.payload(lv).op_extra.op;
                break;
            }
            case Inst::Tag::ElemSelect: {
                // One dimension of a fixed unpacked array: the selected element
                // spans `stride` leaves of `leaf_w` bits, starting at leaf
                // `pos * stride`. A run-time index, or a dynamic array / queue
                // element in a heap buffer, cannot be pinned in the flat plane; a
                // constant index outside the array addresses nothing (LRM 7.4.5).
                const auto  es = ir.extra_data<ElemSelect>(ir.payload(lv).op_extra.extra);
                const Type& at = std::get<Type>(m.pool.get(es.array_type));
                if (at.kind != Type::Kind::UnpackedArray) {
                    dyn = true;
                } else if (const std::optional<int64_t> idx = const_signed_index(m, ir, es.index)) {
                    if (const std::optional<uint32_t> pos = types::elem_position(at, *idx)) {
                        const int64_t elem_w = int64_t{ types::array_leaf_count(m.pool, at.element) } *
                                               m.pool.layout(types::leaf_type(m.pool, es.array_type)).width;
                        steps.push_back({ int64_t{ *pos } * elem_w, elem_w });
                    } else {
                        outside = true;
                    }
                } else {
                    dyn = true;
                }
                lv = ir.payload(lv).op_extra.op;
                break;
            }
            case Inst::Tag::ArrSlice: {
                // A constant-bounds slice of a fixed array: `count` elements from
                // the 0-based position `first_pos` (see ArrSlice).
                const auto    as     = ir.extra_data<ArrSlice>(ir.payload(lv).op_extra.extra);
                const Type&   st     = std::get<Type>(m.pool.get(as.slice_type));
                const int64_t elem_w = int64_t{ types::array_leaf_count(m.pool, st.element) } *
                                       m.pool.layout(types::leaf_type(m.pool, as.slice_type)).width;
                steps.push_back({ int64_t{ as.first_pos } * elem_w, int64_t{ types::array_dim(st) } * elem_w });
                lv = ir.payload(lv).op_extra.op;
                break;
            }
            case Inst::Tag::MemberSelect:
                // An unpacked-struct member: not a bit range of the flat plane.
                dyn = true;
                lv  = ir.payload(lv).op_extra.op;
                break;
            default: {
                if (dyn || ir.tag(lv) != Inst::Tag::Signal) {
                    return { lv, true, false, 0, 0 };
                }
                if (outside) {
                    return { lv, false, true, 0, 0 };
                }
                if (steps.empty()) {
                    return { lv, true, false, 0, 0 }; // no select: the whole storage
                }
                // Compose from the root outward: each select's bits, placed at its
                // base's offset, intersected with the part of its base still in range.
                const Signal sig = ir.payload(lv).signal;
                const Layout lay =
                  m.pool.layout(types::leaf_type(m.pool, m.signals()[static_cast<uint32_t>(sig)].type));
                const int64_t root_w =
                  int64_t{ lay.width } * types::array_leaf_count(m.pool, m.signals()[static_cast<uint32_t>(sig)].type);
                int64_t base_lo = 0, lo = 0, hi = root_w - 1;
                for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
                    const int64_t at_lo = base_lo + it->lo;
                    lo                  = std::max(lo, at_lo);
                    hi                  = std::min(hi, at_lo + it->width - 1);
                    base_lo             = at_lo;
                }
                if (lo > hi) {
                    return { lv, false, true, 0, 0 };
                }
                return { lv, false, false, static_cast<uint32_t>(lo), static_cast<uint32_t>(hi) };
            }
        }
    }
}

// Everything the structural walk accumulates.
struct Structural {
    const Module& m;

    // Per-signal.
    std::vector<bool> driven;  // any driver at all (inverted into `undriven`)
    std::vector<bool> ptr_arg; // passed as a non-In actual somewhere
    std::vector<bool> ref_arg; // passed as a `ref` actual somewhere (aliased, not copied)
    // Partial-undriven bookkeeping, per candidate signal only.
    std::vector<bool>                  partial_candidate;
    std::vector<uint32_t>              partial_width;
    std::vector<bool>                  partial_touched;
    std::vector<bool>                  partial_whole;
    std::vector<std::vector<uint64_t>> partial_driven;

    DesignUses uses;

    // Per-body impurity verdict, filled while walking. CombFuse::Eligible means
    // "nothing in the body objected"; the caller still has to apply the
    // simple-always, edge and read-containment checks in the right order.
    CombFuse body_verdict = CombFuse::Eligible;
    bool     saw_defer    = false;

    void note_verdict(CombFuse v) {
        // First objection wins, matching the original's early return.
        if (body_verdict == CombFuse::Eligible) {
            body_verdict = v;
        }
    }

    void mark_driven_root(const Ir& ir, Index lv) {
        const Index root = lvalue_root(ir, lv).root;
        if (ir.tag(root) == Inst::Tag::Signal) {
            driven[static_cast<uint32_t>(ir.payload(root).signal)] = true;
        }
    }

    void mark_sig_whole(uint32_t sig) {
        if (partial_candidate[sig]) {
            partial_touched[sig] = true;
            partial_whole[sig]   = true;
        }
    }

    void mark_whole_root(const Ir& ir, Index lv) {
        const Index root = lvalue_root(ir, lv).root;
        if (ir.tag(root) == Inst::Tag::Signal) {
            mark_sig_whole(static_cast<uint32_t>(ir.payload(root).signal));
        }
    }

    // Mark the bits [lo, hi] of `sig` driven. An empty range (hi < lo) still
    // records that the net was stored to with a pinned range, so its bits power on
    // z with a mask of their own rather than x.
    void set_range(uint32_t sig, uint32_t lo, int64_t hi) {
        const uint32_t words = (partial_width[sig] + 63) / 64;
        if (partial_driven[sig].empty()) {
            partial_driven[sig].assign(words, 0);
        }
        for (int64_t bit = lo; bit <= hi; ++bit) {
            partial_driven[sig][static_cast<size_t>(bit) / 64] |= 1ull << (static_cast<size_t>(bit) % 64);
        }
    }

    // A store pins its driven range (or marks the whole signal when the range
    // cannot be resolved statically).
    void mark_partial(const Ir& ir, Index lv) {
        const DriveRange dr = drive_range(m, ir, lv);
        if (ir.tag(dr.root) != Inst::Tag::Signal) {
            return;
        }
        const auto sig = static_cast<uint32_t>(ir.payload(dr.root).signal);
        if (!partial_candidate[sig]) {
            return;
        }
        partial_touched[sig] = true;
        if (dr.whole) {
            partial_whole[sig] = true;
        } else if (dr.empty) {
            set_range(sig, 0, -1);
        } else {
            set_range(sig, dr.lo, dr.hi);
        }
    }

    // Whether an lvalue's storage sits inside a relocatable container buffer: an
    // element select over a dynamic array or queue, or an associative-array
    // entry, anywhere in the select chain. False means design state, a frame, or
    // a class body — storage that cannot move. A further member / bit step off
    // such a place stays inside the buffer, so the walk continues to the root
    // rather than stopping at the first select.
    //
    // Deliberately its own walk, not ir::lvalue_root: that one stops at
    // AssocSelect (it is not in its switch) and answers a different question.
    bool in_heap_buffer(const Ir& ir, Index lv) const {
        for (;;) {
            switch (ir.tag(lv)) {
                case Inst::Tag::AssocSelect:
                    return true;
                case Inst::Tag::ElemSelect: {
                    const auto       es = ir.extra_data<ElemSelect>(ir.payload(lv).op_extra.extra);
                    const Type::Kind k  = std::get<Type>(m.pool.get(es.array_type)).kind;
                    if (k == Type::Kind::DynArray || k == Type::Kind::Queue) {
                        return true;
                    }
                    lv = ir.payload(lv).op_extra.op;
                    break;
                }
                case Inst::Tag::PartSelect:
                case Inst::Tag::DynPartSelect:
                case Inst::Tag::ArrSlice:
                case Inst::Tag::MemberSelect:
                    lv = ir.payload(lv).op_extra.op;
                    break;
                case Inst::Tag::BitSelect:
                    lv = ir.payload(lv).binary.l;
                    break;
                default:
                    // A class body is heap storage, but it never moves and is never
                    // freed, so a place inside one cannot go stale.
                    return false;
            }
        }
    }

    // Record every non-In actual of a call as written (copy-out) and pointer-passed.
    void call_actuals(const Ir& ir, FunctionId fid, ExtraSlice argslice, bool copy_out, std::vector<Signal>* writes) {
        const Function& callee = m.function(fid);
        const auto      args   = ir.region(argslice);
        for (size_t a = 0; a < args.size(); ++a) {
            if (callee.arg_dirs.empty() || callee.arg_dirs[a] == ArgDir::In) {
                continue;
            }
            // Recorded before the Signal-root filter below, because the root of
            // `q[i]` is the queue's own signal but the root of a frame-local
            // container's element is a Local, and both are heap-rooted.
            if (callee.arg_dirs[a] == ArgDir::Ref && in_heap_buffer(ir, args[a])) {
                uses.ref_epoch = true;
            }
            const Index root = lvalue_root(ir, args[a]).root;
            if (ir.tag(root) != Inst::Tag::Signal) {
                continue;
            }
            const Signal s                    = ir.payload(root).signal;
            ptr_arg[static_cast<uint32_t>(s)] = true;
            if (callee.arg_dirs[a] == ArgDir::Ref) {
                ref_arg[static_cast<uint32_t>(s)] = true;
            }
            if (!copy_out) {
                continue;
            }
            driven[static_cast<uint32_t>(s)] = true;
            mark_sig_whole(static_cast<uint32_t>(s));
            if (writes != nullptr) {
                writes->push_back(s);
            }
        }
    }

    // One walk over one body. `facts` collects the per-body read/write/call sets;
    // `for_process` enables the process-only accounting (VCD use, deferred
    // severity, the comb-fusion body verdict).
    void walk(const Ir& ir, BodyFacts& facts, bool for_process) {
        for (uint32_t k = 0; k < ir.inst_count(); ++k) {
            const Index          i = static_cast<Index>(k);
            const Inst::Payload& p = ir.payload(i);
            const Inst::Tag      t = ir.tag(i);

            // Call edges, from the one walker that knows them all. Unconditional
            // and ahead of every arm below, so no tag can acquire per-arm handling
            // (or lose it) and silently drop its edge -- the failure that left
            // `Call` and `Fork` out of `facts.calls` while `TaskCall` was in.
            inst_callees(ir, i, facts.calls);

            // Comb-fusion purity: a whitelist, so anything unclassified objects.
            // Tags with their own handling below (loads, stores, calls) are
            // exempted there; everything else must be `pure`.
            if (for_process && !tag_info(t).pure) {
                switch (t) {
                    case Inst::Tag::Load:
                    case Inst::Tag::Store:
                        break; // handled below
                    case Inst::Tag::StoreNb:
                    case Inst::Tag::StoreNbDelay:
                    case Inst::Tag::StoreInertialDelay:
                    case Inst::Tag::StoreNbEvent:
                    case Inst::Tag::StoreNbGated:
                        note_verdict(CombFuse::NbaWrite);
                        break;
                    case Inst::Tag::Call:
                    case Inst::Tag::CallVirtual:
                        note_verdict(CombFuse::HasCall);
                        break;
                    default:
                        note_verdict(CombFuse::ImpureOp);
                        break;
                }
            }

            switch (t) {
                case Inst::Tag::Load: {
                    const Index root = lvalue_root(ir, p.unary).root;
                    if (ir.tag(root) == Inst::Tag::Signal) {
                        facts.reads.push_back(ir.payload(root).signal);
                    }
                    break;
                }
                case Inst::Tag::Store: {
                    const Index root = lvalue_root(ir, p.binary.l).root;
                    if (ir.tag(root) == Inst::Tag::Signal) {
                        facts.writes.push_back(ir.payload(root).signal);
                        if (for_process) {
                            // Change detection is only verified for packed
                            // storage; a string / unpacked-array store path is not
                            // covered by the no-change argument.
                            const auto  sig = static_cast<uint32_t>(ir.payload(root).signal);
                            const auto& ty  = std::get<Type>(m.pool.get(m.signals()[sig].type));
                            if (ty.kind == Type::Kind::String || ty.kind == Type::Kind::UnpackedArray) {
                                note_verdict(CombFuse::UnsupportedWrite);
                            }
                        }
                    }
                    mark_driven_root(ir, p.binary.l);
                    mark_partial(ir, p.binary.l);
                    break;
                }
                case Inst::Tag::StoreNb:
                    mark_driven_root(ir, p.binary.l);
                    mark_partial(ir, p.binary.l);
                    break;
                case Inst::Tag::StoreNbGated:
                    mark_driven_root(ir, p.op_extra.op);
                    mark_partial(ir, p.op_extra.op);
                    break;
                case Inst::Tag::StoreInertialDelay:
                    // An inertially delayed driver drives its net even before the
                    // first propagation commits, so the net powers up x (its
                    // driver's initial output), not undriven z.
                    mark_driven_root(ir, p.op_extra.op);
                    mark_partial(ir, p.op_extra.op);
                    break;
                case Inst::Tag::ReadMem: {
                    // The load writes the array its target lvalue names, whole or a
                    // part of it.
                    const Index target = ir.extra_data<ReadMemInfo>(p.op_extra.extra).target;
                    mark_driven_root(ir, target);
                    mark_partial(ir, target);
                    break;
                }
                case Inst::Tag::TaskCall: {
                    const TaskCallInfo ti = ir.extra_data<TaskCallInfo>(p.extra);
                    call_actuals(ir, ti.func, ti.args, /*copy_out=*/true, &facts.writes);
                    break;
                }
                case Inst::Tag::TaskCallVirtual: {
                    facts.virt_call = true;
                    const VirtualCallInfo vci = ir.extra_data<VirtualCallInfo>(p.extra);
                    call_actuals(ir, vci.func, vci.args, /*copy_out=*/true, &facts.writes);
                    break;
                }
                case Inst::Tag::Call: {
                    const CallInfo ci = ir.extra_data<CallInfo>(p.extra);
                    call_actuals(ir, ci.func, ci.args, /*copy_out=*/false, nullptr);
                    break;
                }
                case Inst::Tag::CallVirtual: {
                    facts.virt_call = true;
                    const VirtualCallInfo vci = ir.extra_data<VirtualCallInfo>(p.extra);
                    call_actuals(ir, vci.func, vci.args, /*copy_out=*/false, nullptr);
                    break;
                }
                case Inst::Tag::StrobePend:
                    uses.strobe = true;
                    break;
                case Inst::Tag::ReactivePend:
                // An `expect` needs the whole region set for the same reason: its
                // wake pushes onto the reactive ring, and the wait's RESUME comes
                // back off it. Both halves say so -- the wait's home process is not
                // the monitor's, so neither one implies the other's presence in the
                // body being scanned.
                case Inst::Tag::ExpectWait:
                case Inst::Tag::ExpectWake:
                    uses.reactive = true;
                    break;
                case Inst::Tag::MonitorSet:
                    uses.monitor = true;
                    break;
                case Inst::Tag::CaseViol:
                    uses.observed   = true;
                    facts.case_viol = true;
                    break;
                case Inst::Tag::Wait:
                    facts.waits = true;
                    break;
                case Inst::Tag::DisableRemote:
                    // The remote form is the only one with a runtime cost: the
                    // occupant slots, the force-wake, and the poll after every
                    // suspend inside a targeted region. The lexical form is a bare
                    // branch, so it deliberately does NOT set the fact -- a design
                    // using only V1's form keeps paying nothing.
                    uses.disable = true;
                    break;
                case Inst::Tag::ProgramExit:
                    // `$exit` (LRM 24.7) terminates a program's `initial` procedures
                    // and every descendant thread of one, which IS the `kill` subtree
                    // walk (LRM 9.7), so it needs the control blocks that walk's tree
                    // is made of -- even in a program that never forks and never
                    // mentions `process`, since the `initial`s themselves are the
                    // threads it marks. Its own arm rather than a fallthrough into the
                    // one below: this tag carries no payload, and that arm reads a
                    // ProcCtlInfo out of `extra`.
                    uses.process = true;
                    break;
                case Inst::Tag::ProcQuery:
                case Inst::Tag::ProcCtl:
                case Inst::Tag::ProcWait:
                    // Any use of the `process` class (LRM 9.7) turns on the whole
                    // per-thread control-block machinery: the static block array, the
                    // pooled blocks fork children take, the ABI argument that carries
                    // the calling thread's block, and the status stores at every park.
                    // A design that never mentions `process` emits none of it
                    // (docs/design/processes.md).
                    // The object state codec reads no control block, so it alone does not
                    // turn the machinery on.
                    if (const ProcOp o = ir.extra_data<ProcCtlInfo>(p.extra).op;
                        o != ProcOp::StateFormat && o != ProcOp::StateParse) {
                        uses.process = true;
                    }
                    if (const ProcOp op = ir.extra_data<ProcCtlInfo>(p.extra).op;
                        op == ProcOp::Srandom || op == ProcOp::RandstateGet ||
                        op == ProcOp::RandstateSet) {
                        uses.process_randstate = true;
                    }
                    if (const ProcOp op = ir.extra_data<ProcCtlInfo>(p.extra).op; op == ProcOp::Suspend) {
                        uses.process_suspend = true;
                    } else if (op == ProcOp::Status) {
                        uses.process_status = true;
                    }
                    break;
                case Inst::Tag::Severity:
                    // A deferred assertion in a function or task queues its report under the
                    // generation of the thread that called it, like a unique/priority report
                    // (`case_viol`); one in a process also owns that process's counter.
                    if (ir.extra_data<SeverityInfo>(p.extra).defer != 0) {
                        uses.defer      = true;
                        facts.case_viol = true;
                        saw_defer       = saw_defer || for_process;
                    }
                    break;
                case Inst::Tag::DumpFile:
                case Inst::Tag::DumpVars:
                case Inst::Tag::DumpLimit:
                case Inst::Tag::DumpControl:
                    uses.vcd = true;
                    break;
                default:
                    break;
            }
        }
    }
};

// ---------------------------------------------------------------------------
// Value sweep: the monotone may-z / may-x lattices, iterated to fixpoint.
//
// One bit each per storage node (module signals, plus every function's formals,
// frame locals and return value). Each sweep walks every body computing
// per-instruction may-z / may-x bottom-up -- the flat instruction store is in
// creation order, so operands always precede their users -- and stores fold the
// rhs bits into the root storage node. Loop back-edges and cross-process flow
// ride the storage bits, so sweeping to fixpoint covers them.
//
// may-z SEED SET (exhaustive; a new z-producing construct MUST be added here or
// elision becomes unsound, and the failure mode is a silent wrong value):
//   1. Undriven 4-state nets -- a net with no driver holds z (LRM 6.6).
//      Undriven variables default to x, not z.
//   2. Interned constants with z bits (a literal like 4'bz01x, or a parameter
//      folded from one).
//   3. $readmem targets with a 4-state element type (the file may hold z digits).
//   4. $fscanf / $sscanf 4-state output targets (%h/%b/%o accept z and ? per LRM
//      Table 21-7).
//   5. Wire / wand / wor / strength resolution results (all drivers high-Z).
//   6. DPI imports with a 4-state return or output (opaque C body).
//   7. A materialized constant table whose image holds a z bit
//      (SignalInfo::const_data): the image is the signal's initializer, so no
//      store ever shows it to the fixpoint.
//   8. The input and inout formals of an exported DPI subroutine with a 4-state
//      type: native C passes any aval / bval pair (svLogicVecVal).
// Not seeds: gate primitives and force/release are lowered through the stores
// and resolvers above, so they need no separate entry.
//
// Transfers follow the planes the backend really emits. A 2-state value has no z
// or x plane, so ToTwo clears both (LRM 6.3.1). An element of a container, an
// associative-array entry or an unpacked-struct member is 4-state when any leaf
// under its type is (types::has_four_state_leaf): an unpacked aggregate has no
// plane layout of its own, so its Layout domain says nothing about its leaves.
//
// may-x is deliberately COARSER: "x if any operand is x OR z", plus an explicit
// generator set. Treating a z operand as producing x over-approximates for the
// z-transparent ops (a Concat of z yields z, not x), which is sound -- may_x is a
// may-analysis, so a spurious true only forgoes an optimization. Precision is
// explicitly deferred: see Analysis.h on why this bit cannot drive a diagnostic.
// ---------------------------------------------------------------------------
struct ValueSweep {
    struct FnState {
        const Function*      func = nullptr;
        std::vector<uint8_t> param_z, param_x;
        std::vector<uint8_t> local_z, local_x;
        uint8_t              result_z = 0;
        uint8_t              result_x = 0;
    };

    const Module&        m;
    std::vector<uint8_t> sig_z;
    std::vector<uint8_t> sig_x;
    std::vector<FnState> fns;
    // For each member of an interface a virtual interface handle can reach, the
    // signal every reachable instance holds for it (vif_member_sets). A write
    // through a handle names one representative instance's signal, and so does a
    // subroutine reached through a handle (Function::takes_iface_ctx), whose body
    // addresses whichever instance the handle names: the bits of a set are joined
    // every round, so a write to one is a write to all.
    std::vector<std::vector<Signal>> vif_sets;
    bool                             changed = false;

    // The body being swept: its instructions' value types (Typing.h), and the
    // per-instruction bits computed for it.
    std::span<const ValueType> types;
    std::vector<uint8_t>       val_z;
    std::vector<uint8_t>       val_x;
    // The body being swept runs before time 0 (a PreInit process, or a function one
    // can reach). Initializers run in an order the LRM leaves open (6.8, 10.5), so
    // any of them may read a signal before the initializer that writes it, and see
    // its power-on x: every signal read there may be x.
    bool preinit = false;
    // The pass after the fixpoint, whose per-instruction bits analyze() keeps.
    bool final_pass = false;

    void mark(uint8_t& bit) {
        if (bit == 0) {
            bit     = 1;
            changed = true;
        }
    }

    // Whether an lvalue chain holds an element select that may be invalid: a runtime
    // index, or a constant one outside the array. An invalid select reads the type's
    // default (LRM 7.4.5, Table 7-1).
    bool may_be_invalid(const Ir& ir, Index lv) const {
        for (;;) {
            switch (ir.tag(lv)) {
                case Inst::Tag::ElemSelect: {
                    const auto                   es  = ir.extra_data<ElemSelect>(ir.payload(lv).op_extra.extra);
                    const Type&                  at  = std::get<Type>(m.pool.get(es.array_type));
                    const std::optional<int64_t> idx = const_signed_index(m, ir, es.index);
                    if (at.kind != Type::Kind::UnpackedArray || !idx || !types::elem_position(at, *idx)) {
                        return true;
                    }
                    lv = ir.payload(lv).op_extra.op;
                    break;
                }
                case Inst::Tag::BitSelect:
                    lv = ir.payload(lv).binary.l;
                    break;
                case Inst::Tag::PartSelect:
                case Inst::Tag::DynPartSelect:
                case Inst::Tag::ArrSlice:
                case Inst::Tag::MemberSelect:
                    lv = ir.payload(lv).op_extra.op;
                    break;
                default:
                    return false;
            }
        }
    }

    uint8_t z_of(Index i) const {
        return val_z[static_cast<uint32_t>(i)];
    }
    uint8_t x_of(Index i) const {
        return val_x[static_cast<uint32_t>(i)];
    }

    // True when an interned constant carries any z (resp. x) bit. Canonical
    // 4-state values are [val plane][xz plane] with VPI encoding, so
    // z = xz & ~val and x = xz & val.
    bool constant_has(Ref ref, bool want_z) const {
        const Value& v = std::get<Value>(m.pool.get(ref));
        const Type&  t = std::get<Type>(m.pool.get(v.type));
        if (t.kind == Type::Kind::UnpackedArray) {
            // No frontend interns unpacked-array values today; their plane layout
            // would be per-element, which the half-split below misreads. Stay sound
            // if one ever appears.
            return true;
        }
        if (m.pool.layout(v.type).domain != Domain::Four) {
            return false;
        }
        const std::span<const uint8_t> bytes = m.pool.bytes(ref);
        const size_t                   half  = bytes.size() / 2;
        for (size_t k = 0; k < half; ++k) {
            const uint8_t xz  = bytes[half + k];
            const uint8_t val = bytes[k];
            if ((want_z ? (xz & static_cast<uint8_t>(~val)) : (xz & val)) != 0) {
                return true;
            }
        }

        return false;
    }

    // Whether the storage behind an lvalue can hold x/z at all: any 4-state leaf
    // under its type. Unknown leaves are conservatively 4-state.
    bool storage_four_state(const Ir& ir, const FnState* fn, Index lv) const {
        const Index root = lvalue_root(ir, lv).root;
        switch (ir.tag(root)) {
            case Inst::Tag::Signal:
                return types::has_four_state_leaf(m.pool, m.signal(ir.payload(root).signal).type);
            case Inst::Tag::Local:
                return fn == nullptr ||
                       types::has_four_state_leaf(m.pool, fn->func->local_types[ir.payload(root).local.index]);
            default:
                return true;
        }
    }

    // The element type of a dynamic array or queue an lvalue chain passes through,
    // nearest the root first, or nullopt. Such an element lives in the container's
    // heap buffer, which its writers (push_back, insert, new[] with an initializer,
    // a whole-container copy) fill from other values without a store the sweep folds
    // into the root, so the root's bits say nothing about it.
    std::optional<Ref> heap_element(const Ir& ir, Index lv) const {
        std::optional<Ref> found;
        for (;;) {
            switch (ir.tag(lv)) {
                case Inst::Tag::ElemSelect: {
                    const auto  es = ir.extra_data<ElemSelect>(ir.payload(lv).op_extra.extra);
                    const Type& at = std::get<Type>(m.pool.get(es.array_type));
                    if (at.kind == Type::Kind::DynArray || at.kind == Type::Kind::Queue) {
                        found = at.element;
                    }
                    lv = ir.payload(lv).op_extra.op;
                    break;
                }
                case Inst::Tag::BitSelect:
                    lv = ir.payload(lv).binary.l;
                    break;
                case Inst::Tag::PartSelect:
                case Inst::Tag::DynPartSelect:
                case Inst::Tag::ArrSlice:
                case Inst::Tag::MemberSelect:
                    lv = ir.payload(lv).op_extra.op;
                    break;
                default:
                    return found;
            }
        }
    }

    // May-z of the storage behind an lvalue. Unknown leaves are conservatively z.
    bool storage_z(const Ir& ir, const FnState* fn, Index lv) const {
        if (const std::optional<Ref> elem = heap_element(ir, lv)) {
            return types::has_four_state_leaf(m.pool, *elem);
        }
        const Index root = lvalue_root(ir, lv).root;
        switch (ir.tag(root)) {
            case Inst::Tag::Signal:
                return sig_z[static_cast<uint32_t>(ir.payload(root).signal)] != 0;
            case Inst::Tag::Local:
                return fn == nullptr || fn->local_z[ir.payload(root).local.index] != 0;
            default:
                return true;
        }
    }

    bool storage_x(const Ir& ir, const FnState* fn, Index lv) const {
        if (const std::optional<Ref> elem = heap_element(ir, lv)) {
            return types::has_four_state_leaf(m.pool, *elem);
        }
        const Index root = lvalue_root(ir, lv).root;
        switch (ir.tag(root)) {
            case Inst::Tag::Signal:
                return sig_x[static_cast<uint32_t>(ir.payload(root).signal)] != 0;
            case Inst::Tag::Local:
                return fn == nullptr || fn->local_x[ir.payload(root).local.index] != 0;
            default:
                return true;
        }
    }

    // Fold may-z / may-x into the storage node behind a store's lhs chain. A
    // partial store is a plain union: a may-analysis needs no kill.
    void store_into(const Ir& ir, FnState* fn, Index lhs, bool rhs_z, bool rhs_x) {
        if (!rhs_z && !rhs_x) {
            return;
        }
        const Index root = lvalue_root(ir, lhs).root;
        switch (ir.tag(root)) {
            case Inst::Tag::Signal: {
                const auto s = static_cast<uint32_t>(ir.payload(root).signal);
                if (rhs_z) {
                    mark(sig_z[s]);
                }
                if (rhs_x) {
                    mark(sig_x[s]);
                }
                break;
            }
            case Inst::Tag::Local:
                if (fn != nullptr) {
                    const uint32_t l = ir.payload(root).local.index;
                    if (rhs_z) {
                        mark(fn->local_z[l]);
                    }
                    if (rhs_x) {
                        mark(fn->local_x[l]);
                    }
                }
                break;
            case Inst::Tag::IfaceSignal: {
                // The member's representative signal; the vif join spreads the bits
                // to every instance the handle may name.
                const auto s = static_cast<uint32_t>(ir.extra_data<IfaceMember>(ir.payload(root).op_extra.extra).signal);
                if (rhs_z) {
                    mark(sig_z[s]);
                }
                if (rhs_x) {
                    mark(sig_x[s]);
                }
                break;
            }
            default:
                // Args are read-only; a class property (HandleDeref) is no tracked
                // storage node, and every read of one is conservatively x/z.
                break;
        }
    }

    // Conservative may-x of a value-producing op: x if any operand is x or z.
    // Uses for_each_operand, not operands(), so the six tags whose operands do
    // not all fit one span are covered too -- InsideSet is value-producing and
    // reads its members through that tail.
    uint8_t operand_x(const Ir& ir, Index i) const {
        uint8_t x = 0;
        ir.for_each_operand(i, [&](Index op) { x |= x_of(op) | z_of(op); });

        return x;
    }

    // Whether a packed select of `width` bits at the constant offset `offset`
    // into `base` is in range. A select outside its base reads x (LRM 11.5.1),
    // whatever the operands hold; a runtime offset may be outside, so it counts
    // as out of range. The offset is read as the backend reads it (const_offset).
    bool select_in_range(Index base, std::optional<int64_t> offset, uint32_t width) const {
        const int64_t base_width = types[static_cast<uint32_t>(base)].width;
        return offset && *offset >= 0 && *offset + int64_t{ width } <= base_width;
    }

    // The bits of a result the lowering is said to emit fully known, whatever its
    // operands. Pessimistic by type: a 2-state, real, string or void result has no
    // plane to carry x or z (Typing.h), so it is clean by construction. A 4-state
    // one is may-x and may-z unless known_four_state lists its tag with the reason
    // the lowering never sets an unknown bit there. A tag wrongly put on a definite
    // list thus costs precision, never soundness.
    void known_result(uint32_t raw, Inst::Tag t) {
        const uint8_t open = types[raw].four_state && !known_four_state(t) ? 1 : 0;
        val_x[raw]         = open;
        val_z[raw]         = open;
    }

    // The tags whose 4-state result type never carries an unknown bit. An
    // allowlist: a tag not named here is not assumed known.
    static bool known_four_state(Inst::Tag t) {
        switch (t) {
            // LRM 6.16.9: atoi() and its kin return `integer` read from the
            // string's characters, which hold no x or z.
            case Inst::Tag::StrAtoi:
            case Inst::Tag::StrAtohex:
            case Inst::Tag::StrAtooct:
            case Inst::Tag::StrAtobin:
            // A string's bytes as a packed value: characters hold no x or z.
            case Inst::Tag::StrToPacked:
            // A real holds no x or z, so neither does the integer or bit pattern
            // converted from it (LRM 6.12.2, 20.5).
            case Inst::Tag::FtoI:
            case Inst::Tag::FtoITrunc:
            case Inst::Tag::FBitcast:
                return true;
            default:
                return false;
        }
    }

    // One forward pass over a body. `fn` is the enclosing function's state, or
    // null for a process. Exhaustive over tags so a new op fails to compile here
    // until its x/z behavior is classified.
    void sweep(const Ir& ir, std::span<const ValueType> body_types, FnState* fn) {
        types = body_types;
        val_z.assign(ir.inst_count(), 0);
        val_x.assign(ir.inst_count(), 0);
        for (uint32_t raw = 0; raw < ir.inst_count(); ++raw) {
            const Index          i = static_cast<Index>(raw);
            const Inst::Payload& p = ir.payload(i);
            // NOTE: the may-x default is applied per arm, NOT here, because the
            // x/z rule differs per tag -- so only the arms whose result is the
            // OR of their operands call operand_x. This is a semantic split, not
            // a safety one: Ir::operands is sound for every tag (it used to
            // decode any Extra payload as an ExtraSlice, fabricating a span on
            // tags like MonitorSet whose record is a StrobePendInfo).

            switch (ir.tag(i)) {
                case Inst::Tag::Constant:
                    val_z[raw] = constant_has(p.ref, /*want_z=*/true);
                    val_x[raw] = constant_has(p.ref, /*want_z=*/false);
                    break;
                case Inst::Tag::Signal:
                    val_z[raw] = sig_z[static_cast<uint32_t>(p.signal)];
                    val_x[raw] = sig_x[static_cast<uint32_t>(p.signal)] |
                                 (preinit && types::has_four_state_leaf(m.pool, m.signal(p.signal).type) ? 1 : 0);
                    break;
                case Inst::Tag::EventNew:
                    // A fresh event handle is a definite 2-state 64-bit word.
                    break;
                case Inst::Tag::InstPath:
                    // A string: no x or z planes.
                    break;
                case Inst::Tag::EventTriggerNbEvent:
                    // A statement: no value.
                    break;
                case Inst::Tag::Arg:
                    // An Arg outside a function cannot occur; stay conservative.
                    val_z[raw] = fn != nullptr ? fn->param_z[p.arg.position] : 1;
                    val_x[raw] = fn != nullptr ? fn->param_x[p.arg.position] : 1;
                    break;
                case Inst::Tag::Local:
                    val_z[raw] = fn != nullptr ? fn->local_z[p.local.index] : 1;
                    val_x[raw] = fn != nullptr ? fn->local_x[p.local.index] : 1;
                    break;

                // Selects narrow their base. An index or offset outside the base
                // reads x (LRM 11.5.1), never z; only a constant one is known to be
                // inside.
                case Inst::Tag::BitSelect:
                    val_z[raw] = z_of(p.binary.l);
                    val_x[raw] =
                      operand_x(ir, i) | (select_in_range(p.binary.l, const_offset(m, ir, p.binary.r), 1) ? 0 : 1);
                    break;
                case Inst::Tag::PartSelect: {
                    // `lsb` is a signed bit position, as the backend reads it: a
                    // window may hang below the vector (`v[1:-2]`).
                    const auto ps = ir.extra_data<PartSelect>(p.op_extra.extra);
                    val_z[raw]    = z_of(p.op_extra.op);
                    val_x[raw] =
                      operand_x(ir, i) |
                      (select_in_range(p.op_extra.op, static_cast<int32_t>(ps.lsb), ps.msb - ps.lsb + 1) ? 0 : 1);
                    break;
                }
                case Inst::Tag::MemberSelect:
                case Inst::Tag::ArrSlice:
                    val_z[raw] = z_of(p.op_extra.op);
                    val_x[raw] = operand_x(ir, i);
                    break;
                case Inst::Tag::DynPartSelect:
                    val_z[raw] = z_of(p.op_extra.op);
                    val_x[raw] = 1; // runtime offset: out-of-range reads x
                    break;
                case Inst::Tag::ElemSelect: {
                    // A fixed-array element narrows its base's z. A dynamic-array or
                    // queue element lives in a separate heap slot that keeps its own
                    // z plane, so a 4-state element may carry z regardless of the
                    // handle; report conservatively.
                    const auto  es = ir.extra_data<ElemSelect>(p.op_extra.extra);
                    const Type& at = std::get<Type>(m.pool.get(es.array_type));
                    if (at.kind == Type::Kind::DynArray || at.kind == Type::Kind::Queue) {
                        val_z[raw] = types::has_four_state_leaf(m.pool, at.element) ? 1 : 0;
                    } else {
                        val_z[raw] = z_of(p.op_extra.op);
                    }
                    val_x[raw] = 1; // runtime index: out-of-range reads x
                    break;
                }

                case Inst::Tag::AssocSelect: {
                    // An associative-array element lives in its own heap slot that
                    // keeps its own z plane, so a 4-state value element may carry z
                    // regardless of the handle; report conservatively.
                    const auto  aa   = ir.extra_data<AssocArg>(p.op_extra.extra);
                    const Type& at   = std::get<Type>(m.pool.get(aa.assoc_type));
                    const bool  four = types::has_four_state_leaf(m.pool, at.element);
                    val_z[raw]       = four ? 1 : 0;
                    val_x[raw]       = four ? 1 : 0;
                    break;
                }
                case Inst::Tag::AssocDefault: {
                    // The pattern default slot is an element slot like any other,
                    // so a 4-state value element may carry x/z.
                    const Type& dt   = std::get<Type>(m.pool.get(p.op_type.type));
                    const bool  four = types::has_four_state_leaf(m.pool, dt.element);
                    val_z[raw]       = four ? 1 : 0;
                    val_x[raw]       = four ? 1 : 0;
                    break;
                }
                case Inst::Tag::ContainerReset:
                case Inst::Tag::AssocNum:
                case Inst::Tag::AssocExists:
                case Inst::Tag::AssocDeleteKey:
                case Inst::Tag::AssocDeleteAll:
                case Inst::Tag::AssocCopy:
                case Inst::Tag::AssocFirst:
                case Inst::Tag::AssocLast:
                case Inst::Tag::AssocNext:
                case Inst::Tag::AssocPrev:
                    // num()/exists() and the traversal status are definite ints;
                    // delete/copy write the handle, not a value plane slot.
                    val_z[raw] = 0;
                    val_x[raw] = 0;
                    break;

                case Inst::Tag::ClassNew:
                    // The object handle is a 2-state 64-bit pointer; never x/z.
                    val_z[raw] = 0;
                    val_x[raw] = 0;
                    break;
                case Inst::Tag::ClassIsA:
                case Inst::Tag::ClassImplements:
                    // A definite 1-bit answer: the test reads a compile-time
                    // constant table through the object's descriptor.
                    val_z[raw] = 0;
                    val_x[raw] = 0;
                    break;
                case Inst::Tag::IfaceRef:
                    // The instance address is a 2-state 64-bit word; never x/z.
                    val_z[raw] = 0;
                    val_x[raw] = 0;
                    break;
                case Inst::Tag::IfaceSignal:
                    // An lvalue on the named member, whose own 4-state planes the
                    // reads and writes off it carry; report conservatively.
                    val_z[raw] = 1;
                    val_x[raw] = 1;
                    break;
                case Inst::Tag::HandleDeref:
                    // An aggregate lvalue rooted at the heap object body, whose
                    // 4-state property leaves keep their own planes; report
                    // conservatively.
                    val_z[raw] = 1;
                    val_x[raw] = 1;
                    break;
                case Inst::Tag::Load:
                    val_z[raw] = z_of(p.unary);
                    val_x[raw] = x_of(p.unary);
                    break;
                case Inst::Tag::Store:
                case Inst::Tag::StoreNb:
                    store_into(ir, fn, p.binary.l, z_of(p.binary.r) != 0, x_of(p.binary.r) != 0);
                    val_x[raw] = 0;
                    break;
                case Inst::Tag::StoreNbDelay:
                case Inst::Tag::StoreInertialDelay: {
                    const auto info = ir.extra_data<StoreNbDelayInfo>(p.op_extra.extra);
                    store_into(ir, fn, p.op_extra.op, z_of(info.value) != 0, x_of(info.value) != 0);
                    val_x[raw] = 0;
                    break;
                }
                case Inst::Tag::StoreNbGated: {
                    const auto info = ir.extra_data<StoreNbGatedInfo>(p.op_extra.extra);
                    store_into(ir, fn, p.op_extra.op, z_of(info.value) != 0, x_of(info.value) != 0);
                    val_x[raw] = 0;
                    break;
                }
                case Inst::Tag::StoreNbEvent: {
                    const auto info = ir.extra_data<StoreNbEventInfo>(p.op_extra.extra);
                    store_into(ir, fn, p.op_extra.op, z_of(info.value) != 0, x_of(info.value) != 0);
                    val_x[raw] = 0;
                    break;
                }
                case Inst::Tag::AggCopy: {
                    // An invalid source select (an out-of-range or x index, LRM 7.4.5)
                    // copies the type's power-on image, which is x for a 4-state leaf.
                    const auto info = ir.extra_data<AggCopyInfo>(p.op_extra.extra);
                    store_into(ir, fn, p.op_extra.op, storage_z(ir, fn, info.src),
                               storage_x(ir, fn, info.src) || may_be_invalid(ir, info.src));
                    val_x[raw] = 0;
                    break;
                }
                case Inst::Tag::DynArrayNew:
                case Inst::Tag::DynArrayNewInit:
                case Inst::Tag::DynArraySize:
                case Inst::Tag::DynArrayDelete:
                case Inst::Tag::DynArrayCopy:
                case Inst::Tag::DynArrayCopyQueue:
                    // size() is a definite int; new / delete / copy write the
                    // handle, not a plane slot.
                    val_z[raw] = 0;
                    val_x[raw] = 0;
                    break;
                case Inst::Tag::QueuePopBack:
                case Inst::Tag::QueuePopFront: {
                    // pop* yields an element; each element keeps its own planes in
                    // the heap buffer, so report conservatively by element domain.
                    const bool four =
                      types::has_four_state_leaf(m.pool, std::get<Type>(m.pool.get(p.op_type.type)).element);
                    val_z[raw] = four ? 1 : 0;
                    val_x[raw] = four ? 1 : 0;
                    break;
                }
                case Inst::Tag::QueueSize:
                case Inst::Tag::QueuePushBack:
                case Inst::Tag::QueuePushFront:
                case Inst::Tag::QueueInsert:
                case Inst::Tag::QueueDeleteIdx:
                case Inst::Tag::QueueDeleteAll:
                case Inst::Tag::QueueCopy:
                case Inst::Tag::HandleCopyNb:
                case Inst::Tag::QueueCopyDyn:
                case Inst::Tag::QueueAppendRange:
                case Inst::Tag::DynArrayReverse:
                case Inst::Tag::DynArraySort:
                case Inst::Tag::DynArrayRsort:
                case Inst::Tag::DynArrayShuffle:
                case Inst::Tag::QueueReverse:
                case Inst::Tag::QueueSort:
                case Inst::Tag::QueueRsort:
                case Inst::Tag::QueueShuffle:
                    // size() is a definite int; the rest are void statements that
                    // permute or write the handle's buffer, not a plane slot.
                    val_z[raw] = 0;
                    val_x[raw] = 0;
                    break;

                // Z-transparent value ops: the z plane rides through their
                // lowerings (an unknown shift count / select condition forces x
                // with z = 0, so joining only the data operands is exact for z).
                case Inst::Tag::Sll:
                case Inst::Tag::Srl:
                case Inst::Tag::Sra:
                    val_z[raw] = z_of(p.binary.l);
                    val_x[raw] = operand_x(ir, i);
                    break;
                case Inst::Tag::Select: {
                    const Select select = ir.extra_data<Select>(p.op_extra.extra);
                    val_z[raw]          = z_of(select.a) | z_of(select.b);
                    val_x[raw]          = operand_x(ir, i);
                    break;
                }
                case Inst::Tag::SelectLazy: {
                    // Either branch's value may reach the result. The branch values
                    // are defined inside the branch regions, so they are no operands
                    // (Ir::for_each_operand) and are joined here by name; the
                    // predicate only gates control flow and carries no z into it.
                    const SelectLazy s = ir.extra_data<SelectLazy>(p.op_extra.extra);
                    val_z[raw]         = z_of(s.then_val) | z_of(s.else_val);
                    val_x[raw] =
                      operand_x(ir, i) | x_of(s.then_val) | z_of(s.then_val) | x_of(s.else_val) | z_of(s.else_val);
                    break;
                }
                case Inst::Tag::Concat:
                    // A 2-state part carries neither plane (lower_concat reads its z as
                    // 0), whatever the bits of the place it was read from say.
                    for (const Index part : ir.region(ir.extra_data<ExtraSlice>(p.extra))) {
                        if (types[static_cast<uint32_t>(part)].four_state) {
                            val_z[raw] |= z_of(part);
                            val_x[raw] |= x_of(part) | z_of(part);
                        }
                    }
                    break;
                case Inst::Tag::Repl:
                    val_z[raw] = z_of(p.repl.value);
                    val_x[raw] = operand_x(ir, i);
                    break;
                case Inst::Tag::StreamReverse:
                    // A pure bit permutation: z rides through unchanged.
                    val_z[raw] = z_of(p.op_imm.op);
                    val_x[raw] = operand_x(ir, i);
                    break;
                case Inst::Tag::ZExt:
                case Inst::Tag::SExt:
                case Inst::Tag::Trunc:
                    // Sign extension replicates a z MSB; truncation keeps low z bits.
                    val_z[raw] = z_of(p.op_type.op);
                    val_x[raw] = operand_x(ir, i);
                    break;
                case Inst::Tag::ToFour:
                    // The operand is 2-state (ir::verify), so the result is must == may
                    // with no z (to_four).
                    val_z[raw] = 0;
                    val_x[raw] = 0;
                    break;
                case Inst::Tag::ToTwo:
                    // A 4-state value assigned to a 2-state target keeps only its must
                    // plane (LRM 6.3.1), so x and z both become 0 and the result has
                    // neither plane.
                    val_z[raw] = 0;
                    val_x[raw] = 0;
                    break;

                // Seed 5: resolution can produce genuine Z (all drivers high-Z) or
                // X (a driver conflict) regardless of operand domains.
                case Inst::Tag::WireRes:
                case Inst::Tag::WandRes:
                case Inst::Tag::WorRes:
                case Inst::Tag::StrengthRes:
                    val_z[raw] = 1;
                    val_x[raw] = 1;
                    break;

                // A tri0/tri1 pull replaces every Z bit with 0 / 1, so its result
                // never carries Z -- the pulled net can be Z-elided even though its
                // driver slots (and the resolution fold) may be Z.
                case Inst::Tag::NetPull:
                // Z-absorbing ops: their lowerings emit a zero z plane (a z input
                // reads as X through the must/may planes). Their may-x is the
                // default operand join computed above, which already treats an
                // absorbed z as producing x.
                case Inst::Tag::Add:
                case Inst::Tag::Sub:
                case Inst::Tag::Mul:
                case Inst::Tag::Band:
                case Inst::Tag::Bor:
                case Inst::Tag::Bxor:
                case Inst::Tag::Bxnor:
                case Inst::Tag::Bnot:
                case Inst::Tag::RedAnd:
                case Inst::Tag::RedOr:
                case Inst::Tag::RedXor:
                case Inst::Tag::Eq:
                case Inst::Tag::Ne:
                case Inst::Tag::ULt:
                case Inst::Tag::SLt:
                case Inst::Tag::ULe:
                case Inst::Tag::SLe:
                case Inst::Tag::UGt:
                case Inst::Tag::SGt:
                case Inst::Tag::UGe:
                case Inst::Tag::SGe:
                case Inst::Tag::CaseEq:
                case Inst::Tag::CasezEq:
                case Inst::Tag::CasexEq:
                case Inst::Tag::WildEq:
                case Inst::Tag::Land:
                case Inst::Tag::Lor:
                case Inst::Tag::Lnot:
                case Inst::Tag::AggEq:
                case Inst::Tag::Limplies:
                case Inst::Tag::Lequiv:
                    // A 2-state result (a case equality, or a compare of 2-state
                    // operands) has no plane to carry x (Typing.h).
                    val_x[raw] = types[raw].four_state ? operand_x(ir, i) : 0;
                    break;

                // Division-family x generators: a zero divisor yields x whatever the
                // operands' own cleanliness (LRM 11.4.2); a nonzero constant divisor
                // leaves only the operands' x (lower_divmod folds the zero test).
                case Inst::Tag::UDiv:
                case Inst::Tag::SDiv:
                case Inst::Tag::UMod:
                case Inst::Tag::SMod: {
                    const std::optional<ConstBits> d = const_bits(m, ir, p.binary.r);
                    val_x[raw]                       = d && d->bits != 0 ? operand_x(ir, i) : 1;
                    break;
                }
                case Inst::Tag::Pow:
                    val_x[raw] = 1;
                    break;

                // $clog2 (LRM 20.8.1) of an operand with an unknown bit is all x
                // (lower_clog2), never z.
                case Inst::Tag::Clog2:
                    val_x[raw] = operand_x(ir, i);
                    break;

                // The `inside` operator (LRM 11.4.13): wildcard-equality tests
                // against the member values and range endpoints, so it is x
                // exactly when an operand is. Reachable only because
                // for_each_operand sees the members; operands() alone would
                // under-approximate, which is why this used to be a hard 1.
                case Inst::Tag::InsideSet:
                    val_x[raw] = operand_x(ir, i);
                    break;

                // Real ops absorb z too: a real value carries no z plane and every
                // float-tag lowering emits z = 0 (ItoF reads the must half;
                // FtoI / FBitcast produce definite bits). A real carries no x plane
                // either, so the integral->float and compare forms are clean
                // (known_result: by type, or by known_four_state for a 4-state
                // integral target).
                case Inst::Tag::FAdd:
                case Inst::Tag::FSub:
                case Inst::Tag::FMul:
                case Inst::Tag::FDiv:
                case Inst::Tag::FPow:
                case Inst::Tag::FNeg:
                case Inst::Tag::FEq:
                case Inst::Tag::FNe:
                case Inst::Tag::FLt:
                case Inst::Tag::FLe:
                case Inst::Tag::FGt:
                case Inst::Tag::FGe:
                case Inst::Tag::UItoF:
                case Inst::Tag::SItoF:
                case Inst::Tag::FtoI:
                case Inst::Tag::FtoITrunc:
                case Inst::Tag::FBitcast:
                case Inst::Tag::FResize:
                case Inst::Tag::RealMathUnary:
                case Inst::Tag::RealMathBinary:
                    known_result(raw, ir.tag(i));
                    break;

                case Inst::Tag::Ret:
                    if (fn != nullptr) {
                        if (z_of(p.unary) != 0) {
                            mark(fn->result_z);
                        }
                        if (x_of(p.unary) != 0) {
                            mark(fn->result_x);
                        }
                    }
                    val_x[raw] = 0;
                    break;
                case Inst::Tag::RetVoid:
                    val_x[raw] = 0;
                    break;
                case Inst::Tag::Call: {
                    // A function shares the task argument ABI: In copies the
                    // actual's value in; Inout copies storage in and out; Out copies
                    // out; Ref aliases the actual's storage live.
                    const CallInfo               ci     = ir.extra_data<CallInfo>(p.extra);
                    const Function&              callee = m.function(ci.func);
                    FnState&                     cs     = fns[static_cast<uint32_t>(ci.func)];
                    const std::span<const Index> args   = ir.region(ci.args);
                    for (size_t k = 0; k < args.size(); ++k) {
                        const ArgDir dir = callee.arg_dirs.empty() ? ArgDir::In : callee.arg_dirs[k];
                        if (dir == ArgDir::In) {
                            if (z_of(args[k]) != 0) {
                                mark(cs.param_z[k]);
                            }
                            if (x_of(args[k]) != 0) {
                                mark(cs.param_x[k]);
                            }
                        }
                        if (dir == ArgDir::Inout || dir == ArgDir::Ref) {
                            if (storage_z(ir, fn, args[k])) {
                                mark(cs.param_z[k]);
                            }
                            if (storage_x(ir, fn, args[k])) {
                                mark(cs.param_x[k]);
                            }
                        }
                        if (dir != ArgDir::In) {
                            store_into(ir, fn, args[k], cs.local_z[k] != 0, cs.local_x[k] != 0);
                        }
                    }
                    val_z[raw] = cs.result_z;
                    val_x[raw] = cs.result_x;
                    break;
                }
                case Inst::Tag::CallVirtual:
                case Inst::Tag::TaskCallVirtual: {
                    // The concrete callee is chosen at run time (any override in the
                    // hierarchy), so a single callee's FnState is not sound. Be
                    // conservative: the result may carry x/z, and every
                    // out/inout/ref actual may be written with x/z. Over-marking
                    // only forgoes an optimization, never correctness.
                    const VirtualCallInfo        vci    = ir.extra_data<VirtualCallInfo>(p.extra);
                    const Function&              callee = m.function(vci.func);
                    const std::span<const Index> args   = ir.region(vci.args);
                    for (size_t k = 0; k < args.size(); ++k) {
                        const ArgDir dir = callee.arg_dirs.empty() ? ArgDir::In : callee.arg_dirs[k];
                        if (dir != ArgDir::In) {
                            store_into(ir, fn, args[k], true, true);
                        }
                    }
                    val_z[raw] = 1;
                    val_x[raw] = 1;
                    break;
                }
                case Inst::Tag::TaskCall: {
                    const TaskCallInfo           ti     = ir.extra_data<TaskCallInfo>(p.extra);
                    const Function&              callee = m.function(ti.func);
                    FnState&                     cs     = fns[static_cast<uint32_t>(ti.func)];
                    const std::span<const Index> args   = ir.region(ti.args);
                    for (size_t k = 0; k < args.size(); ++k) {
                        const ArgDir dir = callee.arg_dirs[k];
                        // Copy-in reads the actual's value (In) or storage (Inout);
                        // copy-out writes the formal's frame local back. A ref
                        // formal reads the actual's storage on entry and writes any
                        // x/z it produces straight back (live), like an inout.
                        if (dir == ArgDir::In) {
                            if (z_of(args[k]) != 0) {
                                mark(cs.param_z[k]);
                            }
                            if (x_of(args[k]) != 0) {
                                mark(cs.param_x[k]);
                            }
                        }
                        if (dir == ArgDir::Inout || dir == ArgDir::Ref) {
                            if (storage_z(ir, fn, args[k])) {
                                mark(cs.param_z[k]);
                            }
                            if (storage_x(ir, fn, args[k])) {
                                mark(cs.param_x[k]);
                            }
                        }
                        if (dir != ArgDir::In) {
                            store_into(ir, fn, args[k], cs.local_z[k] != 0, cs.local_x[k] != 0);
                        }
                    }
                    val_x[raw] = 0;
                    break;
                }

                case Inst::Tag::ReadMem: {
                    // Seed 3: the file may contain x and z digits (LRM 21.4). A 2-state
                    // memory reads x/z as 0 and stays clean. What decides is a 4-state
                    // leaf anywhere under the target's type: a memory held as a member
                    // of a struct, a dynamic array or queue, a frame local (a formal
                    // included) or an interface member reached through a handle are
                    // all folded like any other store (store_into); a class property's
                    // reads are conservative anyway.
                    const ReadMemInfo info = ir.extra_data<ReadMemInfo>(p.op_extra.extra);
                    if (storage_four_state(ir, fn, info.target)) {
                        store_into(ir, fn, info.target, true, true);
                    }
                    val_x[raw] = 0;
                    break;
                }
                case Inst::Tag::Fscanf:
                case Inst::Tag::Sscanf: {
                    // Seed 4: %h / %b / %o accept x, z and ? digits (LRM Table
                    // 21-7), which land in a 4-state target's planes. A 2-state
                    // target has no such plane; the runtime drops parsed x/z to 0.
                    const ScanfInfo info = ir.extra_data<ScanfInfo>(p.extra);
                    for (const Index out : ir.region(info.args)) {
                        if (storage_four_state(ir, fn, out)) {
                            store_into(ir, fn, out, true, true);
                        }
                    }
                    val_x[raw] = 0;
                    break;
                }
                case Inst::Tag::ValuePlusArgs: {
                    // Writes its target from clean ASCII digits, or 'bx on an
                    // illegal character (LRM 21.6 says "'bx", never z), so it seeds
                    // x but not z. The status result itself is definite.
                    std::array<Index, 4> scratch{};
                    for (const Index out : ir.operands(i, scratch)) {
                        if (storage_four_state(ir, fn, out)) {
                            store_into(ir, fn, out, false, true);
                        }
                    }
                    val_x[raw] = 0;
                    break;
                }

                case Inst::Tag::Fork: {
                    // A fork child receives each capture as a GC box HANDLE by value
                    // (lower/Statements.cpp's lower_fork), so an arg is an ordinary In scalar and
                    // is treated exactly like a Call's In actual. The shared variable's
                    // own x/z does not travel here at all: it lives in the box's single
                    // field, and a child's write to it is an ordinary store through a
                    // class member, which the Store cases already sweep. Every child
                    // takes the same capture list, so arg k feeds formal k of every
                    // child.
                    const ForkInfo               fi   = ir.extra_data<ForkInfo>(p.extra);
                    const std::span<const Index> args = ir.region(fi.args);
                    for (const Index kid : ir.region(fi.children)) {
                        FnState& cs = fns[static_cast<uint32_t>(kid)];
                        for (size_t k = 0; k < args.size(); ++k) {
                            if (z_of(args[k]) != 0) {
                                mark(cs.param_z[k]);
                            }
                            if (x_of(args[k]) != 0) {
                                mark(cs.param_x[k]);
                            }
                        }
                    }
                    val_x[raw] = 0;
                    break;
                }

                // Valueless or always-known, as known_result decides by the result
                // type. Region bodies are swept flatly by this same loop (their
                // stores land through the Store cases), so only the node itself is
                // classified here.
                case Inst::Tag::Cond:
                case Inst::Tag::Switch:
                case Inst::Tag::Loop:
                case Inst::Tag::Break:
                case Inst::Tag::Continue:
                case Inst::Tag::NamedBlock:
                case Inst::Tag::Disable:
                case Inst::Tag::DisableRemote:
                case Inst::Tag::DisableAbort:
                case Inst::Tag::DeferFlush:
                case Inst::Tag::Delay:
                case Inst::Tag::Wait:
                case Inst::Tag::Display:
                case Inst::Tag::FDisplay:
                case Inst::Tag::StrobePend:
                case Inst::Tag::ReactivePend:
                case Inst::Tag::ExpectWait:
                case Inst::Tag::ExpectWake:
                // Process control (LRM 9.7): a status word, a handle, or a
                // statement -- all definite 2-state, none derived from an operand's
                // planes.
                case Inst::Tag::ProcQuery:
                case Inst::Tag::ProcCtl:
                case Inst::Tag::ProcWait:
                case Inst::Tag::SyncWait:
                case Inst::Tag::SyncCtl:
                // Functional coverage (LRM 19): a handle, a percentage, a bin count,
                // or a statement -- all definite 2-state, none derived from an
                // operand's planes.
                case Inst::Tag::CoverQuery:
                case Inst::Tag::CoverCtl:
                case Inst::Tag::MonitorSet:
                case Inst::Tag::MonitorEmit:
                case Inst::Tag::MonitorOn:
                case Inst::Tag::MonitorOff:
                case Inst::Tag::TimeFormat:
                case Inst::Tag::Finish:
                case Inst::Tag::ProgramExit:
                case Inst::Tag::CaseViol:
                case Inst::Tag::TaggedCheck:
                case Inst::Tag::Severity:
                case Inst::Tag::Fflush:
                case Inst::Tag::SimTime:
                case Inst::Tag::Random:
                case Inst::Tag::DistUnary:
                case Inst::Tag::DistBinary:
                case Inst::Tag::Urandom:
                case Inst::Tag::UrandomSeeded:
                case Inst::Tag::UrandomRange:
                case Inst::Tag::ObjRandom:
                case Inst::Tag::ObjRandSeed:
                case Inst::Tag::RandcNext:
                case Inst::Tag::EventTrigger:
                case Inst::Tag::EventTriggerNb:
                case Inst::Tag::EventTriggerNbDelayed:
                case Inst::Tag::EventTriggered:
                case Inst::Tag::HandleIdentity:
                case Inst::Tag::Ctz:
                case Inst::Tag::Clz:
                case Inst::Tag::CountBits:
                case Inst::Tag::OneHot:
                case Inst::Tag::OneHot0:
                case Inst::Tag::IsUnknown:
                case Inst::Tag::StrLen:
                case Inst::Tag::StrGetc:
                case Inst::Tag::StrPutc:
                case Inst::Tag::StrCmp:
                case Inst::Tag::StrICmp:
                case Inst::Tag::StrRepl:
                case Inst::Tag::TaggedFmtP:
                case Inst::Tag::StrUpper:
                case Inst::Tag::StrLower:
                case Inst::Tag::StrSubstr:
                case Inst::Tag::EnumName:
                case Inst::Tag::ContainerFmtP:
                case Inst::Tag::StrFromPacked:
                case Inst::Tag::StrToPacked:
                case Inst::Tag::StrAppendPacked:
                case Inst::Tag::StrAtoi:
                case Inst::Tag::StrAtohex:
                case Inst::Tag::StrAtooct:
                case Inst::Tag::StrAtobin:
                case Inst::Tag::StrAtoreal:
                case Inst::Tag::StrItoa:
                case Inst::Tag::StrHextoa:
                case Inst::Tag::StrOctoa:
                case Inst::Tag::StrBintoa:
                case Inst::Tag::StrRealtoa:
                case Inst::Tag::System:
                case Inst::Tag::FopenFd:
                case Inst::Tag::FopenMcd:
                case Inst::Tag::Fclose:
                case Inst::Tag::Fgetc:
                case Inst::Tag::Ungetc:
                case Inst::Tag::Feof:
                case Inst::Tag::Ftell:
                case Inst::Tag::Fseek:
                case Inst::Tag::Rewind:
                case Inst::Tag::Fgets:
                case Inst::Tag::Sformat:
                case Inst::Tag::Sformatf:
                case Inst::Tag::Ferror:
                case Inst::Tag::FreadWord:
                case Inst::Tag::FreadMem:
                case Inst::Tag::TestPlusArgs:
                case Inst::Tag::DumpFile:
                case Inst::Tag::DumpVars:
                case Inst::Tag::DumpLimit:
                case Inst::Tag::DumpControl:
                    known_result(raw, ir.tag(i));
                    break;
            }
        }
    }
};

// Whether a body holds a park that arms its process's wake word. A flat scan of the
// instruction column: the region tree is irrelevant, only whether such an op occurs at all
// (a dead branch counts, which costs a process its static subscription, never a wrong
// answer). See TagInfo::arms_wake.
bool body_arms_wake(const Ir& ir) {
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        if (tag_info(ir.tag(static_cast<Index>(k))).arms_wake) {
            return true;
        }
    }

    return false;
}

// Shape eligible for coroutine elision. A BLACKLIST: `tag_info().blocks_thunk`
// covers the unconditional disqualifiers, and the two payload-dependent ones are
// spelled out here. Note the polarity -- an unclassified opcode stays eligible,
// unlike the comb-fusion whitelist. See TagInfo in Analysis.h.
bool is_simple_always(const Process& p) {
    if (p.activation != Activation::Always || p.wait_events.empty()) {
        return false;
    }
    for (uint32_t k = 0; k < p.ir.inst_count(); ++k) {
        const Index     idx = static_cast<Index>(k);
        const Inst::Tag t   = p.ir.tag(idx);
        if (tag_info(t).blocks_thunk) {
            return false;
        }
        switch (t) {
            case Inst::Tag::Severity:
                // A deferred immediate assertion needs a record slot anchored on
                // the coroutine; a plain $error / $info does not.
                if (p.ir.extra_data<SeverityInfo>(p.ir.payload(idx).extra).defer != 0) {
                    return false;
                }
                break;
            case Inst::Tag::NamedBlock:
                // A block some `disable` names from OUTSIDE has to record the handle
                // of whoever is inside it, and a thunk has none. A purely lexical
                // target is a bare region plus a branch and stays eligible, which is
                // what keeps V1's form free.
                if (p.ir.extra_data<BlockInfo>(p.ir.payload(idx).extra).remote != 0) {
                    return false;
                }
                break;
            case Inst::Tag::DisableRemote:
                // The disabler side is forced too, for a different reason: the target
                // id it carries is per-INSTANCE, and only a thunk group is ever
                // shared across instances, so a shared body would bake the wrong id.
                return false;
            case Inst::Tag::Store: {
                // A blocking write to a signal in the process's own sensitivity
                // list would self-retrigger, which an elided coroutine cannot
                // service. Membership in the raw wait list is identical to
                // membership in the deduped canonical set, so scan it directly.
                const LvalueRoot r = lvalue_root(p.ir, p.ir.payload(idx).binary.l);
                if (p.ir.tag(r.root) != Inst::Tag::Signal) {
                    break;
                }
                const Signal sig = p.ir.payload(r.root).signal;
                for (const WaitEvent& w : p.wait_events) {
                    if (w.signal == sig) {
                        return false;
                    }
                }
                break;
            }
            default:
                break;
        }
    }

    return true;
}

// Assemble the comb-fusion verdict. The CHECK ORDER IS LOAD BEARING: the
// simple-always test must come first, which is what keeps the deferred-store arms
// of `body_verdict` unreachable and the verdict histogram stable.
CombFuse comb_fuse_verdict(const Process& p, const ProcessFacts& pf, CombFuse body_verdict) {
    if (!pf.simple_always) {
        return CombFuse::NotSimpleAlways;
    }
    // Level-only: comb fusion reasons about settled values, so an edge-triggered
    // member belongs to identical-sensitivity fusion instead.
    for (const WaitEvent& w : p.wait_events) {
        if (w.edge != Edge::Any) {
            return CombFuse::EdgeSensitive;
        }
    }
    if (body_verdict != CombFuse::Eligible) {
        return body_verdict;
    }
    // Every read signal must be in the sensitivity list, else a spurious run
    // observes state the unfused schedule never samples. Verified here rather than
    // trusting the frontend's inference: explicit lists and any inference gap fail
    // mechanically.
    for (const Signal s : pf.body.reads) {
        bool in_sens = false;
        for (const WaitEvent& w : p.wait_events) {
            if (w.signal == s) {
                in_sens = true;
                break;
            }
        }
        if (!in_sens) {
            return CombFuse::ReadOutsideSens;
        }
    }

    return CombFuse::Eligible;
}

// The x / z content of a materialized constant table's image
// (SignalInfo::const_data). The image is leaf-major, as the lowerer wrote it: an
// unpacked array is its elements back to back, an unpacked struct its fields in
// declaration order, and a leaf its canonical planes, [val][xz] for a 4-state leaf
// and [val] alone for a 2-state one. The walk follows the type, not the byte
// count. A bit is z when xz & ~val and x when xz & val.
struct ImageUnknown {
    bool z = false;
    bool x = false;
};

void scan_image(const Module& m, Ref type, std::span<const uint8_t>& cursor, ImageUnknown& out) {
    if (types::contains_struct(m.pool, type)) {
        const Type& t = std::get<Type>(m.pool.get(type));
        if (t.kind == Type::Kind::UnpackedArray) {
            for (uint32_t k = 0; k < types::array_dim(t); ++k) {
                scan_image(m, t.element, cursor, out);
            }
        } else {
            for (const Field& f : m.pool.struct_fields(t.fields_id)) {
                scan_image(m, f.type, cursor, out);
            }
        }
        return;
    }
    // A leaf, or arrays of leaves: the layout of an unpacked array is its leaf's,
    // with the whole element count in byte_count.
    const Layout lay = m.pool.layout(type);
    assert(cursor.size() >= lay.byte_count && "a constant table's image matches its type");
    if (lay.domain == Domain::Four) {
        const uint32_t pb = plane_bytes(lay.width);
        for (uint32_t el = 0; el + 2 * pb <= lay.byte_count; el += 2 * pb) {
            for (uint32_t k = 0; k < pb; ++k) {
                const uint8_t val = cursor[el + k];
                const uint8_t xz  = cursor[el + pb + k];
                out.z             = out.z || (xz & static_cast<uint8_t>(~val)) != 0;
                out.x             = out.x || (xz & val) != 0;
            }
        }
    }
    cursor = cursor.subspan(lay.byte_count);
}

// The storage a statement writes whole, for the store forms that write their
// destination outright: a blocking store or a whole-object copy. nullopt for any
// other statement, and for a select chain (which writes part of its root).
std::optional<Index> whole_store_target(const Ir& ir, Index s) {
    Index lhs{};
    switch (ir.tag(s)) {
        case Inst::Tag::Store:
            lhs = ir.payload(s).binary.l;
            break;
        case Inst::Tag::AggCopy:
            lhs = ir.payload(s).op_extra.op;
            break;
        default:
            return std::nullopt;
    }
    const LvalueRoot r = lvalue_root(ir, lhs);
    if (!r.whole) {
        return std::nullopt;
    }

    return r.root;
}

// Per frame local of `ir`: whether its power-on value is unobservable because
// the first instruction that uses it at all is a whole store in the body's
// top-level statement list. A top-level statement runs on every entry before
// every later instruction, and instructions are numbered in program order (a
// nested region's instructions precede the statement that holds them), so no
// read can come first. Uses are operands, so a Local instruction shared by
// several users is counted at its first user.
std::vector<bool> locals_written_first(const Ir& ir, size_t nlocals) {
    constexpr uint32_t    unused = UINT32_MAX;
    std::vector<uint32_t> first_use(nlocals, unused);
    for (uint32_t k = 0; k < ir.inst_count(); ++k) {
        ir.for_each_operand(static_cast<Index>(k), [&](Index op) {
            if (ir.tag(op) == Inst::Tag::Local) {
                uint32_t& f = first_use[ir.payload(op).local.index];
                f           = std::min(f, k);
            }
        });
    }
    std::vector<bool> written(nlocals, false);
    for (const Index s : ir.root()) {
        const std::optional<Index> lhs = whole_store_target(ir, s);
        if (!lhs || ir.tag(*lhs) != Inst::Tag::Local) {
            continue;
        }
        const uint32_t l = ir.payload(*lhs).local.index;
        // A whole copy that reads the local it writes (`s_t s = s;`) copies the
        // power-on value: the read is an operand of the same statement.
        bool self = false;
        if (ir.tag(s) == Inst::Tag::AggCopy) {
            const Index src = lvalue_root(ir, ir.extra_data<AggCopyInfo>(ir.payload(s).op_extra.extra).src).root;
            self            = ir.tag(src) == Inst::Tag::Local && ir.payload(src).local.index == l;
        }
        written[l] = written[l] || (!self && first_use[l] == static_cast<uint32_t>(s));
    }

    return written;
}

// Every signal a virtual interface handle can reach (DesignFacts::vif_reachable).
// The frontend records which instance scopes a handle may name
// (Module::vif_scopes); every instance of the same interface definition is
// reachable, keyed on the definition name, which is what the state-type dedup
// keys on too.
std::vector<bool> vif_reachable(const Module& m) {
    std::vector<bool> reach(m.signals().size(), false);
    if (m.vif_scopes.empty()) {
        return reach;
    }
    std::vector<std::string_view>     defs;
    std::vector<const InstanceScope*> work;
    for (const InstanceScope& top : m.tops()) {
        work.push_back(&top);
    }
    std::vector<const InstanceScope*> all;
    while (!work.empty()) {
        const InstanceScope* s = work.back();
        work.pop_back();
        all.push_back(s);
        if (std::ranges::contains(m.vif_scopes, s->id)) {
            defs.push_back(s->def_name);
        }
        for (const InstanceScope& c : s->children) {
            work.push_back(&c);
        }
    }
    for (const InstanceScope* s : all) {
        if (std::ranges::contains(defs, std::string_view{ s->def_name })) {
            for (const Signal sg : s->signals) {
                reach[static_cast<uint32_t>(sg)] = true;
            }
        }
    }

    return reach;
}

// The sets ValueSweep::vif_sets joins: for each interface definition a handle can
// name, the n-th declared signal of every instance of it. Instances of one
// definition declare the same signals in the same order; if they do not (two
// parameterizations under one name), all their signals form one set, which is
// coarser and still sound.
std::vector<std::vector<Signal>> vif_member_sets(const Module& m) {
    std::vector<std::vector<Signal>> sets;
    if (m.vif_scopes.empty()) {
        return sets;
    }
    std::vector<const InstanceScope*> work;
    std::vector<const InstanceScope*> all;
    std::vector<std::string_view>     defs;
    for (const InstanceScope& top : m.tops()) {
        work.push_back(&top);
    }
    while (!work.empty()) {
        const InstanceScope* s = work.back();
        work.pop_back();
        all.push_back(s);
        if (std::ranges::contains(m.vif_scopes, s->id) && !std::ranges::contains(defs, std::string_view{ s->def_name })) {
            defs.push_back(s->def_name);
        }
        for (const InstanceScope& c : s->children) {
            work.push_back(&c);
        }
    }
    for (const std::string_view def : defs) {
        std::vector<const InstanceScope*> inst;
        for (const InstanceScope* s : all) {
            if (s->def_name == def) {
                inst.push_back(s);
            }
        }
        const size_t n       = inst.front()->signals.size();
        const bool   aligned = std::ranges::all_of(inst, [n](const InstanceScope* s) { return s->signals.size() == n; });
        if (!aligned) {
            std::vector<Signal>& set = sets.emplace_back();
            for (const InstanceScope* s : inst) {
                set.insert(set.end(), s->signals.begin(), s->signals.end());
            }
            continue;
        }
        for (size_t k = 0; k < n; ++k) {
            std::vector<Signal>& set = sets.emplace_back();
            for (const InstanceScope* s : inst) {
                set.push_back(s->signals[k]);
            }
        }
    }

    return sets;
}

// DesignFacts::unit_twins: group the instances of every unit with more than
// one, and list for each of the unit's signals the signal every instance holds
// for it.
std::vector<std::vector<Signal>> unit_twins(const Module& m) {
    std::vector<std::pair<uint32_t, const InstanceScope*>> scoped;
    std::vector<const InstanceScope*>                      work;
    for (const InstanceScope& top : m.tops()) {
        work.push_back(&top);
    }
    while (!work.empty()) {
        const InstanceScope* s = work.back();
        work.pop_back();
        if (s->unit != InstanceScope::no_unit) {
            scoped.emplace_back(s->unit, s);
        }
        for (const InstanceScope& c : s->children) {
            work.push_back(&c);
        }
    }
    std::ranges::stable_sort(scoped, {}, &std::pair<uint32_t, const InstanceScope*>::first);
    std::vector<std::vector<Signal>> twins;
    for (size_t lo = 0; lo < scoped.size();) {
        size_t hi = lo;
        while (hi < scoped.size() && scoped[hi].first == scoped[lo].first) {
            ++hi;
        }
        if (hi - lo >= 2) {
            const size_t n = scoped[lo].second->locals.size();
            for (size_t k = 0; k < n; ++k) {
                std::vector<Signal>& set = twins.emplace_back();
                for (size_t i = lo; i < hi; ++i) {
                    assert(scoped[i].second->locals.size() == n && "instances of one unit define different signals");
                    set.push_back(scoped[i].second->locals[k]);
                }
            }
        }
        lo = hi;
    }

    return twins;
}

// Join the per-instruction bits of the bodies a unit's instances may run as one
// code (DesignFacts::process_values / function_values). The backend lowers a unit's
// group or subroutine once and runs it in every instance whose lowering would be the
// same, so a claim it is lowered with must hold in each of them: what one instance
// reads (its own signals, the parent signals bound to its ports, the arguments its
// callers pass) can make a value x that is clean in another. Twins are the n-th
// process of each instance of a unit, in module order, and a unit's n-th function
// (InstanceScope::fn_locals). Only bodies of one shape (the same instruction tags)
// can share code, so only they are joined; the join is an OR, which keeps every
// claim sound.
void join_twin_bodies(const Module& m, DesignFacts& facts) {
    std::vector<std::pair<uint32_t, uint32_t>>             unit_of_scope; // (scope id, unit)
    std::vector<std::pair<uint32_t, const InstanceScope*>> scoped;
    std::vector<const InstanceScope*>                      work;
    for (const InstanceScope& top : m.tops()) {
        work.push_back(&top);
    }
    while (!work.empty()) {
        const InstanceScope* s = work.back();
        work.pop_back();
        if (s->unit != InstanceScope::no_unit) {
            unit_of_scope.emplace_back(s->id, s->unit);
            scoped.emplace_back(s->unit, s);
        }
        for (const InstanceScope& c : s->children) {
            work.push_back(&c);
        }
    }
    std::ranges::sort(unit_of_scope);
    const auto unit_of = [&](uint32_t scope) -> std::optional<uint32_t> {
        const auto it = std::ranges::lower_bound(unit_of_scope, std::pair{ scope, 0u });
        if (it == unit_of_scope.end() || it->first != scope) {
            return std::nullopt;
        }
        return it->second;
    };
    const auto join = [&](std::vector<ValueBits>& bits, std::span<const Ir* const> irs, std::span<const uint32_t> set) {
        if (set.size() < 2) {
            return;
        }
        const Ir& first = *irs[set[0]];
        for (const uint32_t b : set) {
            const Ir& ir = *irs[b];
            if (ir.inst_count() != first.inst_count()) {
                return;
            }
            for (uint32_t k = 0; k < ir.inst_count(); ++k) {
                if (ir.tag(static_cast<Index>(k)) != first.tag(static_cast<Index>(k))) {
                    return;
                }
            }
        }
        for (uint32_t k = 0; k < first.inst_count(); ++k) {
            bool x = false, z = false;
            for (const uint32_t b : set) {
                x = x || bits[b].x[k];
                z = z || bits[b].z[k];
            }
            for (const uint32_t b : set) {
                bits[b].x[k] = x;
                bits[b].z[k] = z;
            }
        }
    };

    // Processes: the n-th process of each instance, keyed (unit, n).
    std::vector<const Ir*>                                          proc_irs;
    std::vector<std::pair<std::pair<uint32_t, uint32_t>, uint32_t>> keyed; // ((unit, n), process)
    std::vector<std::pair<uint32_t, uint32_t>>                      seen;  // (scope, count so far)
    for (uint32_t k = 0; k < m.processes().size(); ++k) {
        const Process& p = m.processes()[k];
        proc_irs.push_back(&p.ir);
        const std::optional<uint32_t> unit = p.scope == Process::no_scope ? std::nullopt : unit_of(p.scope);
        if (!unit) {
            continue;
        }
        auto it = std::ranges::find(seen, p.scope, &std::pair<uint32_t, uint32_t>::first);
        if (it == seen.end()) {
            seen.emplace_back(p.scope, 0);
            it = seen.end() - 1;
        }
        keyed.push_back({ { *unit, it->second++ }, k });
    }
    std::ranges::stable_sort(keyed, {}, &std::pair<std::pair<uint32_t, uint32_t>, uint32_t>::first);
    std::vector<uint32_t> set;
    for (size_t lo = 0; lo < keyed.size();) {
        set.clear();
        size_t hi = lo;
        for (; hi < keyed.size() && keyed[hi].first == keyed[lo].first; ++hi) {
            set.push_back(keyed[hi].second);
        }
        join(facts.process_values, proc_irs, set);
        lo = hi;
    }

    // Functions: a unit's n-th function in each of its instances.
    std::vector<const Ir*> fn_irs;
    for (uint32_t f = 0; f < m.function_count(); ++f) {
        fn_irs.push_back(&m.function(static_cast<FunctionId>(f)).ir);
    }
    std::ranges::stable_sort(scoped, {}, &std::pair<uint32_t, const InstanceScope*>::first);
    for (size_t lo = 0; lo < scoped.size();) {
        size_t hi = lo;
        while (hi < scoped.size() && scoped[hi].first == scoped[lo].first) {
            ++hi;
        }
        for (size_t n = 0; n < scoped[lo].second->fn_locals.size(); ++n) {
            set.clear();
            for (size_t i = lo; i < hi; ++i) {
                if (n < scoped[i].second->fn_locals.size()) {
                    set.push_back(static_cast<uint32_t>(scoped[i].second->fn_locals[n]));
                }
            }
            join(facts.function_values, fn_irs, set);
        }
        lo = hi;
    }
}

// Joins the marks of every instance of each definition into all of them: a virtual interface
// handle picks its instance at run time, and instances of a definition share one state layout.
template<class Mark, class Join>
void spread_by_definition(const Module& m, std::vector<Mark>& marks, Join join) {
    ankerl::unordered_dense::map<std::string, std::vector<Mark>> want;
    const auto note = [&](auto&& self, const InstanceScope& sc) -> void {
        auto& w = want[sc.def_name];
        w.resize(std::max(w.size(), sc.signals.size()), Mark{});
        for (uint32_t k = 0; k < sc.signals.size(); ++k) {
            w[k] = join(w[k], marks[static_cast<uint32_t>(sc.signals[k])]);
        }
        for (const InstanceScope& c : sc.children) {
            self(self, c);
        }
    };
    const auto apply = [&](auto&& self, const InstanceScope& sc) -> void {
        const auto& w = want[sc.def_name];
        for (uint32_t k = 0; k < sc.signals.size() && k < w.size(); ++k) {
            const auto si = static_cast<uint32_t>(sc.signals[k]);
            marks[si]     = join(marks[si], w[k]);
        }
        for (const InstanceScope& c : sc.children) {
            self(self, c);
        }
    };
    for (const InstanceScope& top : m.tops()) {
        note(note, top);
    }
    for (const InstanceScope& top : m.tops()) {
        apply(apply, top);
    }
}

// Signals some handle nonblocking-writes (DesignFacts::vif_nba).
std::vector<bool> collect_vif_nba(const Module& m) {
    std::vector<bool> vif_nba(m.signals().size(), false);
    bool              any  = false;
    const auto        scan = [&](const Ir& ir, bool whole_body_is_vif) {
        for (size_t k = 0; k < ir.inst_count(); ++k) {
            const auto idx      = static_cast<Index>(k);
            const bool deferred = ir.tag(idx) == Inst::Tag::StoreNbDelay || ir.tag(idx) == Inst::Tag::StoreNbEvent;
            const bool gated    = ir.tag(idx) == Inst::Tag::StoreNbGated;
            const bool handle   = ir.tag(idx) == Inst::Tag::HandleCopyNb;
            if (ir.tag(idx) != Inst::Tag::StoreNb && !deferred && !gated && !handle) {
                continue;
            }
            const LvalueRoot r =
              lvalue_root(ir, deferred || gated || handle ? ir.payload(idx).op_extra.op : ir.payload(idx).binary.l);
            if (ir.tag(r.root) == Inst::Tag::IfaceSignal) {
                vif_nba[static_cast<uint32_t>(ir.extra_data<IfaceMember>(ir.payload(r.root).op_extra.extra).signal)] =
                  true;
                any = true;
                continue;
            }
            // Inside handle-dispatched subroutines, bare member references are handle writes.
            if (whole_body_is_vif && ir.tag(r.root) == Inst::Tag::Signal) {
                vif_nba[static_cast<uint32_t>(ir.payload(r.root).signal)] = true;
                any                                                       = true;
            }
        }
    };
    for (const Process& pr : m.processes()) {
        scan(pr.ir, /*whole_body_is_vif=*/false);
    }
    for (size_t f = 0; f < m.function_count(); ++f) {
        const Function& fn = m.function(static_cast<FunctionId>(f));
        scan(fn.ir, fn.takes_iface_ctx);
    }
    if (any) {
        spread_by_definition(m, vif_nba, std::logical_or<bool>{});
    }
    return vif_nba;
}

// Signals some handle waits on, per edge (DesignFacts::vif_wait).
std::vector<std::array<bool, 3>> collect_vif_waits(const Module& m) {
    const auto                       n = m.signals().size();
    std::vector<std::array<bool, 3>> vif_wait(n, { false, false, false });
    const auto                       scan = [&](const Ir& ir) {
        for (size_t k = 0; k < ir.inst_count(); ++k) {
            const auto idx = static_cast<Index>(k);
            if (ir.tag(idx) != Inst::Tag::Wait) {
                continue;
            }
            for (const WaitEdge& we : ir.wait_edges(ir.payload(idx).extra)) {
                if (we.inst != kNoWaitHandle) {
                    vif_wait[static_cast<uint32_t>(we.signal)][we.edge] = true;
                }
            }
        }
    };
    for (const Process& pr : m.processes()) {
        scan(pr.ir);
    }
    for (size_t f = 0; f < m.function_count(); ++f) {
        scan(m.function(static_cast<FunctionId>(f)).ir);
    }
    std::array<bool, 3> any{ false, false, false };
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t e = 0; e < 3; ++e) {
            any[e] = any[e] || vif_wait[i][e];
        }
    }
    if (any[0] || any[1] || any[2]) {
        spread_by_definition(m, vif_wait, [](std::array<bool, 3> a, const std::array<bool, 3>& b) {
            return std::array<bool, 3>{ a[0] || b[0], a[1] || b[1], a[2] || b[2] };
        });
    }
    return vif_wait;
}
} // namespace

DesignFacts analyze(const Module& m, AnalyzeOptions options) {
    const size_t nsig  = m.signals().size();
    const size_t nproc = m.processes().size();
    const size_t nfn   = m.function_count();

    DesignFacts facts;
    facts.processes.resize(nproc);
    facts.functions.resize(nfn);

    // ---- One structural walk per body. ----
    Structural st{ .m = m };
    st.driven.assign(nsig, false);
    st.ptr_arg.assign(nsig, false);
    st.ref_arg.assign(nsig, false);
    st.partial_candidate.assign(nsig, false);
    st.partial_width.assign(nsig, 0);
    st.partial_touched.assign(nsig, false);
    st.partial_whole.assign(nsig, false);
    st.partial_driven.resize(nsig);

    // A partial-undriven mask is only meaningful for a 4-state net of packed
    // elements: a 2-state signal has no z plane, a variable powers on x not z,
    // and an aggregate (an unpacked struct, or an array over a container) takes
    // the recursive storage mirror with its own power-on walk. A fixed unpacked
    // array of packed elements is flat storage, and its mask spans every leaf:
    // bit `leaf ordinal * element width + bit` (see DriveRange).
    for (uint32_t i = 0; i < nsig; ++i) {
        const SignalInfo& s = m.signals()[i];
        if (!s.is_net || s.force_agg || types::needs_agg_storage(m.pool, s.type)) {
            continue;
        }
        const Layout lay = m.pool.layout(types::leaf_type(m.pool, s.type));
        if (lay.domain != Domain::Four || lay.width == 0) {
            continue;
        }
        st.partial_candidate[i] = true;
        st.partial_width[i]     = lay.width * types::array_leaf_count(m.pool, s.type);
    }

    std::vector<CombFuse> body_verdict(nproc, CombFuse::Eligible);
    for (size_t k = 0; k < nproc; ++k) {
        st.body_verdict = CombFuse::Eligible;
        st.saw_defer    = false;
        st.walk(m.processes()[k].ir, facts.processes[k].body, /*for_process=*/true);
        body_verdict[k]                      = st.body_verdict;
        facts.processes[k].deferred_severity = st.saw_defer;
    }
    for (size_t f = 0; f < nfn; ++f) {
        st.walk(m.function(static_cast<FunctionId>(f)).ir,
                facts.functions[f],
                /*for_process=*/false);
    }

    facts.undriven = st.driven;
    facts.undriven.flip();
    facts.ptr_arg = std::move(st.ptr_arg);
    facts.ref_arg = std::move(st.ref_arg);
    facts.uses = st.uses;
    facts.vif_nba  = collect_vif_nba(m);
    facts.vif_wait = collect_vif_waits(m);

    // Flatten the per-signal partial masks. A signal gets a mask only when it is a
    // candidate that was touched, has some driven bits, was never written whole,
    // and has at least one bit left undriven; everything else gets an empty range.
    facts.undriven_off.assign(nsig + 1, 0);
    for (uint32_t i = 0; i < nsig; ++i) {
        facts.undriven_off[i] = static_cast<uint32_t>(facts.undriven_bits.size());
        if (!st.partial_candidate[i] || !st.partial_touched[i] || st.partial_whole[i] || st.partial_driven[i].empty()) {
            continue;
        }
        const uint32_t        w     = st.partial_width[i];
        const uint32_t        words = (w + 63) / 64;
        std::vector<uint64_t> un(words, 0);
        bool                  any = false;
        for (uint32_t bit = 0; bit < w; ++bit) {
            if ((st.partial_driven[i][bit / 64] & (1ull << (bit % 64))) == 0) {
                un[bit / 64] |= 1ull << (bit % 64);
                any = true;
            }
        }
        if (any) {
            facts.undriven_bits.insert(facts.undriven_bits.end(), un.begin(), un.end());
        }
    }
    facts.undriven_off[nsig] = static_cast<uint32_t>(facts.undriven_bits.size());

    // ---- Per-process shape and fusion verdicts. ----
    for (size_t k = 0; k < nproc; ++k) {
        const Process& p                 = m.processes()[k];
        facts.processes[k].simple_always = is_simple_always(p);
        facts.processes[k].arms_wake     = body_arms_wake(p.ir);
        facts.processes[k].comb_fuse     = comb_fuse_verdict(p, facts.processes[k], body_verdict[k]);
    }

    // ---- Report generations: who needs the calling thread's counter. ----
    // A unique/priority report is tagged with the generation of the thread that
    // executes it, and a resume from an event control inside a task is a flush point
    // of the thread that called it (LRM 16.4.2), so a body needs the generation when
    // it can reach a report, or is a task that waits in a design that has one.
    {
        const bool           design = facts.uses.observed || facts.uses.defer;
        std::vector<uint8_t> reach(nfn, 0); // bit 0: reaches a report, bit 1: reaches a wait
        std::vector<std::vector<uint32_t>> callers(nfn);
        std::vector<uint32_t>              virt_callers;
        for (uint32_t f = 0; f < nfn; ++f) {
            const BodyFacts& bf = facts.functions[f];
            reach[f]            = (bf.case_viol ? 1 : 0) | (bf.waits ? 2 : 0);
            for (const FunctionId c : bf.calls) {
                callers[static_cast<uint32_t>(c)].push_back(f);
            }
            if (bf.virt_call) {
                virt_callers.push_back(f);
            }
        }
        const auto propagate = [&] {
            std::vector<uint32_t> work;
            for (uint32_t f = 0; f < nfn; ++f) {
                if (reach[f] != 0) {
                    work.push_back(f);
                }
            }
            for (size_t next = 0; next < work.size(); ++next) {
                const uint32_t f = work[next];
                for (const uint32_t caller : callers[f]) {
                    if ((reach[caller] | reach[f]) != reach[caller]) {
                        reach[caller] |= reach[f];
                        work.push_back(caller);
                    }
                }
            }
        };
        propagate();
        // A virtual call can run any override, so it reaches whatever any virtual
        // method reaches.
        uint8_t virt = 0;
        for (const ClassDesc& cd : m.class_descs()) {
            for (const FunctionId s : cd.slots) {
                virt |= reach[static_cast<uint32_t>(s)];
            }
            for (const FunctionId s : cd.iface_slots) {
                virt |= reach[static_cast<uint32_t>(s)];
            }
        }
        if (virt != 0) {
            for (const uint32_t f : virt_callers) {
                reach[f] |= virt;
            }
            propagate();
        }
        facts.fn_gen.assign(nfn, 0);
        for (uint32_t f = 0; f < nfn; ++f) {
            const bool task = m.function(static_cast<FunctionId>(f)).is_task;
            facts.fn_gen[f] = ((reach[f] & 1) != 0 || (design && task && (reach[f] & 2) != 0)) ? 1 : 0;
        }
        facts.fn_report.assign(nfn, 0);
        for (uint32_t f = 0; f < nfn; ++f) {
            facts.fn_report[f] = (reach[f] & 1) != 0 ? 1 : 0;
        }
        const bool virt_gen = (virt & 1) != 0 || (design && (virt & 2) != 0);
        for (size_t k = 0; k < nproc; ++k) {
            const BodyFacts& bf = facts.processes[k].body;
            bool             g  = facts.processes[k].deferred_severity || bf.case_viol ||
                       (bf.virt_call && virt_gen);
            for (const FunctionId c : bf.calls) {
                g = g || facts.fn_gen[static_cast<uint32_t>(c)] != 0;
            }
            facts.processes[k].gen_counter = g;
        }
    }

    // ---- Instances of one unit. ----
    facts.unit_twins = unit_twins(m);

    // ---- Virtual interface reach. ----
    facts.vif_reachable = vif_reachable(m);

    // ---- Value lattices, iterated to fixpoint. ----
    ValueSweep vs{ .m = m };
    vs.sig_z.assign(nsig, 0);
    vs.sig_x.assign(nsig, 0);
    vs.vif_sets = vif_member_sets(m);
    std::vector<std::vector<ValueType>> proc_types(nproc);
    for (size_t k = 0; k < nproc; ++k) {
        proc_types[k] = value_types(m, m.processes()[k].ir);
    }
    std::vector<std::vector<ValueType>> fn_types(nfn);
    vs.fns.resize(nfn);
    for (size_t f = 0; f < nfn; ++f) {
        const Function& fn = m.function(static_cast<FunctionId>(f));
        fn_types[f]        = value_types(m, fn.ir);
        vs.fns[f].func     = &fn;
        vs.fns[f].param_z.assign(fn.param_types.size(), 0);
        vs.fns[f].param_x.assign(fn.param_types.size(), 0);
        vs.fns[f].local_z.assign(fn.local_types.size(), 0);
        vs.fns[f].local_x.assign(fn.local_types.size(), 0);
        // Power-on x of a frame local: the backend sets every frame slot to its
        // type default on entry (init_frame; x for a 4-state leaf, LRM 6.8 Table
        // 6-7), which no IR instruction shows the sweep. An input or inout formal
        // is overwritten by its copy-in before the body runs. An output formal is
        // copied out at every exit -- an early return, a disable -- so its default
        // is observable unless every path writes it, which this does not try to
        // prove. Any other local (the return variable, a declaration, a temp) is
        // clean only when written_first shows its first use is a whole store.
        const std::vector<bool> written = locals_written_first(fn.ir, fn.local_types.size());
        for (size_t k = 0; k < fn.local_types.size(); ++k) {
            const bool formal    = k < fn.param_types.size();
            const bool copied_in = formal && (fn.arg_dirs.empty() || fn.arg_dirs[k] == ArgDir::In ||
                                              fn.arg_dirs[k] == ArgDir::Inout || fn.arg_dirs[k] == ArgDir::Ref);
            const bool out       = formal && !copied_in;
            if (!copied_in && (out || !written[k]) && types::has_four_state_leaf(m.pool, fn.local_types[k])) {
                vs.fns[f].local_x[k] = 1;
            }
        }
        if (fn.is_dpi) {
            // Seed 6: a DPI import's C body is opaque (its fake IR body returns a
            // constant), so it cannot be analyzed. Conservatively assume it can
            // produce x/z on any 4-state return / output / inout -- otherwise
            // elision drops the plane of a DPI logic result.
            if (fn.return_type != m.pool.void_type && types::has_four_state_leaf(m.pool, fn.return_type)) {
                vs.fns[f].result_z = 1;
                vs.fns[f].result_x = 1;
            }
            for (size_t k = 0; k < fn.param_types.size(); ++k) {
                if (types::has_four_state_leaf(m.pool, fn.param_types[k])) {
                    vs.fns[f].local_z[k] = 1;
                    vs.fns[f].local_x[k] = 1;
                }
            }
        }
    }

    // Seed 8: native C calls an exported subroutine with any aval / bval pair, so a
    // 4-state input or inout formal may arrive carrying x and z. An output formal is
    // written by the body, which the sweep already follows.
    for (const DpiExport& ex : m.dpi_exports) {
        ValueSweep::FnState& fs = vs.fns[static_cast<uint32_t>(ex.func)];
        assert(ex.arg_dirs.size() == fs.func->param_types.size());
        for (size_t k = 0; k < ex.arg_dirs.size(); ++k) {
            if (ex.arg_dirs[k] != ArgDir::Out && types::has_four_state_leaf(m.pool, fs.func->param_types[k])) {
                fs.param_z[k] = 1;
                fs.param_x[k] = 1;
            }
        }
    }

    // Seed 9: a virtual call runs whichever override its dispatch picks (LRM 8.20,
    // 8.26), so the sweep cannot follow its actuals into one body: every function a
    // vtable or an interface-class table names may be entered with x and z in any
    // 4-state input, inout or ref formal.
    std::vector<bool> dispatch_target(nfn, false);
    for (const ClassDesc& cd : m.class_descs()) {
        for (const FunctionId f : cd.slots) {
            dispatch_target[static_cast<uint32_t>(f)] = true;
        }
        for (const FunctionId f : cd.iface_slots) {
            if (f != m.iface_unreachable) {
                dispatch_target[static_cast<uint32_t>(f)] = true;
            }
        }
    }
    for (uint32_t f = 0; f < nfn; ++f) {
        if (!dispatch_target[f]) {
            continue;
        }
        ValueSweep::FnState& fs = vs.fns[f];
        for (size_t k = 0; k < fs.func->param_types.size(); ++k) {
            const bool out = !fs.func->arg_dirs.empty() && fs.func->arg_dirs[k] == ArgDir::Out;
            if (!out && types::has_four_state_leaf(m.pool, fs.func->param_types[k])) {
                fs.param_z[k] = 1;
                fs.param_x[k] = 1;
            }
        }
    }

    // The bodies that run before time 0: the PreInit processes and every function
    // they can reach (a virtual call reaches every dispatch target). Their signal
    // reads may see power-on x (ValueSweep::preinit).
    std::vector<bool> preinit_fn(nfn, false);
    {
        std::vector<uint32_t> work;
        bool                  virt = false;
        const auto            reach = [&](const BodyFacts& bf) {
            virt = virt || bf.virt_call;
            for (const FunctionId c : bf.calls) {
                if (!preinit_fn[static_cast<uint32_t>(c)]) {
                    preinit_fn[static_cast<uint32_t>(c)] = true;
                    work.push_back(static_cast<uint32_t>(c));
                }
            }
        };
        for (size_t k = 0; k < nproc; ++k) {
            if (m.processes()[k].activation == Activation::PreInit) {
                reach(facts.processes[k].body);
            }
        }
        for (;;) {
            while (!work.empty()) {
                const uint32_t f = work.back();
                work.pop_back();
                reach(facts.functions[f]);
            }
            if (!virt) {
                break;
            }
            virt = false;
            for (uint32_t f = 0; f < nfn; ++f) {
                if (dispatch_target[f] && !preinit_fn[f]) {
                    preinit_fn[f] = true;
                    work.push_back(f);
                }
            }
            if (work.empty()) {
                break;
            }
        }
    }
    const auto sweep_all = [&]() {
        for (size_t k = 0; k < nproc; ++k) {
            vs.preinit = m.processes()[k].activation == Activation::PreInit;
            vs.sweep(m.processes()[k].ir, proc_types[k], nullptr);
            if (options.value_bits && vs.final_pass) {
                facts.process_values[k] = { { vs.val_x.begin(), vs.val_x.end() },
                                            { vs.val_z.begin(), vs.val_z.end() } };
            }
        }
        for (size_t f = 0; f < nfn; ++f) {
            vs.preinit = preinit_fn[f];
            vs.sweep(m.function(static_cast<FunctionId>(f)).ir, fn_types[f], &vs.fns[f]);
            if (options.value_bits && vs.final_pass) {
                facts.function_values[f] = { { vs.val_x.begin(), vs.val_x.end() },
                                             { vs.val_z.begin(), vs.val_z.end() } };
            }
        }
    };

    // Seed 1: a net holds its default value z (LRM 6.6) wherever nothing drives
    // it, and the backend initializes exactly those bits to z: every bit of an
    // undriven 4-state net, and the undriven bits of a partially driven one
    // (the mask computed above). A reader of either must keep its z word.
    for (uint32_t i = 0; i < nsig; ++i) {
        if (!m.signals()[i].is_net || m.pool.layout(m.signals()[i].type).domain != Domain::Four) {
            continue;
        }
        if (facts.undriven[i] || !facts.undriven_mask(static_cast<Signal>(i)).empty()) {
            vs.sig_z[i] = 1;
        }
    }

    // Seed 7: a materialized constant table holds its image as the signal's
    // initializer, so no store ever shows the fixpoint what is in it.
    for (uint32_t i = 0; i < nsig; ++i) {
        const SignalInfo& s = m.signals()[i];
        if (s.const_data == Ref::Invalid) {
            continue;
        }
        std::span<const uint8_t> image = m.pool.bytes(s.const_data);
        ImageUnknown             bits;
        scan_image(m, s.type, image, bits);
        if (bits.z) {
            vs.sig_z[i] = 1;
        }
        if (bits.x) {
            vs.sig_x[i] = 1;
        }
    }

    // may-x seed: an uninitialized 4-state variable powers on to x (LRM 6.8). We
    // cannot prove initialization in general -- that needs the reset-before-read
    // temporal analysis
    // -- so approximate soundly: a 4-state signal is may-x unless a PreInit
    // process (declaration initializers, LRM 6.8) writes the WHOLE of it in its
    // top-level statement list. A partial write (one member's default, LRM 7.2.2)
    // leaves the rest at power-on x; whatever the whole write stores is swept like
    // any other store. Deliberately coarse; that doc predicts low coverage for v1.
    std::vector<bool> preinit_written(nsig, false);
    for (size_t k = 0; k < nproc; ++k) {
        const Process& proc = m.processes()[k];
        if (proc.activation != Activation::PreInit) {
            continue;
        }
        for (const Index s : proc.ir.root()) {
            if (const std::optional<Index> lhs = whole_store_target(proc.ir, s);
                lhs && proc.ir.tag(*lhs) == Inst::Tag::Signal) {
                preinit_written[static_cast<uint32_t>(proc.ir.payload(*lhs).signal)] = true;
            }
        }
    }
    for (uint32_t i = 0; i < nsig; ++i) {
        if (!preinit_written[i] && types::has_four_state_leaf(m.pool, m.signals()[i].type)) {
            vs.sig_x[i] = 1;
        }
    }

    do {
        vs.changed = false;
        // The backend copies formal k into frame Local k at entry (tasks have no
        // explicit copy in the IR; functions do, making this a harmless join).
        for (ValueSweep::FnState& fs : vs.fns) {
            for (size_t k = 0; k < fs.param_z.size(); ++k) {
                if (fs.param_z[k] != 0) {
                    vs.mark(fs.local_z[k]);
                }
                if (fs.param_x[k] != 0) {
                    vs.mark(fs.local_x[k]);
                }
            }
        }
        // A write through a handle, or by a body reached through one, names the
        // representative instance: what one instance of a member may hold, all may.
        for (const std::vector<Signal>& set : vs.vif_sets) {
            uint8_t x = 0, z = 0;
            for (const Signal s : set) {
                x |= vs.sig_x[static_cast<uint32_t>(s)];
                z |= vs.sig_z[static_cast<uint32_t>(s)];
            }
            for (const Signal s : set) {
                if (x != 0) {
                    vs.mark(vs.sig_x[static_cast<uint32_t>(s)]);
                }
                if (z != 0) {
                    vs.mark(vs.sig_z[static_cast<uint32_t>(s)]);
                }
            }
        }
        sweep_all();
    } while (vs.changed);

    facts.may_z = { vs.sig_z.begin(), vs.sig_z.end() };
    facts.may_x = { vs.sig_x.begin(), vs.sig_x.end() };

    // One more pass at the fixpoint changes no storage bit; it leaves each body's
    // per-instruction bits behind to keep.
    if (options.value_bits) {
        facts.process_values.resize(nproc);
        facts.function_values.resize(nfn);
        vs.final_pass = true;
        sweep_all();
        assert(!vs.changed && "the value sweep had not reached its fixpoint");
        join_twin_bodies(m, facts);
    }

    return facts;
}

} // namespace clotho::ir
