#include "Materialize.h"

#include "ir/CallGraph.h"

#include <algorithm>
#include <cctype>
#include <numeric>

#include <ankerl/unordered_dense.h>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <tuple>
#include <vector>

namespace clotho::legalize {

namespace {

// A flattened design's signals carry full hierarchical paths, and the render is a
// single module, so the path has to become one identifier.
//
// Stripping to the leaf does not work: hazard3's 1805 signals collapse to 777
// leaves. Mangling the whole path is not quite enough either -- 12 names collide
// outright, all of them loop variables duplicated by unrolling (`...alu.i` six
// times) -- so a colliding name takes its signal index as a suffix.
std::string mangle(std::string_view name) {
    std::string out;
    out.reserve(name.size());
    for (const char c : name) {
        out += (c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) ? c : '_';
    }
    if (!out.empty() && out[0] >= '0' && out[0] <= '9') {
        out.insert(out.begin(), '_');
    }

    return out;
}

std::vector<std::string> unique_names(const std::vector<std::string>& raw) {
    ankerl::unordered_dense::set<std::string> taken;
    std::vector<std::string>                  out;
    out.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        std::string n = mangle(raw[i]);
        if (!taken.insert(n).second) {
            n += "__" + std::to_string(i);
            taken.insert(n);
        }
        out.push_back(std::move(n));
    }

    return out;
}

// SystemVerilog operator precedence, higher binds tighter. Parentheses are emitted
// only where the tree needs them, which matters for more than looks: the previous
// fully-parenthesised output was 3.46 MB for hazard3, and most of it was brackets to
// produce, store and re-parse.
enum : int {
    kLowest  = 0,
    kTernary = 2,
    kLor     = 3,
    kLand    = 4,
    kBor     = 5,
    kBxor    = 6,
    kBand    = 7,
    kEq      = 8,
    kRel     = 9,
    kShift   = 10,
    kAddSub  = 11,
    kMulDiv  = 12,
    kUnary   = 14,
    kPrimary = 15,
};

void put_uint(std::string& out, uint64_t v) {
    char   tmp[24];
    size_t n = 0;
    do {
        tmp[n++] = static_cast<char>('0' + (v % 10));
        v /= 10;
    } while (v != 0);
    while (n != 0) {
        out += tmp[--n];
    }
}

void put_hex(std::string& out, uint64_t v) {
    static constexpr char kDigits[] = "0123456789abcdef";
    char                  tmp[16];
    size_t                n = 0;
    do {
        tmp[n++] = kDigits[v & 0xFu];
        v >>= 4;
    } while (v != 0);
    while (n != 0) {
        out += tmp[--n];
    }
}

std::string leaf_of(std::string_view name) {
    const size_t dot = name.rfind('.');

    return std::string(dot == std::string_view::npos ? name : name.substr(dot + 1));
}

// The names the source gives signals. Storage the compiler adds is declared in no
// scope, and takes the name of the declaration it was made for, if there is one.
class SourceNames {
public:
    explicit SourceNames(const ir::Module& m)
      : module_(m) {}

    std::string of(ir::Signal s) {
        if (declared_.empty()) {
            collect();
        }
        const ir::SignalInfo& info = module_.signal(s);
        if (declared_[static_cast<uint32_t>(s)]) {
            return leaf_of(info.name);
        }
        const auto it = at_.find(static_cast<uint64_t>(info.loc));
        return info.loc == ir::SourceLoc{ 0 } || it == at_.end() ? std::string()
                                                                 : leaf_of(module_.signal(it->second).name);
    }

private:
    void collect() {
        declared_.assign(module_.signals().size(), false);
        std::vector<const ir::InstanceScope*> work;
        for (const ir::InstanceScope& t : module_.tops()) {
            work.push_back(&t);
        }
        while (!work.empty()) {
            const ir::InstanceScope& sc = *work.back();
            work.pop_back();
            for (const ir::Signal g : sc.signals) {
                declared_[static_cast<uint32_t>(g)] = true;
                at_.try_emplace(static_cast<uint64_t>(module_.signal(g).loc), g);
            }
            for (const ir::InstanceScope& ch : sc.children) {
                work.push_back(&ch);
            }
        }
    }

    const ir::Module&                                  module_;
    std::vector<bool>                                  declared_;
    ankerl::unordered_dense::map<uint64_t, ir::Signal> at_;
};

// Emits expressions straight into one buffer.
//
// Nothing here returns a string. The previous version handed back a
// `std::optional<std::string>` per node and formatted every constant through an
// `ostringstream`, which made the printer allocation-bound at 128 MB/s. Failure is
// a flag plus a buffer rollback instead of an optional threaded through forty call
// sites: the caller records the length, emits, and truncates if `ok()` went false.
class Renderer {
public:
    Renderer(const ir::Module&               module,
             const std::vector<std::string>& sig_names,
             const std::vector<std::string>& fn_names,
             Target                          target,
             std::vector<Omission>*          omissions)
      : module_(module)
      , sig_(sig_names)
      , fn_(fn_names)
      , names_(module)
      , target_(target)
      , omissions_(omissions) {}

    [[nodiscard]] Target target() const {
        return target_;
    }
    // The emitted names, by ir::Signal.
    [[nodiscard]] const std::vector<std::string>& signal_names() const {
        return sig_;
    }
    [[nodiscard]] const ir::InternPool& pool() const {
        return module_.pool;
    }
    [[nodiscard]] const ir::Module& module() const {
        return module_;
    }

    // Emit `i` at precedence context `prec`; parenthesise only if it binds looser.
    void emit(std::string& out, const ir::Ir& ir, ir::Index i, int prec = kLowest) {
        const ir::Inst::Payload& p = ir.payload(i);
        switch (ir.tag(i)) {
            case ir::Inst::Tag::Constant:
                constant(out, ir, i);
                return;
            case ir::Inst::Tag::Signal:
                // A constant table's contents have no written form, and storage
                // no instance declares has no name.
                if (module_.signal(p.signal).const_data != ir::Ref::Invalid ||
                    sig_[static_cast<uint32_t>(p.signal)].empty()) {
                    decline(ir, i);
                    return;
                }
                out += sig_[static_cast<uint32_t>(p.signal)];
                return;
            case ir::Inst::Tag::Load:
            case ir::Inst::Tag::ZExt:
            case ir::Inst::Tag::SExt:
            case ir::Inst::Tag::Trunc:
            case ir::Inst::Tag::ToFour:
            case ir::Inst::Tag::ToTwo:
                // A load names its storage and a resize is a width cast; neither is
                // visible in source, and re-lowering reinserts both.
                emit(out, ir, p.unary, prec);
                return;

            // A function frame slot. Formals are locals 0..N-1, so one naming rule
            // covers arguments, the return variable and temporaries.
            case ir::Inst::Tag::Local:
                out += 'l';
                put_uint(out, p.local.index);
                return;
            case ir::Inst::Tag::Arg:
                out += 'l';
                put_uint(out, p.arg.position);
                return;

            // A call is an operator, so it renders as one. The arguments are the
            // CALLER's expressions -- nothing crosses into the callee here, which
            // is why this needs no cross-Ir operand identity.
            case ir::Inst::Tag::Call: {
                const auto info = ir.extra_data<ir::CallInfo>(p.extra);
                out += fn_[static_cast<uint32_t>(info.func)];
                out += '(';
                bool first = true;
                for (const ir::Index a : ir.region(info.args)) {
                    if (!first) {
                        out += ", ";
                    }
                    first = false;
                    emit(out, ir, a, kLowest);
                }
                out += ')';
                return;
            }

            case ir::Inst::Tag::Bnot:
                return unary(out, "~", ir, p.unary, prec);
            case ir::Inst::Tag::Lnot:
                return unary(out, "!", ir, p.unary, prec);
            case ir::Inst::Tag::RedAnd:
                return unary(out, "&", ir, p.unary, prec);
            case ir::Inst::Tag::RedOr:
                return unary(out, "|", ir, p.unary, prec);
            case ir::Inst::Tag::RedXor:
                return unary(out, "^", ir, p.unary, prec);

            case ir::Inst::Tag::Mul:
                return binary(out, " * ", kMulDiv, ir, p, prec);
            case ir::Inst::Tag::UDiv:
            case ir::Inst::Tag::SDiv:
                return binary(out, " / ", kMulDiv, ir, p, prec);
            case ir::Inst::Tag::UMod:
            case ir::Inst::Tag::SMod:
                return binary(out, " % ", kMulDiv, ir, p, prec);
            case ir::Inst::Tag::Add:
                return binary(out, " + ", kAddSub, ir, p, prec);
            case ir::Inst::Tag::Sub:
                return binary(out, " - ", kAddSub, ir, p, prec);
            case ir::Inst::Tag::Sll:
                return binary(out, " << ", kShift, ir, p, prec);
            case ir::Inst::Tag::Srl:
                return binary(out, " >> ", kShift, ir, p, prec);
            case ir::Inst::Tag::Sra:
                return binary(out, " >>> ", kShift, ir, p, prec);
            case ir::Inst::Tag::ULt:
            case ir::Inst::Tag::SLt:
                return binary(out, " < ", kRel, ir, p, prec);
            case ir::Inst::Tag::ULe:
            case ir::Inst::Tag::SLe:
                return binary(out, " <= ", kRel, ir, p, prec);
            case ir::Inst::Tag::UGt:
            case ir::Inst::Tag::SGt:
                return binary(out, " > ", kRel, ir, p, prec);
            case ir::Inst::Tag::UGe:
            case ir::Inst::Tag::SGe:
                return binary(out, " >= ", kRel, ir, p, prec);
            case ir::Inst::Tag::Eq:
                return binary(out, " == ", kEq, ir, p, prec);
            case ir::Inst::Tag::Ne:
                return binary(out, " != ", kEq, ir, p, prec);
            case ir::Inst::Tag::CaseEq:
                return binary(out, " === ", kEq, ir, p, prec);
            // Wildcard equality. `casez` lowers to a chain of these, and without
            // them every casez-driven signal loses its arms and re-reads as a latch.
            case ir::Inst::Tag::CasezEq:
            case ir::Inst::Tag::CasexEq:
            case ir::Inst::Tag::WildEq:
                if (target_ == Target::V2005) {
                    return wild_2005(out, ir, i, prec);
                }
                return binary(out, " ==? ", kEq, ir, p, prec);
            case ir::Inst::Tag::Band:
                return binary(out, " & ", kBand, ir, p, prec);
            case ir::Inst::Tag::Bxor:
                return binary(out, " ^ ", kBxor, ir, p, prec);
            case ir::Inst::Tag::Bxnor:
                return binary(out, " ~^ ", kBxor, ir, p, prec);
            case ir::Inst::Tag::Bor:
                return binary(out, " | ", kBor, ir, p, prec);
            case ir::Inst::Tag::Land:
                return binary(out, " && ", kLand, ir, p, prec);
            case ir::Inst::Tag::Lor:
                return binary(out, " || ", kLor, ir, p, prec);

            case ir::Inst::Tag::BitSelect:
                emit(out, ir, p.binary.l, kPrimary);
                out += '[';
                emit(out, ir, p.binary.r, kLowest);
                out += ']';
                return;
            case ir::Inst::Tag::PartSelect: {
                const auto ps = ir.extra_data<ir::PartSelect>(p.op_extra.extra);
                emit(out, ir, p.op_extra.op, kPrimary);
                out += '[';
                put_uint(out, ps.msb);
                out += ':';
                put_uint(out, ps.lsb);
                out += ']';
                return;
            }
            case ir::Inst::Tag::DynPartSelect: {
                const auto dp = ir.extra_data<ir::DynPartSelect>(p.op_extra.extra);
                emit(out, ir, p.op_extra.op, kPrimary);
                out += '[';
                emit(out, ir, dp.offset, kLowest);
                out += " +: ";
                put_uint(out, dp.width);
                out += ']';
                return;
            }
            case ir::Inst::Tag::ElemSelect: {
                const auto es = ir.extra_data<ir::ElemSelect>(p.op_extra.extra);
                emit(out, ir, p.op_extra.op, kPrimary);
                out += '[';
                emit(out, ir, es.index, kLowest);
                out += ']';
                return;
            }

            // `a ? b : c` and the short-circuit operators share a shape: the branch
            // values of a lazy select live in regions, but the VALUES are ordinary
            // expressions.
            case ir::Inst::Tag::Select: {
                const auto sel = ir.extra_data<ir::Select>(p.op_extra.extra);
                return ternary(out, ir, p.op_extra.op, sel.a, sel.b, prec);
            }
            case ir::Inst::Tag::SelectLazy: {
                const auto sel = ir.extra_data<ir::SelectLazy>(p.op_extra.extra);
                return ternary(out, ir, p.op_extra.op, sel.then_val, sel.else_val, prec);
            }

            case ir::Inst::Tag::Concat: {
                out += '{';
                bool first = true;
                ir.for_each_operand(i, [&](ir::Index op) {
                    if (!first) {
                        out += ", ";
                    }
                    first = false;
                    emit(out, ir, op, kLowest);
                });
                out += '}';
                return;
            }
            case ir::Inst::Tag::Repl:
                out += '{';
                put_uint(out, p.repl.count);
                out += '{';
                emit(out, ir, p.repl.value, kLowest);
                out += "}}";
                return;

            default:
                decline(ir, i);
                return;
        }
    }

    [[nodiscard]] bool ok() const {
        return ok_;
    }
    void emit_task_name(std::string& out, ir::FunctionId f) {
        out += fn_[static_cast<uint32_t>(f)];
    }
    // `i` has no written form.
    void decline(const ir::Ir& ir, ir::Index i) {
        decline(ir.loc(i));
    }
    void decline(ir::SourceLoc at) {
        if (ok_) {
            blocker_ = at;
        }
        ok_ = false;
    }

    // Run `body`, which appends to `os`. If it declines anything, `os` is put back
    // as it was.
    template<class Body>
    bool try_write(std::string& os, Body body) {
        const size_t mark = os.size();
        ok_               = true;
        blocker_          = ir::SourceLoc{ 0 };
        body();
        if (!ok_) {
            os.resize(mark);
        }
        return ok_;
    }

    // try_write, and on failure record as left out what `left_out` returns, at the
    // declined construct or at `fallback`. `left_out` also appends to `os` what
    // stands in its place.
    template<class Body, class LeftOut>
    bool attempt(std::string& os, ir::SourceSpan fallback, LeftOut left_out, Body body) {
        if (try_write(os, body)) {
            return true;
        }
        Omission what = left_out();
        what.span     = { blocker_, ir::SourceLoc{ 0 } };
        record(std::move(what), fallback);
        return false;
    }

    // Everything the writer leaves out goes through here.
    void record(Omission what, ir::SourceSpan fallback) {
        if (omissions_ == nullptr) {
            return;
        }
        if (what.span.start == ir::SourceLoc{ 0 }) {
            what.span = fallback;
        }
        if (seen_.emplace(static_cast<uint64_t>(what.span.start), what.kind, what.symbol).second) {
            omissions_->push_back(std::move(what));
        }
    }

    [[nodiscard]] std::string source_name(ir::Signal s) {
        return names_.of(s);
    }

private:
    void unary(std::string& out, const char* op, const ir::Ir& ir, ir::Index a, int prec) {
        const bool paren = kUnary < prec;
        if (paren) {
            out += '(';
        }
        out += op;
        // One level TIGHTER than the operator itself: SystemVerilog's grammar takes
        // a primary after a unary operator, so `|!x` does not parse and a nested
        // unary must bracket. Rare enough that the extra pair costs nothing.
        emit(out, ir, a, kUnary + 1);
        if (paren) {
            out += ')';
        }
    }

    void binary(std::string& out, const char* op, int mine, const ir::Ir& ir, const ir::Inst::Payload& p, int prec) {
        const bool paren = mine < prec;
        if (paren) {
            out += '(';
        }
        emit(out, ir, p.binary.l, mine);
        out += op;
        // Right operand one tighter: these are all left-associative, so `a - b - c`
        // keeps its shape and `a - (b - c)` keeps its brackets.
        emit(out, ir, p.binary.r, mine + 1);
        if (paren) {
            out += ')';
        }
    }

    void ternary(std::string& out, const ir::Ir& ir, ir::Index c, ir::Index t, ir::Index e, int prec) {
        const bool paren = kTernary < prec;
        if (paren) {
            out += '(';
        }
        emit(out, ir, c, kTernary + 1);
        out += " ? ";
        emit(out, ir, t, kLowest);
        out += " : ";
        emit(out, ir, e, kTernary);
        if (paren) {
            out += ')';
        }
    }

    // Wildcard equality for Verilog-2005, which has no `==?`.
    //
    // A casez pattern is a constant whose z bits ARE the mask, so `a ==? pat` is
    // exactly `(a & known) === (pat & known)`. Both literals are emitted directly.
    // A non-constant right side has no mask to extract and is declined rather than
    // approximated.
    void wild_2005(std::string& out, const ir::Ir& ir, ir::Index i, int prec) {
        const ir::Inst::Payload& p   = ir.payload(i);
        ir::Index                rhs = p.binary.r;
        while (ir::is_conversion(ir.tag(rhs))) {
            rhs = ir.payload(rhs).unary;
        }
        if (ir.tag(rhs) != ir::Inst::Tag::Constant) {
            decline(ir, i);
            return;
        }
        const auto&    v      = std::get<ir::Value>(ir.pool().get(ir.payload(rhs).ref));
        const auto     all    = ir.pool().bytes(ir.payload(rhs).ref);
        const auto     layout = ir.pool().layout(v.type);
        const auto     planes = static_cast<size_t>(layout.domain);
        const size_t   plane  = planes != 0 ? all.size() / planes : all.size();
        const uint32_t w      = layout.width;
        if (w == 0 || w > 64 || plane == 0) {
            decline(ir, i);
            return;
        }
        uint64_t value = 0;
        uint64_t known = 0;
        for (uint32_t k = 0; k < w; ++k) {
            const uint64_t bit = uint64_t{ 1 } << k;
            const bool     xz  = planes > 1 && ((all[plane + k / 8] >> (k % 8)) & 1u) != 0;
            if (!xz) {
                known |= bit;
                if (((all[k / 8] >> (k % 8)) & 1u) != 0) {
                    value |= bit;
                }
            }
        }

        const bool paren = kEq < prec;
        if (paren) {
            out += '(';
        }
        out += '(';
        emit(out, ir, p.binary.l, kBand);
        out += " & ";
        put_uint(out, w);
        out += "'h";
        put_hex(out, known);
        out += ") === ";
        put_uint(out, w);
        out += "'h";
        put_hex(out, value & known);
        if (paren) {
            out += ')';
        }
    }

    // A sized literal.
    //
    // Four-state constants render in BINARY with per-bit x / z, not as `'x`. A casez
    // pattern is a constant whose z bits are the wildcards; collapsing it throws the
    // pattern away and the arm stops matching anything. Planes are [value |
    // unknown]; an unknown bit is x when its value bit is 1, z when 0.
    void constant(std::string& out, const ir::Ir& ir, ir::Index i) {
        const ir::Ref  value  = ir.payload(i).ref;
        const auto&    v      = std::get<ir::Value>(ir.pool().get(value));
        const auto     all    = ir.pool().bytes(value);
        const auto     layout = ir.pool().layout(v.type);
        const auto     planes = static_cast<size_t>(layout.domain);
        const size_t   plane  = planes != 0 ? all.size() / planes : all.size();
        const uint32_t w      = layout.width;
        if (w == 0 || plane == 0) {
            decline(ir, i);
            return;
        }

        bool unknown = false;
        for (size_t k = plane; k < all.size(); ++k) {
            unknown = unknown || all[k] != 0;
        }

        const auto bit = [&](uint32_t idx, size_t base) { return (all[base + idx / 8] >> (idx % 8)) & 1u; };
        put_uint(out, w);
        if (unknown) {
            out += "'b";
            for (uint32_t k = w; k-- > 0;) {
                const unsigned xz = bit(k, plane);
                const unsigned vb = bit(k, 0);
                out += xz == 0 ? (vb != 0 ? '1' : '0') : (vb != 0 ? 'x' : 'z');
            }
            return;
        }

        out += "'h";
        bool any = false;
        for (size_t k = plane; k-- > 0;) {
            const unsigned b = all[k];
            if (!any && b == 0 && k != 0) {
                continue; // trim leading zero bytes
            }
            if (any) {
                static constexpr char kDigits[] = "0123456789abcdef";
                out += kDigits[(b >> 4) & 0xFu];
                out += kDigits[b & 0xFu];
            } else {
                put_hex(out, b);
            }
            any = true;
        }
        if (!any) {
            out += '0';
        }
    }

    const ir::Module&               module_;
    const std::vector<std::string>& sig_;
    const std::vector<std::string>& fn_;
    SourceNames                     names_;
    Target                          target_    = Target::SV2017;
    std::vector<Omission>*          omissions_ = nullptr;
    ir::SourceLoc                   blocker_{ 0 };
    bool                            ok_ = true;

    std::set<std::tuple<uint64_t, Omission::Kind, std::string>> seen_;
};

void indent(std::string& os, int depth) {
    for (int k = 0; k < depth; ++k) {
        os += "  ";
    }
}

// What the legalized writer says where the `else` of an `if` leaves a signal holding that the
// other arm assigns.
enum class Hold : uint8_t {
    // Nothing: the signal is assigned on every path, or the block neither clocked nor level
    // sensitive.
    None,
    // `s = s;`, a clock enable.
    Assign,
    // `s <= s;`, a clock enable.
    NbAssign,
    // `// s holds`
    Comment,
    // `// s holds: latch`. In a level sensitive block `s = s` would be a combinational loop.
    Latch,
};

// How the signal of `e` holds in a clocked or level-sensitive process. `shared` says that another
// process writes it too. An assignment of a signal to itself is written only where it changes
// nothing: a nonblocking one commits later, so it would undo a write to the signal made meanwhile.
Hold hold_of(const ir::Module& m, const SignalStores& e, bool shared) {
    if (!e.has_hold) {
        return Hold::None;
    }
    if (e.kind == StorageKind::Latch) {
        return Hold::Latch;
    }
    // Not every tool assigns a whole array.
    if ((e.kind != StorageKind::Flop && e.kind != StorageKind::AsyncLoad) ||
        std::get<ir::Type>(m.pool.get(m.signal(e.signal).type)).kind == ir::Type::Kind::UnpackedArray) {
        return Hold::Comment;
    }
    if (std::ranges::none_of(e.stores, &GuardedStore::nonblocking)) {
        return Hold::Assign;
    }

    return !shared && std::ranges::all_of(e.stores, &GuardedStore::nonblocking) ? Hold::NbAssign : Hold::Comment;
}

// The implicit arms the legalized writer writes out as it walks a process in program order.
struct FillIns {
    // By ir::Signal, for the process being written.
    std::vector<Hold> hold;
    // By ir::Signal: whether the path being written may have assigned it already, after which an
    // arm that does not assign it no longer holds its value.
    std::vector<bool> assigned;
    // The signals in the order `assigned` was set for them.
    std::vector<uint32_t> log;
    // By ir::Signal, for the design: whether more than one process writes it.
    std::vector<bool> shared;
    // How many loops enclose what is being written. An arm in a loop says nothing: an earlier
    // iteration may have assigned.
    uint32_t loops = 0;

    explicit FillIns(const std::vector<bool>& shared_signals)
      : hold(shared_signals.size(), Hold::None)
      , assigned(shared_signals.size(), false)
      , shared(shared_signals) {}

    void assign(uint32_t s) {
        if (!assigned[s]) {
            assigned[s] = true;
            log.push_back(s);
        }
    }
    // The next arm does not run after what was assigned since `mark`.
    void rewind(size_t mark) {
        for (size_t k = mark; k < log.size(); ++k) {
            assigned[log[k]] = false;
        }
    }
    // What follows the arms runs after any of them.
    void join(size_t mark) {
        for (size_t k = mark; k < log.size(); ++k) {
            assigned[log[k]] = true;
        }
    }
    // Append to the `else` arm, whose `then` arm logged [mark, mid), what it says of the signals
    // it leaves holding.
    void write(std::string& os, const std::vector<std::string>& names, size_t mark, size_t mid, int ind) {
        for (size_t k = mark; k < mid && loops == 0; ++k) {
            const uint32_t s = log[k];
            if (assigned[s] || hold[s] == Hold::None) {
                continue;
            }
            assigned[s]             = true; // once, however often it was logged
            const std::string& name = names[s];
            indent(os, ind);
            switch (hold[s]) {
                case Hold::Assign:
                    os += name + " = " + name + "; // hold\n";
                    break;
                case Hold::NbAssign:
                    os += name + " <= " + name + "; // hold\n";
                    break;
                case Hold::Latch:
                    os += "// " + name + " holds: latch\n";
                    break;
                default:
                    os += "// " + name + " holds\n";
                    break;
            }
        }
    }
    // Ready for the next process.
    void clear() {
        for (const uint32_t s : log) {
            assigned[s] = false;
        }
        log.clear();
        loops = 0;
    }
};

// Render a function body structurally.
//
// Unlike a process, a function needs no analysis to render: there is no guarded
// list to rebuild because the region tree IS the statement tree. Assignments land
// on frame slots, `ret` becomes `return`, and nothing here can touch a module
// signal -- FnLegality already refused any function that does.
// The arms of a switch, as a view over the flat extra run. Contiguous by
// construction (Builder::switch_ lays keys first, then the record run).
std::span<const ir::SwitchArm> arms_of(const ir::Ir& ir, const ir::SwitchInfo& info) {
    const std::span<const ir::Index> raw    = ir.region(info.arms);
    constexpr size_t                 stride = sizeof(ir::SwitchArm) / sizeof(uint32_t);
    const auto*                      base   = reinterpret_cast<const ir::SwitchArm*>(raw.data());

    return { base, raw.size() / stride };
}

// --- hierarchical emission -------------------------------------------------

// One connection on an instantiation: the child's port and whatever the parent
// wired to it.
struct PortConn {
    ir::Signal    port{};       // the child-scope signal that is the formal
    ir::Index     actual{};     // an expression in the parent, or the lvalue it drives
    const ir::Ir* ir = nullptr; // the copy process's IR, which `actual` indexes
};

// A process reduced to a single unguarded signal-to-signal copy, which is how the
// frontend represents a port connection: `u1.d = a` for an input, `mid = u1.q` for
// an output. Recognising these is what turns a flattened design back into a
// hierarchy -- there is no port map in the IR, only these.
struct Copy {
    bool       valid = false;
    ir::Index  lhs{}; // the store's lvalue expression
    ir::Index  rhs{}; // the store's value expression
    ir::Signal lhs_sig{};
    ir::Signal rhs_sig{};
    bool       rhs_is_signal = false;
};

Copy as_copy(const ir::Ir& ir) {
    Copy                      c;
    std::optional<Assignment> store;
    size_t                    stores = 0;
    for (uint32_t i = 0; i < ir.inst_count(); ++i) {
        const auto ix = static_cast<ir::Index>(i);
        const auto t  = ir.tag(ix);
        if (const std::optional<Assignment> as = as_assignment(ir, ix)) {
            ++stores;
            store = as;
        } else if (t == ir::Inst::Tag::Cond || t == ir::Inst::Tag::Switch || t == ir::Inst::Tag::Loop) {
            return c; // guarded: not a plain connection
        }
    }
    if (stores != 1) {
        return c;
    }
    const ir::LvalueRoot lv = ir::lvalue_root(ir, store->place);
    if (ir.tag(lv.root) != ir::Inst::Tag::Signal) {
        return c;
    }
    c.lhs     = store->place;
    c.rhs     = store->value;
    c.lhs_sig = ir.payload(lv.root).signal;

    ir::Index r = c.rhs;
    while (ir::is_conversion(ir.tag(r)) || ir.tag(r) == ir::Inst::Tag::Load) {
        r = ir.payload(r).unary;
    }
    if (ir.tag(r) == ir::Inst::Tag::Signal) {
        c.rhs_is_signal = true;
        c.rhs_sig       = ir.payload(r).signal;
    }
    c.valid = true;

    return c;
}

// A continuous assignment, a port connection or a net's driver: evaluated at time zero and at
// every change of what it reads, without being a procedure (LRM 10.3).
bool is_continuous(const ir::Process& p) {
    return p.activation == ir::Activation::Always && p.self_start && !p.starts_after_procedures;
}

// Whether `ir` only assigns: at least one blocking assignment, no control flow and no statement
// without a hardware meaning.
bool only_assigns(const ir::Ir& ir) {
    bool any = false;
    for (const ir::Index i : ir.root()) {
        if (const std::optional<Assignment> as = as_assignment(ir, i)) {
            if (as->nonblocking || ir.tag(ir::lvalue_root(ir, as->place).root) != ir::Inst::Tag::Signal) {
                return false;
            }
            any = true;
            continue;
        }
        const ir::Inst::Tag t = ir.tag(i);
        if (t == ir::Inst::Tag::Cond || t == ir::Inst::Tag::Switch || t == ir::Inst::Tag::Loop ||
            t == ir::Inst::Tag::TaskCall || (t != ir::Inst::Tag::Call && !ir::tag_info(t).synthesizable)) {
            return false;
        }
    }

    return any;
}

// What a process other than a variable's initialization is written as.
enum class Form : uint8_t {
    // `assign` statements.
    Assign,
    // `always_comb` or `always_latch`: they run at time zero after every procedure has started
    // and infer their own sensitivity (LRM 9.2.2.2).
    Comb,
    // `always @(...)` with the process's sensitivity list.
    Always,
    // LRM 9.2.1.
    Initial,
    // LRM 9.2.3.
    Final,
};

Form form_of(const ir::Process& p, Target target) {
    if (p.activation == ir::Activation::Initial) {
        return Form::Initial;
    }
    if (p.activation == ir::Activation::Final && target == Target::SV2017) {
        return Form::Final;
    }
    if (p.activation != ir::Activation::Always || !p.self_start) {
        return Form::Always;
    }
    if (is_continuous(p) && only_assigns(p.ir)) {
        return Form::Assign;
    }
    if (target == Target::SV2017) {
        return Form::Comb;
    }
    // 2005 has no `always_comb`, and `always @(*)` that reads nothing never runs.
    return p.wait_events.empty() ? Form::Initial : Form::Always;
}

// Whether the language has the assignment `i`: IEEE 1364-2005 assigns an array one element at a
// time.
bool can_write(Target target, const ir::Ir& ir, ir::Index i) {
    return target != Target::V2005 || ir.tag(i) != ir::Inst::Tag::AggCopy;
}

// Whether `body`, a loop's, holds a `continue` of that loop.
bool continues(const ir::Ir& ir, std::span<const ir::Index> body) {
    return std::ranges::any_of(body, [&](ir::Index i) {
        const ir::Inst::Payload& p = ir.payload(i);
        switch (ir.tag(i)) {
            case ir::Inst::Tag::Continue:
                return true;
            case ir::Inst::Tag::Cond: {
                const auto r = ir.extra_data<ir::Regions>(p.op_extra.extra);
                return continues(ir, ir.region(r.then_)) || continues(ir, ir.region(r.else_));
            }
            case ir::Inst::Tag::Switch: {
                const auto info = ir.extra_data<ir::SwitchInfo>(p.op_extra.extra);
                return continues(ir, ir.region(info.default_)) ||
                       std::ranges::any_of(arms_of(ir, info),
                                           [&](const ir::SwitchArm& a) { return continues(ir, ir.region(a.body)); });
            }
            default:
                return false; // a nested loop's are its own
        }
    });
}

// -- Loops under unsigned declarations --------------------------------------
//
// The IR carries signedness in its opcodes and the output declares every variable unsigned, so a
// signed operation of the source is written as the unsigned one (issue #629). In a loop's
// control that changes how often the body runs.

// `i` without the conversions around it, which have no written form.
ir::Index unconverted(const ir::Ir& ir, ir::Index i) {
    while (ir::is_conversion(ir.tag(i))) {
        i = ir.payload(i).unary;
    }

    return i;
}

// Whether the value `i` has an operation whose result the signedness of an operand decides.
bool uses_signedness(const ir::Ir& ir, ir::Index i) {
    switch (ir.tag(i)) {
        case ir::Inst::Tag::SExt:
        case ir::Inst::Tag::SDiv:
        case ir::Inst::Tag::SMod:
        case ir::Inst::Tag::Sra:
        case ir::Inst::Tag::SLt:
        case ir::Inst::Tag::SLe:
        case ir::Inst::Tag::SGt:
        case ir::Inst::Tag::SGe:
        case ir::Inst::Tag::Pow:
            return true;
        default:
            break;
    }
    bool uses = false;
    if (ir.tag(i) == ir::Inst::Tag::SelectLazy) {
        const auto sel = ir.extra_data<ir::SelectLazy>(ir.payload(i).op_extra.extra);
        for (const ir::ExtraSlice region : { sel.then_, sel.else_ }) {
            for (const ir::Index in : ir.region(region)) {
                uses = uses || uses_signedness(ir, in);
            }
        }
        uses = uses || uses_signedness(ir, sel.then_val) || uses_signedness(ir, sel.else_val);
    }
    ir.for_each_operand(i, [&](ir::Index op) { uses = uses || uses_signedness(ir, op); });

    return uses;
}

// The constant `i` as a number that reads the same signed or unsigned: its top bit is clear.
std::optional<uint64_t> natural(const ir::Ir& ir, ir::Index i) {
    i = unconverted(ir, i);
    if (ir.tag(i) != ir::Inst::Tag::Constant) {
        return std::nullopt;
    }
    const ir::Ref  value  = ir.payload(i).ref;
    const auto     bytes  = ir.pool().bytes(value);
    const auto     layout = ir.pool().layout(std::get<ir::Value>(ir.pool().get(value)).type);
    const uint32_t width  = layout.width;
    const size_t   planes = static_cast<size_t>(layout.domain);
    const size_t   plane  = planes != 0 ? bytes.size() / planes : bytes.size();
    if (width == 0 || width > 64 || std::ranges::any_of(bytes.subspan(plane), [](auto b) { return b != 0; })) {
        return std::nullopt;
    }
    uint64_t v = 0;
    for (uint32_t k = 0; k < width; ++k) {
        v |= uint64_t{ (bytes[k / 8] >> (k % 8)) & 1u } << k;
    }
    if ((v >> (width - 1)) != 0) {
        return std::nullopt;
    }

    return v;
}

// The signal `i` reads, if it is a whole signal's value.
std::optional<ir::Signal> read_of(const ir::Ir& ir, ir::Index i) {
    i = unconverted(ir, i);
    if (ir.tag(i) != ir::Inst::Tag::Load || ir.tag(ir.payload(i).unary) != ir::Inst::Tag::Signal) {
        return std::nullopt;
    }

    return ir.payload(ir.payload(i).unary).signal;
}

// Whether the assignment `as` writes any part of `s`.
bool assigns(const ir::Ir& ir, const std::optional<Assignment>& as, ir::Signal s) {
    if (!as) {
        return false;
    }
    const ir::Index root = ir::lvalue_root(ir, as->place).root;

    return ir.tag(root) == ir::Inst::Tag::Signal && ir.payload(root).signal == s;
}

// Whether `body` assigns `s` anywhere.
bool assigns(const ir::Ir& ir, std::span<const ir::Index> body, ir::Signal s) {
    return std::ranges::any_of(body, [&](ir::Index i) {
        const ir::Inst::Payload& p = ir.payload(i);
        switch (ir.tag(i)) {
            case ir::Inst::Tag::Cond: {
                const auto r = ir.extra_data<ir::Regions>(p.op_extra.extra);
                return assigns(ir, ir.region(r.then_), s) || assigns(ir, ir.region(r.else_), s);
            }
            case ir::Inst::Tag::Switch: {
                const auto info = ir.extra_data<ir::SwitchInfo>(p.op_extra.extra);
                return assigns(ir, ir.region(info.default_), s) ||
                       std::ranges::any_of(arms_of(ir, info),
                                           [&](const ir::SwitchArm& a) { return assigns(ir, ir.region(a.body), s); });
            }
            case ir::Inst::Tag::Loop: {
                const auto info = ir.extra_data<ir::LoopInfo>(p.extra);
                return assigns(ir, ir.region(info.body), s) || assigns(ir, ir.region(info.step), s);
            }
            default:
                return assigns(ir, as_assignment(ir, i), s);
        }
    });
}

// The value `v + c` or `v - c` that the step assignment `as` gives `v`, as the constant and
// whether it is subtracted.
std::optional<std::pair<uint64_t, bool>> counts(const ir::Ir& ir, const Assignment& as) {
    const ir::Index value = unconverted(ir, as.value);
    const bool      down  = ir.tag(value) == ir::Inst::Tag::Sub;
    if ((!down && ir.tag(value) != ir::Inst::Tag::Add) || ir.tag(as.place) != ir::Inst::Tag::Signal ||
        read_of(ir, ir.payload(value).binary.l) != ir.payload(as.place).signal) {
        return std::nullopt;
    }
    const std::optional<uint64_t> c = natural(ir, ir.payload(value).binary.r);
    if (!c) {
        return std::nullopt;
    }

    return std::pair{ *c, down };
}

// Whether the control of the loop `info`, which follows the statements `before` of its region,
// means the same with its variables unsigned: it has no signed operation, or it counts a variable
// that stays non-negative, from a constant, by a constant, against a constant.
bool loop_survives_unsigned(const ir::Ir&              ir,
                            const ir::LoopInfo&        info,
                            std::span<const ir::Index> before,
                            const ir::Module&          module) {
    for (const ir::Index i : ir.region(info.step)) {
        const std::optional<Assignment> as = as_assignment(ir, i);
        if (as && !counts(ir, *as) && uses_signedness(ir, as->value)) {
            return false;
        }
    }
    if (!uses_signedness(ir, info.pred)) {
        return true;
    }

    ir::Index test = unconverted(ir, info.pred);
    if (ir.tag(test) == ir::Inst::Tag::RedOr) {
        test = unconverted(ir, ir.payload(test).unary);
    }
    const ir::Inst::Tag op    = ir.tag(test);
    const bool          less  = op == ir::Inst::Tag::SLt || op == ir::Inst::Tag::SLe;
    const bool          equal = op == ir::Inst::Tag::SLe || op == ir::Inst::Tag::SGe;
    if (!less && op != ir::Inst::Tag::SGt && op != ir::Inst::Tag::SGe) {
        return false;
    }
    // `v OP bound`, or `bound OP v`, which counts the other way.
    ir::Index                 other   = ir.payload(test).binary.r;
    std::optional<ir::Signal> v       = read_of(ir, ir.payload(test).binary.l);
    bool                      upwards = less;
    if (!v) {
        v       = read_of(ir, other);
        other   = ir.payload(test).binary.l;
        upwards = !less;
    }
    const std::optional<uint64_t> bound = natural(ir, other);
    if (!v || !bound || assigns(ir, ir.region(info.body), *v)) {
        return false;
    }
    const uint32_t width = module.pool.layout(module.signal(*v).type).width;
    if (width == 0 || width > 64) {
        return false;
    }
    const uint64_t limit = uint64_t{ 1 } << (width - 1);

    // The initial value: the last assignment ahead of the loop.
    std::optional<uint64_t> start;
    for (size_t k = before.size(); k-- > 0;) {
        const ir::Inst::Tag t = ir.tag(before[k]);
        if (t == ir::Inst::Tag::Cond || t == ir::Inst::Tag::Switch || t == ir::Inst::Tag::Loop) {
            break;
        }
        const std::optional<Assignment> as = as_assignment(ir, before[k]);
        if (assigns(ir, as, *v)) {
            start = natural(ir, as->value);
            break;
        }
    }
    if (!start || *start >= limit) {
        return false;
    }

    std::optional<std::pair<uint64_t, bool>> step;
    for (const ir::Index i : ir.region(info.step)) {
        const std::optional<Assignment> as = as_assignment(ir, i);
        if (assigns(ir, as, *v)) {
            if (step) {
                return false;
            }
            step = counts(ir, *as);
            if (!step) {
                return false;
            }
        }
    }
    if (!step || step->second == upwards || *bound >= limit || step->first >= limit) {
        return false;
    }
    // The furthest value the step reaches: below the sign bit going up, at least zero going down.
    return upwards ? *bound + step->first < limit + (equal ? 0 : 1) : step->first <= *bound + (equal ? 0 : 1);
}

// Print a region tree as statements, in program order.
//
// The region tree already is the statement tree, so `cond` prints as if/else, `switch` as case,
// `loop` as while and stores as assignments. A blocking assignment is read by what follows it, so
// the order is the source's.
//
// Without `fill` this is the 1:1 translation: nothing is inferred. With it, the body belongs to a
// legalized process and the arms that leave a signal holding say so.
bool emit_stmts(std::string&               os,
                Renderer&                  render,
                const ir::Ir&              ir,
                std::span<const ir::Index> body,
                int                        ind,
                FillIns*                   fill = nullptr) {
    for (const ir::Index i : body) {
        const ir::Inst::Payload& p = ir.payload(i);
        switch (ir.tag(i)) {
            case ir::Inst::Tag::Store:
            case ir::Inst::Tag::AggCopy:
            case ir::Inst::Tag::StoreNb: {
                const Assignment as = *as_assignment(ir, i);
                if (!can_write(render.target(), ir, i)) {
                    render.decline(ir, i);
                    return false;
                }
                indent(os, ind);
                render.emit(os, ir, as.place, kPrimary);
                // The assignment kind is the opcode's, not the context's: a process
                // may mix blocking and nonblocking, and a function only ever blocks.
                os += as.nonblocking ? " <= " : " = ";
                render.emit(os, ir, as.value, kLowest);
                os += ";\n";
                if (!render.ok()) {
                    return false;
                }
                if (fill != nullptr) {
                    const ir::Index root = ir::lvalue_root(ir, as.place).root;
                    if (ir.tag(root) == ir::Inst::Tag::Signal) {
                        fill->assign(static_cast<uint32_t>(ir.payload(root).signal));
                    }
                }
                break;
            }
            case ir::Inst::Tag::Ret: {
                indent(os, ind);
                os += "return ";
                render.emit(os, ir, p.unary, kLowest);
                os += ";\n";
                if (!render.ok()) {
                    return false;
                }
                break;
            }
            case ir::Inst::Tag::RetVoid:
                indent(os, ind);
                os += "return;\n";
                break;

            // 2005 has no jump statements at all -- sv2v exists partly to remove
            // them -- so the target decides whether these can be spelled.
            case ir::Inst::Tag::Break:
            case ir::Inst::Tag::Continue:
                if (render.target() == Target::V2005) {
                    render.decline(ir, i);
                    return false;
                }
                indent(os, ind);
                os += ir.tag(i) == ir::Inst::Tag::Break ? "break;\n" : "continue;\n";
                break;

            case ir::Inst::Tag::Cond: {
                const auto                       r     = ir.extra_data<ir::Regions>(p.op_extra.extra);
                const std::span<const ir::Index> then_ = ir.region(r.then_);
                const std::span<const ir::Index> else_ = ir.region(r.else_);
                indent(os, ind);
                os += "if (";
                render.emit(os, ir, p.op_extra.op, kLowest);
                os += ") begin\n";
                const size_t mark = fill != nullptr ? fill->log.size() : 0;
                if (!render.ok() || !emit_stmts(os, render, ir, then_, ind + 1, fill)) {
                    return false;
                }
                const size_t mid = fill != nullptr ? fill->log.size() : 0;
                if (fill != nullptr) {
                    fill->rewind(mark);
                }
                indent(os, ind);
                const size_t before_else = os.size();
                os += "end else begin\n";
                const size_t else_body = os.size();
                if (!emit_stmts(os, render, ir, else_, ind + 1, fill)) {
                    return false;
                }
                if (fill != nullptr) {
                    fill->write(os, render.signal_names(), mark, mid, ind + 1);
                    fill->join(mark);
                }
                // An arm with nothing to say stays absent.
                if (os.size() == else_body) {
                    os.resize(before_else);
                    os += "end\n";
                    break;
                }
                indent(os, ind);
                os += "end\n";
                break;
            }

            case ir::Inst::Tag::Switch: {
                const auto info = ir.extra_data<ir::SwitchInfo>(p.op_extra.extra);
                indent(os, ind);
                os += "case (";
                render.emit(os, ir, p.op_extra.op, kLowest);
                os += ")\n";
                if (!render.ok()) {
                    return false;
                }
                const size_t mark = fill != nullptr ? fill->log.size() : 0;
                for (const ir::SwitchArm& a : arms_of(ir, info)) {
                    const std::span<const ir::Index> keys = ir.region(a.keys);
                    indent(os, ind + 1);
                    for (size_t k = 0; k + 1 < keys.size(); k += 2) {
                        if (k != 0) {
                            os += ", ";
                        }
                        // Sized to the selector, or unsized when the frontend
                        // declined to state a width (the one-hot lowering): `0'h0`
                        // is not legal source.
                        if (info.sel_width != 0) {
                            put_uint(os, info.sel_width);
                        }
                        os += "'h";
                        put_hex(os, static_cast<uint64_t>(keys[k]) | (static_cast<uint64_t>(keys[k + 1]) << 32));
                    }
                    os += ": begin\n";
                    if (!emit_stmts(os, render, ir, ir.region(a.body), ind + 2, fill)) {
                        return false;
                    }
                    if (fill != nullptr) {
                        fill->rewind(mark);
                    }
                    indent(os, ind + 1);
                    os += "end\n";
                }
                const std::span<const ir::Index> dflt = ir.region(info.default_);
                if (!dflt.empty()) {
                    indent(os, ind + 1);
                    os += "default: begin\n";
                    if (!emit_stmts(os, render, ir, dflt, ind + 2, fill)) {
                        return false;
                    }
                    indent(os, ind + 1);
                    os += "end\n";
                }
                if (fill != nullptr) {
                    fill->join(mark);
                }
                indent(os, ind);
                os += "endcase\n";
                break;
            }

            case ir::Inst::Tag::Loop: {
                const auto info = ir.extra_data<ir::LoopInfo>(p.extra);
                // The predicate is computed by the cond region. When that region is
                // only value ops the whole test is one expression and this prints as
                // a `while`; a cond region that ASSIGNS cannot be spelled that way,
                // and is declined rather than approximated.
                for (const ir::Index c : ir.region(info.cond)) {
                    if (as_assignment(ir, c)) {
                        render.decline(ir, i);
                        return false;
                    }
                }
                if (info.bottom_test != 0) {
                    render.decline(ir, i); // do-while: not 2005, and rare
                    return false;
                }
                // Legalized output is refused where the loop would run differently.
                if (fill != nullptr) {
                    const auto at = static_cast<size_t>(std::ranges::find(body, i) - body.begin());
                    if (!loop_survives_unsigned(ir, info, body.first(at), render.module())) {
                        render.decline(ir, i);
                        return false;
                    }
                }
                // The step runs at the end of every iteration, so a `while` spells it at the end
                // of its body. A `continue` would skip it there, and takes a `for`.
                const std::span<const ir::Index> step   = ir.region(info.step);
                const bool                       as_for = !step.empty() && continues(ir, ir.region(info.body));
                indent(os, ind);
                os += as_for ? "for (; " : "while (";
                render.emit(os, ir, info.pred, kLowest);
                if (as_for) {
                    const char* separator = "; ";
                    for (const ir::Index s : step) {
                        const std::optional<Assignment> as = as_assignment(ir, s);
                        if (!as) {
                            continue;
                        }
                        os += separator;
                        separator = ", ";
                        render.emit(os, ir, as->place, kPrimary);
                        os += " = ";
                        render.emit(os, ir, as->value, kLowest);
                    }
                }
                os += ") begin\n";
                if (fill != nullptr) {
                    ++fill->loops;
                }
                if (!render.ok() || !emit_stmts(os, render, ir, ir.region(info.body), ind + 1, fill)) {
                    return false;
                }
                if (as_for) {
                    for (const ir::Index s : step) {
                        if (const std::optional<Assignment> as = as_assignment(ir, s); as && fill != nullptr) {
                            const ir::Index root = ir::lvalue_root(ir, as->place).root;
                            if (ir.tag(root) == ir::Inst::Tag::Signal) {
                                fill->assign(static_cast<uint32_t>(ir.payload(root).signal));
                            }
                        }
                    }
                } else if (!emit_stmts(os, render, ir, step, ind + 1, fill)) {
                    return false;
                }
                if (fill != nullptr) {
                    --fill->loops;
                }
                indent(os, ind);
                os += "end\n";
                break;
            }

            // A lazy select's regions feed its branch values, which are rendered
            // inline as a ternary; they need no statement of their own.
            case ir::Inst::Tag::SelectLazy:
                break;

            // A function call is a VALUE that happens to sit at statement level in
            // the instruction stream; whoever consumes it renders it inline. It is
            // only reachable here because a call's legality is contextual, so the
            // static tag table marks it unsynthesizable and the default arm below
            // would decline it.
            case ir::Inst::Tag::Call:
                break;

            // A task call is a statement. Legalization only admits a task with no effect, so a
            // legalized process leaves the call out; the 1:1 translation keeps it.
            case ir::Inst::Tag::TaskCall: {
                if (fill != nullptr) {
                    break;
                }
                const auto info = ir.extra_data<ir::TaskCallInfo>(p.extra);
                // Only a call that passes nothing can be written.
                if (!ir.region(info.args).empty()) {
                    render.decline(ir, i);
                    return false;
                }
                indent(os, ind);
                render.emit_task_name(os, info.func);
                os += ";\n";
                break;
            }
            default:
                // Pure value instructions are rendered inline by their users.
                if (!ir::tag_info(ir.tag(i)).synthesizable) {
                    render.decline(ir, i);
                    return false;
                }
                break;
        }
    }

    return true;
}

// Append a type's unpacked dimensions, outermost first, as declared.
//
// An unpacked array keeps its dimensions in the emitted declaration
// (`logic [31:0] m [0:3];`), because the renderer emits an element select with the
// DECLARED index -- `m[5]` for `int m[7:4]`. Declaring from the layout width alone
// (which reports the LEAF width for an array) flattened every memory to a vector
// and silently turned each element select into a bit select.
void unpacked_dims(const ir::InternPool& pool, ir::Ref type, std::string& os) {
    for (ir::Ref t = type;;) {
        const ir::Type& ty = std::get<ir::Type>(pool.get(t));
        if (ty.kind != ir::Type::Kind::UnpackedArray) {
            return;
        }
        os += " [";
        os += std::to_string(ty.left);
        os += ':';
        os += std::to_string(ty.right);
        os += ']';
        t = ty.element;
    }
}

// One `<kind> [W-1:0] <name> <dims><init>;` declaration, or nothing when the type has no
// SystemVerilog form (see unsynthesizable_type). `kind` carries its own trailing
// space and `init` its own `=`; the caller has already emitted any indentation.
bool emit_decl(std::string&          os,
               const ir::InternPool& pool,
               ir::Ref               type,
               std::string_view      kind,
               std::string_view      name,
               std::string_view      init) {
    if (unsynthesizable_type(pool, type) != nullptr) {
        return false;
    }
    os += kind;
    if (const uint32_t w = pool.layout(type).width; w > 1) {
        os += '[';
        put_uint(os, w - 1);
        os += ":0] ";
    }
    os += name;
    unpacked_dims(pool, type, os);
    os += init;
    os += ";\n";

    return true;
}

// The refusal line that replaces a declaration with no SystemVerilog form. Named
// rather than dropped: an omitted signal reads as a missing declaration, which is
// indistinguishable from a writer bug.
void emit_decl_refusal(std::string&      os,
                       Renderer&         render,
                       const ir::Module& m,
                       ir::Signal        signal,
                       std::string_view  name) {
    const ir::SignalInfo& s   = m.signal(signal);
    const char* why = unsynthesizable_type(render.pool(), s.type);
    os += "  // ";
    os += name;
    os += ": no synthesizable type (";
    os += why;
    os += ")\n";
    const std::string leaf = render.source_name(signal);
    render.record({ .kind = Omission::Kind::Declaration, .symbol = leaf, .detail = why },
                  { s.loc, ir::SourceLoc{ 0 } });
}

// A function's SystemVerilog declaration, declined when its body is not
// renderable. Formals and locals share one naming rule (`l<i>`), so the expression
// renderer needs no notion of which frame it is in.
void emit_fn(std::string& os, const ir::Module& m, Renderer& render, ir::FunctionId id, std::string_view name) {
    const ir::Function& f     = m.function(id);
    const auto          width = [&](ir::Ref t) { return m.pool.layout(t).width; };
    // A DPI import's body is foreign code, so there is nothing to write.
    if (f.is_dpi) {
        render.decline(ir::SourceLoc{ 0 });
        return;
    }
    // A frame slot with no hardware form (a string temp, a container local) has no
    // declaration to write. Refusing the whole function is right rather than
    // conservative: its body necessarily touches the slot, and a `logic [W-1:0]`
    // written from a width-0 layout underflows to `[4294967295:0]`.
    for (const ir::Ref t : f.local_types) {
        if (unsynthesizable_type(m.pool, t) != nullptr) {
            render.decline(ir::SourceLoc{ 0 });
            return;
        }
    }
    if (f.return_type != ir::Ref::Invalid && unsynthesizable_type(m.pool, f.return_type) != nullptr) {
        render.decline(ir::SourceLoc{ 0 });
        return;
    }
    // A task has no return type, so it declares as a task. Both take their formals
    // the same way, and both name frame slots `l<i>`. Tasks are emitted rather than
    // skipped because the 1:1 path calls them, and a call to a task that was never
    // declared does not re-lower.
    const bool is_task = f.is_task || f.return_type == ir::Ref::Invalid;
    if (is_task) {
        os += "  task automatic ";
    } else {
        os += render.target() == Target::V2005 ? "  function automatic [" : "  function automatic logic [";
        put_uint(os, width(f.return_type) - 1);
        os += ":0] ";
    }
    os += name;
    os += '(';
    for (size_t a = 0; a < f.param_types.size(); ++a) {
        if (a != 0) {
            os += ", ";
        }
        os += render.target() == Target::V2005 ? "input [" : "input logic [";
        put_uint(os, width(f.param_types[a]) - 1);
        os += ":0] l";
        put_uint(os, a);
        unpacked_dims(m.pool, f.param_types[a], os);
    }
    os += ");\n";
    for (size_t l = f.param_types.size(); l < f.local_types.size(); ++l) {
        os += render.target() == Target::V2005 ? "    reg [" : "    logic [";
        put_uint(os, width(f.local_types[l]) - 1);
        os += ":0] l";
        put_uint(os, l);
        unpacked_dims(m.pool, f.local_types[l], os);
        os += ";\n";
    }
    if (!emit_stmts(os, render, f.ir, f.ir.root(), 2)) {
        return;
    }
    os += is_task ? "  endtask\n" : "  endfunction\n";
}

// Every function and task that `processes` call, directly or through one another,
// in id order.
std::vector<ir::FunctionId> called_by(const ir::Module&       m,
                                      const ir::CallGraph&    graph,
                                      std::span<const size_t> processes) {
    std::vector<ir::FunctionId> work;
    for (const size_t k : processes) {
        graph.callees(m.processes()[k], ir::EdgeKind::Direct, work);
    }
    ankerl::unordered_dense::set<uint32_t> seen;
    std::vector<ir::FunctionId>            called;
    for (size_t i = 0; i < work.size(); ++i) {
        const ir::FunctionId f = work[i];
        if (seen.insert(static_cast<uint32_t>(f)).second) {
            called.push_back(f);
            graph.callees(f, ir::EdgeKind::Direct, work);
        }
    }
    std::ranges::sort(called);

    return called;
}

// Append the declaration of function `f`. One that cannot be written is left out,
// which loses logic only if something calls it.
void write_fn(std::string&      os,
              const ir::Module& m,
              Renderer&         render,
              ir::FunctionId    f,
              std::string_view  name,
              bool              called) {
    const auto body = [&] { emit_fn(os, m, render, f, name); };
    if (!called) {
        render.try_write(os, body);
        return;
    }
    const ir::Function& fn       = m.function(f);
    const auto          left_out = [&] {
        os += "  // " + std::string(name) + ": not synthesizable\n";
        return Omission{ .kind = Omission::Kind::Subroutine, .symbol = fn.name };
    };
    render.attempt(os, fn.span, left_out, body);
}

// One assignment of a variable's initialization: to the variable, or through `path`, outermost
// first, to one element of it.
struct InitStore {
    std::vector<ir::Index> path;
    ir::Index              value{};
    // False when the place is neither.
    bool element = true;
};

// Whether the element index `i` is the constant `want`.
bool index_is(const ir::Ir& ir, ir::Index i, int32_t want) {
    while (ir::is_conversion(ir.tag(i))) {
        i = ir.payload(i).unary;
    }
    if (ir.tag(i) != ir::Inst::Tag::Constant) {
        return false;
    }
    const ir::Ref  value = ir.payload(i).ref;
    const auto     bytes = ir.pool().bytes(value);
    const uint32_t width = ir.pool().layout(std::get<ir::Value>(ir.pool().get(value)).type).width;
    for (uint32_t k = 0; k < std::min(width, 32u); ++k) {
        if (((bytes[k / 8] >> (k % 8)) & 1u) != ((static_cast<uint32_t>(want) >> k) & 1u)) {
            return false;
        }
    }

    return width != 0;
}

// Append the value of an object of type `type` at `at`: what the next of `stores` assigns it, or
// an assignment pattern (LRM 10.9.1) of what the following ones assign its elements in declared
// order. False when the stores are not of that shape.
bool write_value(std::string&               os,
                 Renderer&                  render,
                 const ir::Ir&              ir,
                 ir::Ref                    type,
                 std::span<const InitStore> stores,
                 size_t&                    next,
                 std::vector<int32_t>&      at) {
    if (next < stores.size() && stores[next].path.size() == at.size()) {
        const InitStore& st = stores[next];
        for (size_t d = 0; d < at.size(); ++d) {
            if (!index_is(ir, st.path[d], at[d])) {
                return false;
            }
        }
        ++next;
        render.emit(os, ir, st.value, kLowest);
        return true;
    }
    const ir::Type& t = std::get<ir::Type>(render.pool().get(type));
    if (t.kind != ir::Type::Kind::UnpackedArray) {
        return false;
    }
    os += "'{";
    const int32_t step = t.left <= t.right ? 1 : -1;
    for (int32_t i = t.left;; i += step) {
        if (i != t.left) {
            os += ", ";
        }
        at.push_back(i);
        const bool said = write_value(os, render, ir, t.element, stores, next, at);
        at.pop_back();
        if (!said) {
            return false;
        }
        if (i == t.right) {
            break;
        }
    }
    os += '}';

    return true;
}

// Whether `ok` holds of every signal the value `i` reads, and of every call in it.
template<class Ok>
bool all_reads(const ir::Ir& ir, ir::Index i, const Ok& ok) {
    const ir::Inst::Tag t = ir.tag(i);
    if (t == ir::Inst::Tag::Signal) {
        return ok(ir.payload(i).signal);
    }
    if (t == ir::Inst::Tag::Call && !ok(std::nullopt)) {
        return false;
    }
    bool all = true;
    if (t == ir::Inst::Tag::SelectLazy) {
        const auto sel = ir.extra_data<ir::SelectLazy>(ir.payload(i).op_extra.extra);
        for (const ir::ExtraSlice region : { sel.then_, sel.else_ }) {
            for (const ir::Index in : ir.region(region)) {
                all = all && all_reads(ir, in, ok);
            }
        }
        all = all && all_reads(ir, sel.then_val, ok) && all_reads(ir, sel.else_val, ok);
    }
    ir.for_each_operand(i, [&](ir::Index op) { all = all && all_reads(ir, op, ok); });

    return all;
}

// The `= value` of each variable's declaration, by signal: a declaration initializer is set before
// any initial or always procedure starts (LRM 6.8), which no procedure can say. Empty for a
// variable without one, and for one whose initialization no declaration of the target can write.
std::vector<std::string> declaration_initializers(const ir::Module&               m,
                                                  const Result*                   result,
                                                  const std::vector<std::string>& sig_names,
                                                  Renderer&                       render) {
    std::vector<std::string> out(m.signals().size());
    for (size_t k = 0; k < m.processes().size(); ++k) {
        const ir::Process& proc = m.processes()[k];
        if (proc.activation != ir::Activation::PreInit || !only_assigns(proc.ir) ||
            (result != nullptr && result->processes[k].rejection)) {
            continue;
        }
        const ir::Ir&                                                  ir = proc.ir;
        ankerl::unordered_dense::map<uint32_t, std::vector<InitStore>> by_signal;
        for (const ir::Index i : ir.root()) {
            const std::optional<Assignment> as = as_assignment(ir, i);
            if (!as) {
                continue;
            }
            InitStore st{ .value = as->value };
            ir::Index place = as->place;
            while (ir.tag(place) == ir::Inst::Tag::ElemSelect) {
                const auto& p = ir.payload(place);
                st.path.push_back(ir.extra_data<ir::ElemSelect>(p.op_extra.extra).index);
                place = p.op_extra.op;
            }
            std::ranges::reverse(st.path);
            st.element           = ir.tag(place) == ir::Inst::Tag::Signal;
            const ir::Index root = ir::lvalue_root(ir, as->place).root;
            by_signal[static_cast<uint32_t>(ir.payload(root).signal)].push_back(std::move(st));
        }
        for (const auto& [signal, stores] : by_signal) {
            const ir::SignalInfo& s    = m.signal(static_cast<ir::Signal>(signal));
            const bool            port = s.dir != ir::SignalInfo::Direction::Internal;
            if (sig_names[signal].empty() || unsynthesizable_type(m.pool, s.type) != nullptr ||
                s.dir == ir::SignalInfo::Direction::Inout ||
                !std::ranges::all_of(stores, [](const InitStore& st) { return st.element; })) {
                continue;
            }
            // 2005 initializes a variable with a constant, and neither an array nor an input.
            const bool v2005 = render.target() == Target::V2005;
            if (v2005 && (s.dir == ir::SignalInfo::Direction::Input || stores.size() != 1 || !stores[0].path.empty() ||
                          std::get<ir::Type>(m.pool.get(s.type)).kind == ir::Type::Kind::UnpackedArray)) {
                continue;
            }
            // Declarations are written in signal order, the ports' ahead of the others'.
            const auto readable = [&](std::optional<ir::Signal> read) {
                return !v2005 && (!read || (static_cast<uint32_t>(*read) < signal &&
                                            (!port || m.signal(*read).dir != ir::SignalInfo::Direction::Internal)));
            };
            if (!std::ranges::all_of(stores, [&](const InitStore& st) { return all_reads(ir, st.value, readable); })) {
                continue;
            }
            std::string          text = " = ";
            std::vector<int32_t> at;
            size_t               next = 0;
            bool                 said = false;
            if (render.try_write(text, [&] { said = write_value(text, render, ir, s.type, stores, next, at); }) &&
                said && next == stores.size()) {
                out[signal] = std::move(text);
            }
        }
    }

    return out;
}

// Append each of the assignments of `body` behind `lead`. One that cannot be written is left out
// alone.
void emit_assignments(std::string&               os,
                      Renderer&                  render,
                      const ir::Process&         proc,
                      std::span<const ir::Index> body,
                      std::string_view           lead) {
    for (const ir::Index i : body) {
        const std::optional<Assignment> as = as_assignment(proc.ir, i);
        if (!as) {
            continue;
        }
        const ir::Index root     = ir::lvalue_root(proc.ir, as->place).root;
        const auto      signal   = proc.ir.payload(root).signal;
        const auto      left_out = [&] {
            os += "    // " + render.source_name(signal) + ": unrenderable operand\n";
            return Omission{ .kind = Omission::Kind::Assignment, .symbol = render.source_name(signal) };
        };
        render.attempt(os, proc.span, left_out, [&] {
            if (!can_write(render.target(), proc.ir, i)) {
                render.decline(proc.ir, i);
                return;
            }
            os += lead;
            render.emit(os, proc.ir, as->place, kPrimary);
            os += " = ";
            render.emit(os, proc.ir, as->value, kLowest);
            os += ";\n";
        });
    }
}

} // namespace

void emit_process(std::string&                    os,
                  const ir::Module&               module,
                  const Result*                   result,
                  size_t                          k,
                  const std::vector<std::string>& sig_names,
                  const std::vector<std::string>& inits,
                  Renderer&                       render,
                  FillIns&                        fill);

// Names inside one module: the LEAF, not the flattened path.
//
// This is the point of hierarchical emission. A flat render calls the signal
// `hazard3_cpu_1port_core_alu_op_a_rev`, and every SDC constraint, physical script
// and area report that referenced `core.alu.op_a_rev` stops matching. Per scope the
// leaf is what the source wrote, so the names come back exactly -- except where two
// signals in one scope genuinely share a leaf (unrolled loop variables do), which
// takes an index suffix.
// A name as an identifier, escaped when it is not a legal simple one.
//
// Clotho folds a generate block into the instance's NAME, so hazard3 has instances
// literally called `fast_branchcmp.branchcmp_u`. Mangling the dot to an underscore
// renames the instance and breaks every constraint that referenced it; Verilog's
// escaped identifier carries the name through untouched, trailing space and all.
// It does not restore the generate STRUCTURE -- that is folded away at lowering and
// is frontend work -- but it does keep the path.
std::string ident(std::string_view name) {
    bool simple = name.size() > 0 && (name[0] == '_' || std::isalpha(static_cast<unsigned char>(name[0])) != 0);
    for (const char c : name) {
        simple = simple && (c == '_' || c == '$' || std::isalnum(static_cast<unsigned char>(c)) != 0);
    }
    if (simple) {
        return std::string(name);
    }

    return "\\" + std::string(name) + " ";
}

struct ScopeNames {
    // Per-signal emitted name, indexed by ir::Signal.
    std::vector<std::string> sig;
    // Per-scope emitted module name, indexed by scope id.
    std::vector<std::string> mod;
};

void collect_scope_names(const ir::Module& m, const ir::InstanceScope& sc, std::string_view path, ScopeNames& out) {
    // The module NAME is per-instance and synthetic, so it stays mangled; the
    // instance name is what downstream keys on and is emitted verbatim below.
    std::string mine = path.empty() ? mangle(sc.name) : std::string(path) + "__" + mangle(sc.name);
    if (out.mod.size() <= sc.id) {
        out.mod.resize(sc.id + 1);
    }
    out.mod[sc.id] = mine;

    ankerl::unordered_dense::set<std::string> taken;
    for (const ir::Signal g : sc.signals) {
        std::string n = ident(leaf_of(m.signal(g).name));
        if (!taken.insert(n).second) {
            n += "__" + std::to_string(static_cast<uint32_t>(g));
            taken.insert(n);
        }
        out.sig[static_cast<uint32_t>(g)] = std::move(n);
    }
    for (const ir::InstanceScope& ch : sc.children) {
        collect_scope_names(m, ch, mine, out);
    }
}

void emit_module_body(std::string&                    os,
                      const ir::Module&               m,
                      const Result*                   result,
                      const ir::InstanceScope&        sc,
                      const ScopeNames&               names,
                      const std::vector<std::string>& fn_names,
                      const std::vector<std::string>& inits,
                      const std::vector<bool>&        written,
                      SynthConfig                     cfg,
                      Renderer&                       render,
                      FillIns&                        fill,
                      const ir::CallGraph&            graph,
                      std::span<const size_t>         processes) {
    // Child scope ids, for deciding whether a copy crosses into an instance.
    ankerl::unordered_dense::map<uint32_t, const ir::InstanceScope*> child_of_signal;
    for (const ir::InstanceScope& ch : sc.children) {
        for (const ir::Signal g : ch.signals) {
            child_of_signal[static_cast<uint32_t>(g)] = &ch;
        }
    }

    // Split this scope's processes into port connections and real logic.
    ankerl::unordered_dense::map<uint32_t, std::vector<PortConn>> conns;
    std::vector<size_t>                                           logic;
    for (const size_t k : processes) {
        const ir::Process& proc = m.processes()[k];
        // A copy the analysis rejected does more than connect.
        const Copy c = is_continuous(proc) ? as_copy(proc.ir) : Copy{};
        if (c.valid && (result == nullptr || !result->processes[k].rejection)) {
            const auto lhs_child = child_of_signal.find(static_cast<uint32_t>(c.lhs_sig));
            if (lhs_child != child_of_signal.end()) {
                // parent expression drives a child input
                conns[lhs_child->second->id].push_back({ c.lhs_sig, c.rhs, &proc.ir });
                continue;
            }
            if (c.rhs_is_signal) {
                const auto rhs_child = child_of_signal.find(static_cast<uint32_t>(c.rhs_sig));
                if (rhs_child != child_of_signal.end()) {
                    // child output drives a parent lvalue
                    conns[rhs_child->second->id].push_back({ c.rhs_sig, c.lhs, &proc.ir });
                    continue;
                }
            }
        }
        logic.push_back(k);
    }

    // Header: this scope's own ports, in declaration order. A port whose type has
    // no SystemVerilog form is left OUT of the header and named in a comment under
    // it -- the alternative is `input logic q` for a queue, which is a lie the
    // reader cannot see. Its connections are dropped with it (below), and any
    // process that touched it was already refused by the legality gate.
    os += "module ";
    os += names.mod[sc.id];
    std::string refused;
    bool        any_port = false;
    for (const ir::Signal g : sc.signals) {
        if (m.signal(g).dir == ir::SignalInfo::Direction::Internal) {
            continue;
        }
        if (unsynthesizable_type(m.pool, m.signal(g).type) != nullptr) {
            emit_decl_refusal(refused, render, m, g, names.sig[static_cast<uint32_t>(g)]);
            continue;
        }
        os += any_port ? ", " : "(";
        any_port         = true;
        const auto     d = m.signal(g).dir;
        const uint32_t w = m.pool.layout(m.signal(g).type).width;
        os += d == ir::SignalInfo::Direction::Input    ? "input "
              : d == ir::SignalInfo::Direction::Output ? "output "
                                                       : "inout ";
        // 2005 has no `logic`, and a port assigned procedurally must be declared
        // `reg` -- a bare `output` defaults to a wire and cannot be driven from an
        // always block.
        if (cfg.target == Target::V2005) {
            if (d != ir::SignalInfo::Direction::Input && written[static_cast<uint32_t>(g)]) {
                os += "reg ";
            }
        } else {
            os += "logic ";
        }
        if (w > 1) {
            os += '[';
            put_uint(os, w - 1);
            os += ":0] ";
        }
        os += names.sig[static_cast<uint32_t>(g)];
        unpacked_dims(m.pool, m.signal(g).type, os);
        os += inits[static_cast<uint32_t>(g)];
    }
    os += any_port ? ");\n" : ";\n";
    os += refused;

    for (const ir::Signal g : sc.signals) {
        if (m.signal(g).dir != ir::SignalInfo::Direction::Internal) {
            continue;
        }
        const std::string_view kind =
          cfg.target == Target::V2005 ? (written[static_cast<uint32_t>(g)] ? "  reg " : "  wire ") : "  logic ";
        if (!emit_decl(os,
                       m.pool,
                       m.signal(g).type,
                       kind,
                       names.sig[static_cast<uint32_t>(g)],
                       inits[static_cast<uint32_t>(g)])) {
            emit_decl_refusal(os, render, m, g, names.sig[static_cast<uint32_t>(g)]);
        }
    }

    // Child instantiations, with the port map put back together.
    for (const ir::InstanceScope& ch : sc.children) {
        os += "  ";
        os += names.mod[ch.id];
        os += ' ';
        os += ident(ch.name);
        os += " (";
        bool       first = true;
        const auto it    = conns.find(ch.id);
        if (it != conns.end()) {
            for (const PortConn& pc : it->second) {
                // The port was left out of the child's header, so there is nothing
                // to connect to.
                if (unsynthesizable_type(m.pool, m.signal(pc.port).type) != nullptr) {
                    continue;
                }
                if (!first) {
                    os += ", ";
                }
                first = false;
                os += '.';
                os += names.sig[static_cast<uint32_t>(pc.port)];
                os += '(';
                const ir::SignalInfo& port = m.signal(pc.port);
                render.attempt(
                  os,
                  { port.loc, ir::SourceLoc{ 0 } },
                  [&] { return Omission{ .kind = Omission::Kind::Connection, .symbol = render.source_name(pc.port) }; },
                  [&] { render.emit(os, *pc.ir, pc.actual, kLowest); });
                os += ')';
            }
        }
        os += ");\n";
    }
    // Functions this scope actually calls. The IR has one design-wide table, so a
    // module gets only the operators its own processes reach -- emitting all of
    // them everywhere would be correct and unreadable.
    for (const ir::FunctionId f : called_by(m, graph, processes)) {
        write_fn(os, m, render, f, fn_names[static_cast<uint32_t>(f)], true);
    }

    for (const size_t k : logic) {
        emit_process(os, m, result, k, names.sig, inits, render, fill);
    }
    os += "endmodule\n\n";
}

// The processes of each scope id, in process order.
using ScopeProcesses = ankerl::unordered_dense::map<uint32_t, std::vector<size_t>>;

// Children first, then the parent.
void emit_scope_tree(std::string&                    os,
                     const ir::Module&               m,
                     const Result*                   result,
                     const ir::InstanceScope&        sc,
                     const ScopeNames&               names,
                     const std::vector<std::string>& fn_names,
                     const std::vector<std::string>& inits,
                     const std::vector<bool>&        written,
                     SynthConfig                     cfg,
                     Renderer&                       render,
                     FillIns&                        fill,
                     const ir::CallGraph&            graph,
                     ScopeProcesses&                 by_scope) {
    for (const ir::InstanceScope& ch : sc.children) {
        emit_scope_tree(os, m, result, ch, names, fn_names, inits, written, cfg, render, fill, graph, by_scope);
    }
    std::vector<size_t> processes;
    if (const auto it = by_scope.find(sc.id); it != by_scope.end()) {
        processes = std::move(it->second);
        by_scope.erase(it);
    }
    emit_module_body(os, m, result, sc, names, fn_names, inits, written, cfg, render, fill, graph, processes);
}

// Emit one process: what it is written as, and its body.
//
// Shared by the flat and hierarchical writers, with a Result or without.
void emit_process(std::string&                    os,
                  const ir::Module&               module,
                  const Result*                   result,
                  size_t                          k,
                  const std::vector<std::string>& sig_names,
                  const std::vector<std::string>& inits,
                  Renderer&                       render,
                  FillIns&                        fill) {
    const ProcessResult* pr   = result != nullptr ? &result->processes[k] : nullptr;
    const ir::Process&   proc = module.processes()[k];
    const auto           unwritten = [&] {
        os += "  // process not written\n";
        return Omission{ .kind = Omission::Kind::Process };
    };
    if (pr != nullptr && pr->rejection) {
        os += "  // process ";
        put_uint(os, k);
        os += ": not synthesizable\n";
        render.record(
          { .kind = Omission::Kind::RejectedProcess, .span = pr->rejection->span, .finding = pr->rejection->finding },
          proc.span);
        return;
    }
    if (pr != nullptr && pr->signals.empty()) {
        return;
    }

    // What the declarations say of a variable's initialization is written there. The rest of it
    // has no written form of its own and stays a procedure.
    std::vector<ir::Index> rest;
    const bool             preinit = proc.activation == ir::Activation::PreInit;
    if (preinit && only_assigns(proc.ir)) {
        for (const ir::Index i : proc.ir.root()) {
            const std::optional<Assignment> as = as_assignment(proc.ir, i);
            if (!as) {
                continue;
            }
            const ir::Signal s = proc.ir.payload(ir::lvalue_root(proc.ir, as->place).root).signal;
            // A declaration that is itself left out takes its initializer with it.
            if (inits[static_cast<uint32_t>(s)].empty() &&
                unsynthesizable_type(module.pool, module.signal(s).type) == nullptr) {
                rest.push_back(i);
            }
        }
        if (rest.empty()) {
            return;
        }
    }

    const Form form = preinit ? Form::Always : form_of(proc, render.target());
    if (form == Form::Assign) {
        emit_assignments(os, render, proc, proc.ir.root(), "  assign ");
        return;
    }

    // Materializing does not change WHEN a block runs, only what it says while running.
    const auto header = [&] {
        switch (form) {
            case Form::Initial:
                os += "  initial begin\n";
                return;
            case Form::Final:
                os += "  final begin\n";
                return;
            case Form::Comb:
                os += pr != nullptr &&
                          std::ranges::any_of(pr->signals,
                                              [](const SignalStores& e) { return e.kind == StorageKind::Latch; })
                        ? "  always_latch begin\n"
                        : "  always_comb begin\n";
                return;
            case Form::Assign:
            case Form::Always:
                break;
        }
        os += "  always @(";
        bool sep = false;
        for (const ir::WaitEvent& w : proc.wait_events) {
            if (sep) {
                os += " or ";
            }
            switch (w.edge) {
                case ir::Edge::Positive:
                    os += "posedge ";
                    break;
                case ir::Edge::Negative:
                    os += "negedge ";
                    break;
                case ir::Edge::Any:
                    break;
            }
            const std::string& name = sig_names[static_cast<uint32_t>(w.signal)];
            if (name.empty()) {
                render.decline(ir::SourceLoc{ 0 });
            }
            os += name;
            sep = true;
        }
        if (!sep) {
            os += '*';
        }
        os += ") begin\n";
    };

    if (preinit && !rest.empty()) {
        if (render.attempt(os, proc.span, unwritten, header)) {
            emit_assignments(os, render, proc, rest, "    ");
            os += "  end\n";
        }
        return;
    }

    // A Result adds the implicit arms of a clocked or level-sensitive block; the statements are
    // the source's either way, and so is what they mean.
    if (pr != nullptr && proc.activation == ir::Activation::Always) {
        for (const SignalStores& e : pr->signals) {
            const auto s = static_cast<uint32_t>(e.signal);
            fill.hold[s] = hold_of(module, e, fill.shared[s]);
        }
    }
    render.attempt(os, proc.span, unwritten, [&] {
        header();
        if (emit_stmts(os, render, proc.ir, proc.ir.root(), 2, pr != nullptr ? &fill : nullptr)) {
            os += "  end\n";
        }
    });
    if (pr != nullptr) {
        for (const SignalStores& e : pr->signals) {
            fill.hold[static_cast<uint32_t>(e.signal)] = Hold::None;
        }
        fill.clear();
    }
}

// Every emitted name, computed ONCE.
//
// The sidecar's whole value is that `original -> emitted` is true, so it cannot
// recompute names alongside the writer and hope they agree. Both call this.
EmittedNames emitted_names(const ir::Module& module, SynthConfig cfg) {
    EmittedNames out;
    const auto   signals = module.signals();

    std::vector<std::string> raw_fns;
    raw_fns.reserve(module.function_count());
    for (size_t i = 0; i < module.function_count(); ++i) {
        raw_fns.push_back(module.function(static_cast<ir::FunctionId>(i)).name);
    }
    out.fn = unique_names(raw_fns);

    if (cfg.hierarchy == Hierarchy::Instances) {
        ScopeNames sn;
        sn.sig.assign(signals.size(), std::string{});
        for (const ir::InstanceScope& t : module.tops()) {
            collect_scope_names(module, t, {}, sn);
        }
        out.sig = std::move(sn.sig);
        out.mod = std::move(sn.mod);
        out.scope.assign(out.mod.size(), std::string{});
        // The full instance path, which is the key downstream keys on.
        const auto walk = [&](auto&& self, const ir::InstanceScope& sc, const std::string& pre) -> void {
            const std::string here = pre.empty() ? sc.name : pre + "." + sc.name;
            if (out.scope.size() <= sc.id) {
                out.scope.resize(sc.id + 1);
            }
            out.scope[sc.id] = here;
            for (const ir::InstanceScope& ch : sc.children) {
                self(self, ch, here);
            }
        };
        for (const ir::InstanceScope& t : module.tops()) {
            walk(walk, t, {});
        }

        return out;
    }

    std::vector<std::string> raw_sigs;
    raw_sigs.reserve(signals.size());
    for (const ir::SignalInfo& s : signals) {
        raw_sigs.push_back(s.name);
    }
    out.sig = unique_names(raw_sigs);

    return out;
}

std::string materialize(const ir::Module&      module,
                        const Result*          result,
                        SynthConfig            cfg,
                        std::vector<Omission>* omissions) {
    std::string os;
    // Grown by doubling, a 3.4 MB result copies several megabytes of text for
    // nothing. The estimate only has to be the right order: signals dominate the
    // declarations and processes dominate the body.
    os.reserve(4096 + 64 * module.signals().size() + 512 * module.processes().size());
    const auto signals = module.signals();

    const EmittedNames              names_all = emitted_names(module, cfg);
    const std::vector<std::string>& sig_names = names_all.sig;
    const std::vector<std::string>& fn_names  = names_all.fn;
    Renderer                        render(module, sig_names, fn_names, cfg.target, omissions);

    // Which signals a procedure writes -- the reg/wire question for the 2005 target -- and which
    // more than one process writes, once the declarations have their initial values.
    std::vector<bool>     written(signals.size(), false);
    std::vector<bool>     shared(signals.size(), false);
    std::vector<uint32_t> writer(signals.size(), ~0u);
    for (size_t k = 0; k < module.processes().size(); ++k) {
        const ir::Process& proc    = module.processes()[k];
        const bool         preinit = proc.activation == ir::Activation::PreInit;
        const bool         reg     = preinit || form_of(proc, cfg.target) != Form::Assign;
        for (uint32_t i = 0; i < proc.ir.inst_count(); ++i) {
            const auto ix = static_cast<ir::Index>(i);
            const std::optional<Assignment> as = as_assignment(proc.ir, ix);
            if (!as) {
                continue;
            }
            const ir::LvalueRoot lv = ir::lvalue_root(proc.ir, as->place);
            if (proc.ir.tag(lv.root) != ir::Inst::Tag::Signal) {
                continue;
            }
            const auto s = static_cast<uint32_t>(proc.ir.payload(lv.root).signal);
            written[s]   = written[s] || reg;
            if (!preinit) {
                shared[s] = shared[s] || (writer[s] != ~0u && writer[s] != k);
                writer[s] = static_cast<uint32_t>(k);
            }
        }
    }
    FillIns fill(shared);

    const ir::CallGraph graph(module);

    // Hierarchical: one module per instance, names exactly as written, port maps
    // rebuilt from the copy processes. Children are emitted before their parents so
    // the file reads bottom-up; SystemVerilog does not require it, but a reader does.
    if (cfg.hierarchy == Hierarchy::Instances) {
        ScopeNames names;
        names.sig = names_all.sig;
        names.mod = names_all.mod;
        Renderer       hr(module, names.sig, fn_names, cfg.target, omissions);
        ScopeProcesses by_scope;
        for (size_t k = 0; k < module.processes().size(); ++k) {
            by_scope[module.processes()[k].scope].push_back(k);
        }
        const std::vector<std::string> inits = declaration_initializers(module, result, names.sig, hr);
        for (const ir::InstanceScope& t : module.tops()) {
            emit_scope_tree(os, module, result, t, names, fn_names, inits, written, cfg, hr, fill, graph, by_scope);
        }
        // What no scope took belongs to no instance.
        std::vector<size_t> outside;
        for (const auto& [scope, processes] : by_scope) {
            outside.insert(outside.end(), processes.begin(), processes.end());
        }
        std::ranges::sort(outside);
        for (const size_t k : outside) {
            // A package or $unit initializer has no span of its own, so it is
            // named by what it assigns.
            const ir::Process& proc = module.processes()[k];
            Omission           what{ .kind = Omission::Kind::OutsideInstance };
            ir::SourceSpan     at = proc.span;
            for (uint32_t i = 0; i < proc.ir.inst_count(); ++i) {
                const std::optional<Assignment> as = as_assignment(proc.ir, static_cast<ir::Index>(i));
                if (!as) {
                    continue;
                }
                const ir::LvalueRoot lv = ir::lvalue_root(proc.ir, as->place);
                if (proc.ir.tag(lv.root) == ir::Inst::Tag::Signal) {
                    const ir::Signal g = proc.ir.payload(lv.root).signal;
                    what.symbol        = leaf_of(module.signal(g).name);
                    at                 = { module.signal(g).loc, ir::SourceLoc{ 0 } };
                    break;
                }
            }
            hr.record(std::move(what), at);
        }

        return os;
    }

    // No ports. A flattened whole-design render has no meaningful port boundary --
    // an inner module's `input` is driven by its parent, so emitting it as a
    // top-level input would be illegal source. Classification is about process
    // structure, not connectivity, so every signal becomes an internal `logic` and
    // an original input simply has no driver.
    const std::vector<std::string> inits = declaration_initializers(module, result, sig_names, render);
    os += "module m;\n";
    for (size_t i = 0; i < signals.size(); ++i) {
        // 2005 has no `logic`: a procedurally assigned signal is a reg, anything
        // else is a wire.
        const std::string_view kind = cfg.target == Target::V2005 ? (written[i] ? "  reg " : "  wire ") : "  logic ";
        if (!emit_decl(os, module.pool, signals[i].type, kind, sig_names[i], inits[i])) {
            emit_decl_refusal(os, render, module, static_cast<ir::Signal>(i), sig_names[i]);
        }
    }

    // Every function that renders. FnLegality has already refused any that writes
    // a module signal, so a rendered one is a self-contained operator.
    std::vector<size_t> all(module.processes().size());
    std::iota(all.begin(), all.end(), size_t{ 0 });
    std::vector<bool> called(module.function_count(), false);
    for (const ir::FunctionId f : called_by(module, graph, all)) {
        called[static_cast<uint32_t>(f)] = true;
    }
    for (size_t i = 0; i < module.function_count(); ++i) {
        write_fn(os, module, render, static_cast<ir::FunctionId>(i), fn_names[i], called[i]);
    }

    for (size_t k = 0; k < module.processes().size(); ++k) {
        emit_process(os, module, result, k, sig_names, inits, render, fill);
    }
    os += "endmodule\n";

    return os;
}

namespace {

void json_str(std::string& os, std::string_view v) {
    os += '"';
    for (const char c : v) {
        switch (c) {
            case '"':
                os += "\\\"";
                break;
            case '\\':
                os += "\\\\";
                break;
            case '\n':
                os += "\\n";
                break;
            default:
                os += c;
        }
    }
    os += '"';
}

void json_field(std::string& os, std::string_view k, std::string_view v, bool comma = true) {
    json_str(os, k);
    os += ':';
    json_str(os, v);
    if (comma) {
        os += ',';
    }
}

std::string_view kind_name(StorageKind k) {
    switch (k) {
        case StorageKind::Comb:
            return "comb";
        case StorageKind::Latch:
            return "latch";
        case StorageKind::Flop:
            return "flop";
        case StorageKind::AsyncLoad:
            return "async_load";
        case StorageKind::Unclassified:
            return "unclassified";
    }

    return "unclassified";
}

std::string_view finding_name(Finding f) {
    switch (f) {
        case Finding::UnsynthesizableOp:
            return "unsynthesizable_op";
        case Finding::Suspends:
            return "suspends";
        case Finding::Call:
            return "call";
        case Finding::Fork:
            return "fork";
        case Finding::AmbiguousClock:
            return "ambiguous_clock";
        case Finding::AsyncLoad:
            return "async_load";
        case Finding::FullCaseXSelector:
            return "full_case_x_selector";
        case Finding::FullCasePragmaUnsound:
            return "full_case_pragma_unsound";
        case Finding::UnmodelledJump:
            return "unmodelled_jump";
    }

    return "unknown";
}

} // namespace

std::string sidecar(const ir::Module& module, const Result* result, SynthConfig cfg) {
    const EmittedNames names   = emitted_names(module, cfg);
    const auto         signals = module.signals();

    // Which scope each signal belongs to, so the map can carry the instance path.
    std::vector<uint32_t> scope_of(signals.size(), ~0u);
    const auto            walk = [&](auto&& self, const ir::InstanceScope& sc) -> void {
        for (const ir::Signal g : sc.signals) {
            scope_of[static_cast<uint32_t>(g)] = sc.id;
        }
        for (const ir::InstanceScope& ch : sc.children) {
            self(self, ch);
        }
    };
    for (const ir::InstanceScope& t : module.tops()) {
        walk(walk, t);
    }

    // Classification by signal, when there is one.
    std::vector<const SignalStores*> cls(signals.size(), nullptr);
    if (result != nullptr) {
        for (const ProcessResult& pr : result->processes) {
            for (const SignalStores& e : pr.signals) {
                cls[static_cast<uint32_t>(e.signal)] = &e;
            }
        }
    }

    std::string os;
    os.reserve(256 + 128 * signals.size());
    os += "{\"version\":1,";
    json_field(os, "hierarchy", cfg.hierarchy == Hierarchy::Instances ? "instances" : "flat");
    json_field(os, "target", cfg.target == Target::V2005 ? "v2005" : "sv2017");

    os += "\"instances\":[";
    for (size_t i = 0, n = 0; i < names.scope.size(); ++i) {
        if (names.scope[i].empty()) {
            continue;
        }
        os += n++ != 0 ? ",{" : "{";
        json_field(os, "path", names.scope[i]);
        json_str(os, "module");
        os += ':';
        json_str(os, i < names.mod.size() ? names.mod[i] : std::string_view{});
        os += '}';
    }
    os += "],\"signals\":[";

    for (size_t i = 0, n = 0; i < signals.size(); ++i) {
        os += n++ != 0 ? ",{" : "{";
        // The original hierarchical path, and what it became. Bidirectional: the
        // emitted name is unique within its scope, the path is unique globally.
        json_field(os, "path", signals[i].name);
        json_field(os, "emitted", names.sig[i]);
        const uint32_t sc = scope_of[i];
        if (sc != ~0u && sc < names.scope.size()) {
            json_field(os, "scope", names.scope[sc]);
        }
        const SignalStores* e = cls[i];
        if (e == nullptr) {
            os.pop_back(); // trailing comma
            os += '}';
            continue;
        }
        json_field(os, "kind", kind_name(e->kind));
        if (e->kind == StorageKind::Flop || e->kind == StorageKind::AsyncLoad) {
            json_field(os, "clock", module.signal(e->decomp.clock).name);
            json_field(os, "clock_edge", e->decomp.clock_edge == ir::Edge::Negative ? "negedge" : "posedge");
            os += "\"async\":[";
            for (size_t g = 0; g < e->decomp.async.size(); ++g) {
                const AsyncGroup& ag = e->decomp.async[g];
                os += g != 0 ? ",{" : "{";
                json_field(os, "trigger", module.signal(ag.trigger).name);
                json_field(os, "edge", ag.edge == ir::Edge::Negative ? "negedge" : "posedge");
                os += "\"entries\":";
                put_uint(os, ag.entries.size());
                os += '}';
            }
            os += "],";
            os += "\"async_reset\":";
            os += e->async_reset ? "true," : "false,";
        }
        os += "\"always_enabled\":";
        os += e->decomp.always_enabled ? "true" : "false";
        os += '}';
    }
    os += ']';

    if (result != nullptr) {
        os += ",\"findings\":[";
        for (size_t i = 0; i < result->notes.size(); ++i) {
            const Note& nt = result->notes[i];
            os += i != 0 ? ",{" : "{";
            json_field(os, "kind", finding_name(nt.kind));
            os += "\"process\":";
            put_uint(os, nt.process);
            const auto sg = static_cast<uint32_t>(nt.signal);
            if (sg < signals.size()) {
                os += ',';
                json_field(os, "signal", signals[sg].name, /*comma=*/false);
            }
            os += '}';
        }
        os += ']';
    }
    os += "}\n";

    return os;
}

} // namespace clotho::legalize
