// The Inst of one IR and what its opcode lists say, included inside the IR's namespace with
// CLOTHO_OWN_OPCODES naming the rows only that IR has: ir/Ir.h does so for MIR, hir/Ir.h for
// HIR. Opcodes.def states the columns of a row.

// One instruction: an opcode and what it holds. The opcodes are the rows both IRs have
// (ir/Opcodes.def) followed by the IR's own, so a shared opcode has one number in both.
struct Inst {
    enum class Tag : uint8_t {
#define OPCODE(tag, ...) tag,
#include "ir/Opcodes.def"
#include CLOTHO_OWN_OPCODES
#undef OPCODE
    };

    using PayloadKind = ir::PayloadKind;
    using Payload     = ir::InstPayload;

    // Discriminant selecting the active payload member.
    Tag tag;
    // Per-tag operand data.
    Payload payload;
};

// Indexed by Inst::Tag.
inline constexpr ir::OpcodeInfo opcode_table[] = {
#define OPCODE(tag, name, payload, effects, result, ...) { name, ir::PayloadKind::payload, effects, result },
#include "ir/Opcodes.def"
#include CLOTHO_OWN_OPCODES
#undef OPCODE
};

// The row of `tag`: how the lookups of ir/Ir.h find the list of a tag's type.
constexpr const ir::OpcodeInfo& opcode_info(Inst::Tag tag) {
    return opcode_table[static_cast<size_t>(tag)];
}

// A thunk body has no frame to park.
static_assert(std::ranges::all_of(opcode_table, [](const ir::OpcodeInfo& op) {
    return op.effects.blocks_thunk || (!op.effects.suspends && !op.effects.arms_wake);
}));

// The payloads that hold the operands, and the type, a rule reads (ir/TypingImpl.h).
static_assert(std::ranges::all_of(opcode_table, [](const ir::OpcodeInfo& op) {
    using K = ir::PayloadKind;
    switch (op.result) {
        case ty::first:
            return op.payload == K::Unary || op.payload == K::Binary || op.payload == K::OpExtra ||
                   op.payload == K::OpImm;
        case ty::either4:
            return op.payload == K::Unary || op.payload == K::Binary;
        case ty::declared:
            return op.payload == K::Ref || op.payload == K::Arg || op.payload == K::Local || op.payload == K::OpType;
        default:
            return true;
    }
}));

// fn(std::type_identity<R>{}) for the record R that the payload of `tag` points at.
template<class Fn>
constexpr void with_record(Inst::Tag tag, Fn&& fn) {
    using namespace ir; // the records the rows name
    switch (tag) {
#define OPCODE(op, name, payload, effects, result, ...)                             \
    __VA_OPT__(case Inst::Tag::op : fn(std::type_identity<__VA_ARGS__>{}); return;)
#include "ir/Opcodes.def"
#include CLOTHO_OWN_OPCODES
#undef OPCODE
        default:
            return;
    }
}

// Every row names a record exactly when its payload points at one, and a record whose
// `fields` lists every member.
consteval void check_opcode_records() {
    using namespace ir;
#define OPCODE(tag, name, payload, effects, result, ...)                                                    \
    static_assert(has_record(PayloadKind::payload) == (false __VA_OPT__(|| true)),                          \
                  name ": a row names a record exactly when its payload points at one");                    \
    __VA_OPT__(static_assert(ExtraRecord<__VA_ARGS__>, name ": the record's `fields` lists every member");)
#include "ir/Opcodes.def"
#include CLOTHO_OWN_OPCODES
#undef OPCODE
}
