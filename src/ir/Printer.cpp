#include "Printer.h"

#include <algorithm>
#include <sstream>

#include <ankerl/unordered_dense.h>

namespace clotho::ir {

namespace {

// The label the dump uses for a class type, at a mention and at its definition in
// the class table alike. One function for both, so a mention and the body it points
// at can never disagree about the name.
//
// A class prints by NAME and never as an inlined body. Expanding the body at every
// occurrence made the dump grow exponentially in the class count -- a class
// reachable by k paths was printed k times, measured on a strictly acyclic chain at
// 7 KB for 10 classes and 10.7 MB for 22 -- which put `--emit ir` on UVM past any
// size a person can read, and `--emit ir` is the tool for diagnosing a backend
// problem. Naming is also what retires the cycle guard this replaces: render_type
// can no longer re-enter a class body, so there is no cycle to elide and no
// `class^N` back-reference to read. A cycle now shows as a name recurring, which is
// how the source writes it.
//
// The name is the UNQUALIFIED declared name, matching what `%p` prints for a handle
// (lower/SystemTasks.cpp's handle_p_name); a specialization carries its own arguments there
// (`uvm_queue#(uvm_callback)`) and so carries them here. Scope qualification was
// rejected because it would not make the label unique on its own -- one ClassType
// lowers once per top, each Lowerer minting its own nominal Ref -- so the Ref
// qualifier below is needed either way, and `uvm_pkg::` on every mention would be
// paid by every design to disambiguate the designs that need it.
//
// A shared name, and a class the pool has no name for at all, take the Ref:
// `class C#19`, or `class#19` when there is no name.
void render_class_label(const InternPool& pool, Ref type, std::ostream& os) {
    const InternPool::ClassLabel label = pool.class_label(type);
    os << "class";
    if (!label.name.empty()) {
        os << " " << label.name;
    }
    if (label.name.empty() || !label.unique) {
        os << "#" << static_cast<uint32_t>(type);
    }
}

// Render an interned type compactly, e.g. `logic[7:0]`. Free function so both
// the instruction printer and the module signal table can reuse it.
void render_type(const InternPool& pool, Ref type, std::ostream& os) {
    if (type == Ref::Invalid) {
        os << "<?>";
        return;
    }
    const Type& t = std::get<Type>(pool.get(type));
    switch (t.kind) {
        case Type::Kind::Void:
            os << "void";
            break;
        case Type::Kind::Logic:
            os << "logic";
            break;
        case Type::Kind::LogicNeverZ:
            os << "logic(no z)";
            break;
        case Type::Kind::Bit:
            os << "bit";
            break;
        case Type::Kind::Real:
            os << "real";
            break;
        case Type::Kind::ShortReal:
            os << "shortreal";
            break;
        case Type::Kind::PackedArray:
            render_type(pool, t.element, os);
            os << "[" << t.left << ":" << t.right << "]";
            break;
        case Type::Kind::UnpackedArray:
            render_type(pool, t.element, os);
            os << " [" << t.left << ":" << t.right << "]";
            break;
        case Type::Kind::String:
            os << "string";
            break;
        case Type::Kind::Event:
            os << "event";
            break;
        case Type::Kind::VirtualIface:
            os << "virtual interface";
            break;
        case Type::Kind::Struct: {
            const auto fields = pool.struct_fields(t.fields_id);
            os << (t.is_packed ? "struct packed{" : "struct{");
            for (size_t i = 0; i < fields.size(); ++i) {
                if (i != 0) {
                    os << ", ";
                }
                os << pool.field_name(fields[i]) << ":";
                render_type(pool, fields[i].type, os);
            }
            os << "}";
            break;
        }
        case Type::Kind::DynArray:
            render_type(pool, t.element, os);
            os << " []";
            break;
        case Type::Kind::Queue:
            render_type(pool, t.element, os);
            os << " [$]";
            break;
        case Type::Kind::Assoc:
            render_type(pool, t.element, os);
            if (t.right != 0) {
                os << " [*]";
            } else {
                os << " [";
                render_type(pool, static_cast<Ref>(t.fields_id), os);
                os << "]";
            }
            break;
        case Type::Kind::Class:
            render_class_label(pool, type, os);
            break;
    }
}

// Little-endian bytes as one hexadecimal number.
void render_plane(std::span<const uint8_t> bytes, std::ostream& os) {
    static constexpr char digits[] = "0123456789abcdef";
    os << "0x";
    if (bytes.empty()) {
        os << "0";
    }
    for (size_t k = bytes.size(); k-- > 0;) {
        os << digits[bytes[k] >> 4] << digits[bytes[k] & 0xf];
    }
}

// Render an interned constant as `<type> 0x<value plane>`, followed by
// `+xz 0x<unknown plane>` when any bit is unknown.
void render_constant(const InternPool& pool, Ref value, std::ostream& os) {
    const Value& v   = std::get<Value>(pool.get(value));
    const auto   all = pool.bytes(value);
    render_type(pool, v.type, os);

    // A string constant's bytes are its characters, not plane data.
    if (std::get<Type>(pool.get(v.type)).kind == Type::Kind::String) {
        os << " \"";
        for (const uint8_t c : all) {
            os << static_cast<char>(c);
        }
        os << '"';
        return;
    }

    const auto planes      = static_cast<size_t>(pool.layout(v.type).domain);
    const auto plane_bytes = planes ? all.size() / planes : all.size();
    os << " ";
    render_plane({ all.data(), plane_bytes }, os);

    bool unknown = false;
    for (size_t k = plane_bytes; k < all.size(); ++k) {
        unknown |= all[k] != 0;
    }
    if (unknown) {
        os << "+xz ";
        render_plane({ all.data() + plane_bytes, all.size() - plane_bytes }, os);
    }
}

// Stateful walker: holds the IR and output stream and tracks indentation as it
// descends through region bodies.
class Printer {
public:
    Printer(const Ir& ir, std::ostream& os)
      : ir_(ir)
      , os_(os) {}

    void run() {
        for (Index i : ir_.root()) {
            render_inst(i, 0);
        }
    }

private:
    // Emit `depth` levels of two-space indentation.
    void indent(int depth) {
        for (int i = 0; i < depth; ++i) {
            os_ << "  ";
        }
    }

    // Render `%index`.
    void ref(Index i) {
        os_ << "%" << static_cast<uint32_t>(i);
    }

    // Render an interned type compactly, e.g. `logic[7:0]`.
    void render_type(Ref type) {
        clotho::ir::render_type(ir_.pool(), type, os_);
    }

    // Render a `fn<id>` reference. The prefix keeps it apart from `%index`.
    void func(FunctionId f) {
        os_ << "fn" << static_cast<uint32_t>(f);
    }

    void render_constant(Ref value) {
        clotho::ir::render_constant(ir_.pool(), value, os_);
    }

    // The name of an override mark's kind, as the dump shows it.
    static const char* override_name(OverrideKind kind) {
        switch (kind) {
            case OverrideKind::ForceState:
                return "force_state";
            case OverrideKind::AssignState:
                return "assign_state";
            case OverrideKind::SiteState:
                return "site_state";
            case OverrideKind::ForceApply:
                return "force_apply";
            case OverrideKind::AssignApply:
                return "assign_apply";
            case OverrideKind::Resolve:
                return "resolve";
        }
        return "?";
    }

    // Render one instruction (and, for cond / loop, its nested region blocks), then the
    // override mark of a store of a force or a procedural `assign`, on a line of its own.
    void render_inst(Index i, int depth) {
        render_op(i, depth);
        if (const OverrideMark* mark = ir_.override_mark(i)) {
            indent(depth + 1);
            os_ << "; override " << override_name(mark->kind);
            if (mark->state != kNoIndex) {
                os_ << " state=";
                ref(mark->state);
            }
            if (mark->shadow != kNoIndex) {
                os_ << " shadow=";
                ref(mark->shadow);
            }
            os_ << "\n";
        }
    }

    // Render one instruction line (and, for cond / loop, its nested region blocks).
    void render_op(Index i, int depth) {
        indent(depth);
        ref(i);
        os_ << " = " << tag_name(ir_.tag(i)) << "(";

        const Inst::Tag      tag = ir_.tag(i);
        const Inst::Payload& p   = ir_.payload(i);
        // loop / named_block share the Extra payload with concat but render
        // region blocks.
        if (tag == Inst::Tag::NamedBlock) {
            const BlockInfo bi = ir_.extra_data<BlockInfo>(p.extra);
            os_ << "L" << bi.label << (bi.remote != 0 ? ", remote" : "") << ") {\n";
            render_region("body", bi.body, depth);
            indent(depth);
            os_ << "}\n";
            return;
        }
        if (tag == Inst::Tag::Attempt) {
            os_ << ") {\n";
            render_region("body", ir_.extra_data<AttemptInfo>(p.extra).body, depth);
            indent(depth);
            os_ << "}\n";
            return;
        }
        if (tag == Inst::Tag::Loop) {
            const LoopInfo lp = ir_.extra_data<LoopInfo>(p.extra);
            ref(lp.pred);
            os_ << (lp.bottom_test != 0 ? ", bottom test) {\n" : ") {\n");
            render_region("cond", lp.cond, depth);
            render_region("body", lp.body, depth);
            render_region("step", lp.step, depth);
            indent(depth);
            os_ << "}\n";
            return;
        }
        switch (payload_kind(tag)) {
            case Inst::PayloadKind::None:
                break;
            case Inst::PayloadKind::Label:
                os_ << "L" << p.label;
                break;
            case Inst::PayloadKind::Scale:
                os_ << "scale=" << p.scale;
                break;
            case Inst::PayloadKind::Imm:
                os_ << "imm=" << p.imm;
                break;
            case Inst::PayloadKind::Ref:
                // ClassNew's ref is the class *type*, not an interned value.
                if (tag == Inst::Tag::ClassNew || tag == Inst::Tag::ClassNewBare) {
                    render_type(p.ref);
                } else {
                    render_constant(p.ref);
                }
                break;
            case Inst::PayloadKind::Signal:
                os_ << "s" << static_cast<uint32_t>(p.signal);
                break;
            case Inst::PayloadKind::Wait: {
                const auto events = ir_.wait_edges(p.extra);
                for (size_t k = 0; k < events.size(); ++k) {
                    if (k != 0) {
                        os_ << " or ";
                    }
                    const char* edge = events[k].edge == static_cast<uint32_t>(Edge::Positive)   ? "posedge "
                                       : events[k].edge == static_cast<uint32_t>(Edge::Negative) ? "negedge "
                                                                                                 : "";
                    os_ << "@" << edge << "s" << static_cast<uint32_t>(events[k].signal);
                    if (events[k].handle != kNoWaitHandle) {
                        os_ << " handle=";
                        ref(events[k].handle);
                    }
                    if (events[k].inst != kNoWaitHandle) {
                        os_ << " iface=";
                        ref(events[k].inst);
                        if (events[k].inst_nullable != 0) {
                            os_ << " nullable";
                        }
                    }
                }
                break;
            }
            case Inst::PayloadKind::Unary:
                ref(p.unary);
                break;
            case Inst::PayloadKind::Binary:
                ref(p.binary.l);
                os_ << ", ";
                ref(p.binary.r);
                break;
            case Inst::PayloadKind::OpType:
                ref(p.op_type.op);
                os_ << " -> ";
                render_type(p.op_type.type);
                break;
            case Inst::PayloadKind::Arg:
                os_ << "#" << p.arg.position << ": ";
                render_type(p.arg.type);
                break;
            case Inst::PayloadKind::Local:
                os_ << "l" << p.local.index << ": ";
                render_type(p.local.type);
                break;
            case Inst::PayloadKind::Call: {
                const auto ci = ir_.extra_data<CallInfo>(p.extra);
                func(ci.func);
                for (Index a : ir_.region(ci.args)) {
                    os_ << ", ";
                    ref(a);
                }
                break;
            }
            case Inst::PayloadKind::CallVirtual: {
                const auto vci = ir_.extra_data<VirtualCallInfo>(p.extra);
                os_ << "vfn" << static_cast<uint32_t>(vci.func);
                if (vci.via_handle()) {
                    os_ << "@vif" << vci.slot;
                } else if (vci.iface_index == kAnyClass) {
                    os_ << "@any" << vci.slot;
                } else if (vci.via_iface()) {
                    os_ << "@iface" << vci.iface_index;
                } else {
                    os_ << "@slot" << vci.slot;
                }
                os_ << " of ";
                render_type(vci.class_ref);
                for (Index a : ir_.region(vci.args)) {
                    os_ << ", ";
                    ref(a);
                }
                break;
            }
            case Inst::PayloadKind::TaskCall: {
                const auto ti = ir_.extra_data<TaskCallInfo>(p.extra);
                os_ << "task" << static_cast<uint32_t>(ti.func);
                for (Index a : ir_.region(ti.args)) {
                    os_ << ", ";
                    ref(a);
                }
                break;
            }
            case Inst::PayloadKind::Repl:
                ref(p.repl.value);
                os_ << " x" << p.repl.count;
                break;
            case Inst::PayloadKind::Extra: {
                if (tag == Inst::Tag::TestPlusArgs) {
                    const auto info = ir_.extra_data<TestPlusArgsInfo>(p.extra);
                    os_ << '"' << ir_.extra_bytes(info.str, info.str_len) << '"';
                    break;
                }
                // Finish / CaseViol carry a banner-bytes record, not a variadic
                // operand slice — render the banner rather than mis-reading the
                // packed bytes as instruction indices.
                if (tag == Inst::Tag::Finish) {
                    const auto info = ir_.extra_data<FinishInfo>(p.extra);
                    os_ << '"' << ir_.extra_bytes(info.banner, info.banner_len) << "\", " << info.arg;
                    break;
                }
                if (tag == Inst::Tag::CaseViol) {
                    const auto info = ir_.extra_data<CaseViolInfo>(p.extra);
                    os_ << '"' << ir_.extra_bytes(info.banner, info.banner_len) << "\", "
                        << info.kind;
                    break;
                }
                if (tag == Inst::Tag::StrobePend || tag == Inst::Tag::ReactivePend || tag == Inst::Tag::MonitorSet) {
                    const auto info = ir_.extra_data<StrobePendInfo>(p.extra);
                    func(info.func);
                    break;
                }
                if (tag == Inst::Tag::ExpectWait || tag == Inst::Tag::ExpectWaiting) {
                    const auto info = ir_.extra_data<ExpectInfo>(p.extra);
                    os_ << "mon" << info.monitor;
                    break;
                }
                if (tag == Inst::Tag::IfaceRef) {
                    os_ << "scope" << ir_.extra_data<IfaceInst>(p.extra).scope;
                    break;
                }
                if (tag == Inst::Tag::Fork) {
                    render_fork(ir_.extra_data<ForkInfo>(p.extra));
                    break;
                }
                render_record(tag, p.extra, "");
                break;
            }
            case Inst::PayloadKind::Display: {
                const auto info = ir_.extra_data<DisplayInfo>(p.extra);
                os_ << '"' << ir_.extra_bytes(info.fmt, info.fmt_len) << '"';
                for (Index a : ir_.region(info.args)) {
                    os_ << ", ";
                    ref(a);
                }
                render_signs(info.signs);
                if (info.newline == 0) {
                    os_ << ", no newline";
                }
                break;
            }
            case Inst::PayloadKind::FDisplay: {
                const auto info = ir_.extra_data<DisplayInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << ", \"" << ir_.extra_bytes(info.fmt, info.fmt_len) << '"';
                for (Index a : ir_.region(info.args)) {
                    os_ << ", ";
                    ref(a);
                }
                render_signs(info.signs);
                if (info.newline == 0) {
                    os_ << ", no newline";
                }
                break;
            }
            case Inst::PayloadKind::Severity: {
                const auto info = ir_.extra_data<SeverityInfo>(p.extra);
                os_ << "level" << info.level << ", \"" << ir_.extra_bytes(info.banner, info.banner_len) << '"';
                if (info.path != kNoIndex) {
                    os_ << ", ";
                    ref(info.path);
                    os_ << ", \"" << ir_.extra_bytes(info.tail, info.tail_len) << '"';
                }
                os_ << ", \"" << ir_.extra_bytes(info.fmt, info.fmt_len) << '"';
                for (Index a : ir_.region(info.args)) {
                    os_ << ", ";
                    ref(a);
                }
                render_signs(info.signs);
                if (info.defer != 0) {
                    os_ << ", defer=" << info.defer;
                }
                if (info.fault != FaultKind::None) {
                    os_ << ", fault=" << static_cast<uint32_t>(info.fault);
                }
                break;
            }
            case Inst::PayloadKind::Sformat: {
                const auto info = ir_.extra_data<SformatInfo>(p.extra);
                ref(info.dst);
                os_ << ", ";
                if (info.fmt_value != kNoFormatValue) {
                    ref(info.fmt_value);
                } else {
                    os_ << '"' << ir_.extra_bytes(info.fmt, info.fmt_len) << '"';
                }
                for (Index a : ir_.region(info.args)) {
                    os_ << ", ";
                    ref(a);
                }
                render_signs(info.signs);
                if (info.tick_scale.value() != 1) {
                    os_ << ", tick_scale=" << info.tick_scale.value();
                }
                break;
            }
            case Inst::PayloadKind::Sformatf: {
                const auto info = ir_.extra_data<SformatfInfo>(p.extra);
                if (info.fmt_value != kNoFormatValue) {
                    ref(info.fmt_value);
                } else {
                    os_ << '"' << ir_.extra_bytes(info.fmt, info.fmt_len) << '"';
                }
                for (Index a : ir_.region(info.args)) {
                    os_ << ", ";
                    ref(a);
                }
                render_signs(info.signs);
                if (info.tick_scale.value() != 1) {
                    os_ << ", tick_scale=" << info.tick_scale.value();
                }
                break;
            }
            case Inst::PayloadKind::Scanf: {
                const auto info = ir_.extra_data<ScanfInfo>(p.extra);
                ref(info.source);
                os_ << ", \"" << ir_.extra_bytes(info.fmt, info.fmt_len) << '"';
                for (Index a : ir_.region(info.args)) {
                    os_ << ", ";
                    ref(a);
                }
                break;
            }
            case Inst::PayloadKind::OpImm:
                os_ << "op" << p.op_imm.imm << ", ";
                ref(p.op_imm.op);
                break;
            case Inst::PayloadKind::OpMonitor:
                os_ << "op" << p.op_monitor.monitor << ", ";
                ref(p.op_monitor.op);
                break;
            case Inst::PayloadKind::TimeFormat: {
                const auto info = ir_.extra_data<TimeFormatInfo>(p.extra);
                ref(info.units);
                os_ << ", ";
                ref(info.precision);
                os_ << ", ";
                ref(info.min_width);
                if (info.suffix_value != kNoFormatValue) {
                    os_ << ", ";
                    ref(info.suffix_value);
                } else {
                    os_ << ", \"" << ir_.extra_bytes(info.suffix, info.suffix_len) << '"';
                }
                break;
            }
            case Inst::PayloadKind::OpExtra:
                render_op_extra(tag, p, depth);
                return; // cond closes its own line; others fall through below.
        }

        os_ << ")\n";
    }

    // Render the op-plus-extra payloads (select, part_select, cond).
    void render_op_extra(Inst::Tag tag, const Inst::Payload& p, int depth) {
        switch (tag) {
            case Inst::Tag::Select: {
                const Select m = ir_.extra_data<Select>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << " ? ";
                ref(m.a);
                os_ << " : ";
                ref(m.b);
                os_ << ")\n";
                break;
            }
            case Inst::Tag::PartSelect: {
                const PartSelect ps = ir_.extra_data<PartSelect>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << "[" << ps.msb << ":" << ps.lsb << "])\n";
                break;
            }
            case Inst::Tag::IfaceSignal: {
                const IfaceMember m = ir_.extra_data<IfaceMember>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << "->s" << static_cast<uint32_t>(m.signal.rep) << ")\n";
                break;
            }
            case Inst::Tag::Write:
                render_write(ir_.extra_data<WriteInfo>(p.op_extra.extra), p.op_extra.op);
                break;
            case Inst::Tag::AggEq: {
                const AggEqInfo info = ir_.extra_data<AggEqInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << (info.mode == AggEqMode::Case ? " === " : " == ");
                ref(info.rhs);
                os_ << ")\n";
                break;
            }
            case Inst::Tag::ContainerSort: {
                const SortInfo info = ir_.extra_data<SortInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                if (info.keys != kNoIndex) {
                    os_ << ", by ";
                    ref(info.keys);
                }
                os_ << (info.descending != 0 ? ", descending)\n" : ")\n");
                break;
            }
            case Inst::Tag::StrPutc: {
                const StrPutcInfo sp = ir_.extra_data<StrPutcInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << "[";
                ref(sp.index);
                os_ << "] = ";
                ref(sp.ch);
                os_ << ")\n";
                break;
            }
            case Inst::Tag::StrSubstr: {
                const StrSubstrInfo ss = ir_.extra_data<StrSubstrInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << ", ";
                ref(ss.i);
                os_ << ", ";
                ref(ss.j);
                os_ << ")\n";
                break;
            }
            case Inst::Tag::Cond: {
                const Regions regions = ir_.extra_data<Regions>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << (regions.unlikely != 0 ? ", unlikely) {\n" : ") {\n");
                render_region("then", regions.then_, depth);
                render_region("else", regions.else_, depth);
                indent(depth);
                os_ << "}\n";
                break;
            }
            case Inst::Tag::Switch: {
                const SwitchInfo info = ir_.extra_data<SwitchInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << ", sel_width=" << info.sel_width << (info.sel_four != 0 ? ", four_state" : "");
                if (info.pragmas != 0) {
                    os_ << ", pragmas=" << info.pragmas;
                }
                os_ << ") {\n";
                const std::span<const Index> arm_words = ir_.region(info.arms);
                constexpr uint32_t           arm_len   = sizeof(SwitchArm) / sizeof(uint32_t);
                for (uint32_t a = 0; a * arm_len < arm_words.size(); ++a) {
                    const auto arm = ir_.extra_data<SwitchArm>(
                      static_cast<ExtraIndex>(static_cast<uint32_t>(info.arms.start) + a * arm_len));
                    indent(depth + 1);
                    const std::span<const Index> kw = ir_.region(arm.keys);
                    for (size_t k = 0; k + 1 < kw.size(); k += 2) {
                        const uint64_t val =
                          static_cast<uint64_t>(kw[k]) | (static_cast<uint64_t>(kw[k + 1]) << 32);
                        os_ << (k == 0 ? "" : ", ") << val;
                    }
                    os_ << ":\n";
                    render_region("do", arm.body, depth + 1);
                }
                render_region("default", info.default_, depth);
                indent(depth);
                os_ << "}\n";
                break;
            }
            case Inst::Tag::SelectLazy: {
                const SelectLazy sel = ir_.extra_data<SelectLazy>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << ") {\n";
                render_region("then", sel.then_, depth);
                indent(depth + 1);
                os_ << "-> ";
                ref(sel.then_val);
                os_ << "\n";
                render_region("else", sel.else_, depth);
                indent(depth + 1);
                os_ << "-> ";
                ref(sel.else_val);
                os_ << "\n";
                indent(depth);
                os_ << "}\n";
                break;
            }
            case Inst::Tag::ValuePlusArgs: {
                const auto info = ir_.extra_data<ValuePlusArgsInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << ", \"" << ir_.extra_bytes(info.prefix, info.prefix_len) << "%"
                    << static_cast<char>(info.conv) << "\")\n";
                break;
            }
            case Inst::Tag::ClassReset: {
                const auto info = ir_.extra_data<ClassResetInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << ", " << info.first << ", " << info.count << ")\n";
                break;
            }
            case Inst::Tag::RandcNext: {
                const auto info = ir_.extra_data<RandcInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << ", ";
                ref(info.rng);
                os_ << ", " << info.nvals << ")\n";
                break;
            }
            case Inst::Tag::Pow: {
                const auto info = ir_.extra_data<PowInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << ", ";
                ref(info.exp);
                os_ << ", " << (info.base_signed != 0 ? "signed" : "unsigned") << " base, "
                    << (info.exp_signed != 0 ? "signed" : "unsigned") << " exp)\n";
                break;
            }
            case Inst::Tag::InsideSet: {
                const auto info = ir_.extra_data<InsideSetInfo>(p.op_extra.extra);
                ref(p.op_extra.op);
                os_ << " inside {";
                bool first = true;
                for (const Index v : ir_.region(info.values)) {
                    os_ << (first ? "" : ", ");
                    ref(v);
                    first = false;
                }
                const auto ranges = ir_.region(info.ranges);
                for (size_t k = 0; k + 1 < ranges.size(); k += 2) {
                    os_ << (first ? "[" : ", [");
                    ref(ranges[k]);
                    os_ << ":";
                    ref(ranges[k + 1]);
                    os_ << "]";
                    first = false;
                }
                os_ << "}" << (info.ranges_signed != 0 ? " signed" : "") << ")\n";
                break;
            }
            default:
                ref(p.op_extra.op);
                render_record(tag, p.op_extra.extra, ", ");
                os_ << ")\n";
                break;
        }
    }

    // `fork(fn3, fn4, captures [%1], join_none)`: the child bodies, then the handles
    // of the variables they capture, in the order of the children's formals.
    void render_fork(const ForkInfo& info) {
        const char* sep = "";
        for (const FunctionId child : decode_run(ir_.view().extra, info.children)) {
            os_ << sep;
            func(child);
            sep = ", ";
        }
        const auto captures = ir_.region(info.args);
        if (!captures.empty()) {
            os_ << sep << "captures ";
            render_field(info.args);
            sep = ", ";
        }
        os_ << sep
            << (info.kind == ForkKind::Join      ? "join"
                : info.kind == ForkKind::JoinAny ? "join_any"
                                                 : "join_none");
    }

    // The place of a write, what it is given, and what its form adds to `place = value`.
    void render_write(const WriteInfo& info, Index dst) {
        ref(dst);
        os_ << ", ";
        switch (info.source) {
            case WriteSource::Value:
                break;
            case WriteSource::CopyAggregate:
            case WriteSource::CopyContainer:
                os_ << "copy ";
                break;
            case WriteSource::MoveContainer:
                os_ << "move ";
                break;
        }
        ref(info.value);
        if (info.type != Ref::Invalid) {
            os_ << " of ";
            render_type(info.type);
        }
        switch (info.when) {
            case WriteWhen::Now:
                break;
            case WriteWhen::Nba:
                os_ << ", nba";
                break;
            case WriteWhen::NbaAfter:
                os_ << ", after ";
                ref(info.timing);
                break;
            case WriteWhen::NbaOn:
                os_ << ", on ";
                ref(info.timing);
                os_ << " of [";
                render_elements(decode_run(ir_.view().extra, info.triggers));
                os_ << "]";
                break;
            case WriteWhen::Inertial:
                os_ << ", inertial ";
                ref(info.timing);
                break;
        }
        if (info.by == WriteBy::Override) {
            os_ << ", by override";
        }
        os_ << ")\n";
    }

    // The signedness of a format's arguments, when any is signed or a time.
    void render_signs(ExtraRun<uint32_t> signs) {
        const auto words = decode_run(ir_.view().extra, signs);
        if (std::ranges::any_of(words, [](uint32_t w) { return w != 0; })) {
            os_ << ", signs ";
            render_field(signs);
        }
    }

    // Every member of the record `tag`'s payload points at, in the order its `fields`
    // lists them, `lead` first. A run that is itself the record prints its elements.
    void render_record(Inst::Tag tag, ExtraIndex at, const char* lead) {
        with_record(tag, [&]<class R>(std::type_identity<R>) {
            if constexpr (requires { R::fields; }) {
                os_ << lead;
                render_members(ir_.extra_data<R>(at));
            }
        });
        // A bare run's payload is the slice of the run itself.
        if (is_bare_run(tag)) {
            os_ << lead;
            render_elements(decode_run(ir_.view().extra, ir_.extra_data<ExtraRun<Index>>(at)));
        }
    }

    static bool is_bare_run(Inst::Tag tag) {
        bool bare = false;
        with_record(tag, [&]<class R>(std::type_identity<R>) { bare = !requires { R::fields; }; });
        return bare;
    }

    // An ExtraIndex member and the length that follows it are one quoted byte string.
    template<class R>
    void render_members(const R& record) {
        const char* sep  = "";
        bool        text = false;
        ExtraIndex  start{};
        for_each_field(record, [&]<class T>(const T& field) {
            if constexpr (std::is_same_v<T, ExtraIndex>) {
                text  = true;
                start = field;
            } else {
                os_ << sep;
                sep = ", ";
                if constexpr (std::is_same_v<T, uint32_t>) {
                    if (text) {
                        text = false;
                        render_bytes(ir_.extra_bytes(start, field));
                        return;
                    }
                }
                render_field(field);
            }
        });
    }

    void render_bytes(std::string_view bytes) {
        static constexpr char digits[] = "0123456789abcdef";
        os_ << '"';
        for (const char c : bytes) {
            const auto b = static_cast<uint8_t>(c);
            if (b >= 0x20 && b < 0x7f && c != '"' && c != '\\') {
                os_ << c;
            } else {
                os_ << "\\x" << digits[b >> 4] << digits[b & 0xf];
            }
        }
        os_ << '"';
    }

    template<class T>
    void render_elements(std::span<const T> elements) {
        const char* sep = "";
        for (const T& e : elements) {
            os_ << sep;
            sep = ", ";
            if constexpr (requires { T::fields; }) {
                os_ << "{";
                render_members(e);
                os_ << "}";
            } else {
                render_field(e);
            }
        }
    }

    // One record member, spelled by its type.
    template<class T>
    void render_field(const T& field) {
        if constexpr (std::is_same_v<T, Index> || std::is_same_v<T, RegionValue> || std::is_same_v<T, VifValue>) {
            const Index i = field;
            if (i == kNoIndex) {
                os_ << "-";
            } else {
                ref(i);
            }
        } else if constexpr (std::is_same_v<T, FunctionId>) {
            func(field);
        } else if constexpr (std::is_same_v<T, Signal> || std::is_same_v<T, LayoutSignal>) {
            os_ << "s" << static_cast<uint32_t>(static_cast<Signal>(field));
        } else if constexpr (std::is_same_v<T, Ref>) {
            if (field == Ref::Invalid) {
                os_ << "-";
            } else if (std::holds_alternative<Type>(ir_.pool().get(field))) {
                render_type(field);
            } else {
                render_constant(field);
            }
        } else if constexpr (std::is_same_v<T, TickScale>) {
            os_ << field.value();
        } else if constexpr (std::is_enum_v<T> || std::is_integral_v<T>) {
            os_ << static_cast<uint64_t>(field);
        } else if constexpr (requires { typename T::element; }) {
            os_ << "[";
            render_elements(decode_run(ir_.view().extra, field));
            os_ << "]";
        } else {
            static_assert(std::is_same_v<T, ExtraSlice>, "a record member type the dump cannot spell");
            os_ << "{";
            const char* sep = "";
            for (const Index i : ir_.region(field)) {
                os_ << sep;
                sep = ", ";
                ref(i);
            }
            os_ << "}";
        }
    }

    // Render a labelled region body, indented one level under its op.
    void render_region(const char* label, ExtraSlice slice, int depth) {
        indent(depth + 1);
        os_ << label << ":\n";
        for (Index child : ir_.region(slice)) {
            render_inst(child, depth + 2);
        }
    }

    const Ir&     ir_;
    std::ostream& os_;
};

} // namespace

void print(const Ir& ir, std::ostream& os) {
    Printer(ir, os).run();
}

std::string toString(const Ir& ir) {
    std::ostringstream os;
    print(ir, os);

    return os.str();
}

namespace {

const char* direction_name(SignalInfo::Direction dir) {
    switch (dir) {
        case SignalInfo::Direction::Internal:
            return "internal";
        case SignalInfo::Direction::Input:
            return "input";
        case SignalInfo::Direction::Output:
            return "output";
        case SignalInfo::Direction::Inout:
            return "inout";
    }

    return "?";
}

const char* activation_name(Activation a) {
    switch (a) {
        case Activation::PreInit:
            return "preinit";
        case Activation::Preponed:
            return "preponed";
        case Activation::Observed:
            return "observed";
        case Activation::ReNba:
            return "re_nba";
        case Activation::Initial:
            return "initial";
        case Activation::Reactive:
            return "reactive";
        case Activation::Always:
            return "always";
        case Activation::Final:
            return "final";
    }

    return "?";
}

// The class table: one line per class type in the pool, `class <label> {<body>}`,
// its property list expanded exactly ONCE. It is the whole reason a mention can be
// a bare name (render_class_label): every class the design lowered is described
// here, so the dump is linear in the class count instead of exponential in it.
//
// Walked over the pool rather than over what the signals reach, because a class can
// be named from a function local or an instruction operand and never from a signal,
// and because the pool belongs to this Module -- every class in it was lowered for
// this design.
//
// Ref order, which is intern order: a base class precedes anything derived from it
// (lower_class_type interns the base before the class itself), and a class precedes
// the classes only its properties name (its own Ref is interned before its property
// types are lowered), so the table reads outward from the design's roots. A design
// with no classes prints no table, leaving its dump byte-identical to before.
void render_class_table(const InternPool& pool, std::ostream& os) {
    for (size_t i = 0; i < pool.item_count(); ++i) {
        const auto  ref = static_cast<Ref>(i);
        const auto* t   = std::get_if<Type>(&pool.get(ref));
        if (t == nullptr || t->kind != Type::Kind::Class) {
            continue;
        }
        os << "  ";
        render_class_label(pool, ref, os);
        os << " {";
        const auto fields = pool.struct_fields(t->fields_id);
        for (size_t f = 0; f < fields.size(); ++f) {
            if (f != 0) {
                os << ", ";
            }
            os << pool.field_name(fields[f]) << ":";
            render_type(pool, fields[f].type, os);
        }
        os << "}\n";
    }
}

} // namespace

namespace {

// Constant table contents (SignalInfo::const_data) by the signal that printed them.
using ConstantTables = ankerl::unordered_dense::map<uint32_t, size_t>;

const char* dir_name(ArgDir dir) {
    switch (dir) {
        case ArgDir::In:
            return "input";
        case ArgDir::Out:
            return "output";
        case ArgDir::Inout:
            return "inout";
        case ArgDir::Ref:
            return "ref";
    }

    return "?";
}

// `(input bit[31:0], output logic) -> bit, locals [l0: bit]`, then what else the
// declaration says about how the body is called.
void render_signature(const InternPool& pool, const Function& f, std::ostream& os) {
    os << "(";
    for (size_t a = 0; a < f.param_types.size(); ++a) {
        os << (a != 0 ? ", " : "") << (a < f.arg_dirs.size() ? dir_name(f.arg_dirs[a]) : "input") << " ";
        render_type(pool, f.param_types[a], os);
    }
    os << ")";
    if (!f.is_task && f.return_type != Ref::Invalid) {
        os << " -> ";
        render_type(pool, f.return_type, os);
    }
    // The formals are the first locals, listed above.
    if (f.local_types.size() > f.param_types.size()) {
        os << ", locals [";
        for (size_t l = f.param_types.size(); l < f.local_types.size(); ++l) {
            os << (l != f.param_types.size() ? ", " : "") << "l" << l << ": ";
            render_type(pool, f.local_types[l], os);
        }
        os << "]";
    }
    if (f.disable_target != kNoDisableTarget) {
        os << ", disable target " << f.disable_target;
    }
    if (f.is_dpi) {
        os << ", dpi " << f.extern_name << (f.is_pure ? " pure" : "") << (f.dpi_context ? " context" : "");
    }
}

void render_waits(const Process& p, std::ostream& os) {
    for (const WaitEvent& w : p.wait_events) {
        os << " @";
        switch (w.edge) {
            case Edge::Positive:
                os << "posedge ";
                break;
            case Edge::Negative:
                os << "negedge ";
                break;
            case Edge::Any:
                break;
        }
        os << "s" << static_cast<uint32_t>(w.signal);
    }
}

// The signal table's line for signal `index`, up to what only one dump says of it.
// With `tables`, a constant table's contents are printed where it first meets them,
// and named after that.
void render_signal(const InternPool& pool,
                   size_t            index,
                   const SignalInfo& s,
                   ConstantTables*   tables,
                   std::ostream&     os) {
    os << "  s" << index << ": ";
    render_type(pool, s.type, os);
    os << " " << s.name << " (" << direction_name(s.dir) << ")";
    if (s.force.holdable()) {
        os << " held by s" << static_cast<uint32_t>(s.force.force_site);
        if (s.force.assign_site != kNoSignal) {
            os << ", s" << static_cast<uint32_t>(s.force.assign_site);
        }
        if (s.force.releases != kNoSignal) {
            os << " released by s" << static_cast<uint32_t>(s.force.releases);
        }
        if (s.force.by_name_only) {
            os << " by name";
        }
    }
    if (s.const_data != Ref::Invalid && tables != nullptr) {
        const auto [first, added] = tables->try_emplace(static_cast<uint32_t>(s.const_data), index);
        if (added) {
            os << " = ";
            render_constant(pool, s.const_data, os);
        } else {
            os << " = table of s" << first->second;
        }
    }
}

void render_function_header(const InternPool& pool, size_t index, const Function& f, std::ostream& os) {
    os << "fn" << index << " " << (f.is_fork_child ? "fork child" : f.is_task ? "task" : "function") << " " << f.name;
    render_signature(pool, f, os);
}

void print_body(const Ir& ir, std::ostream& os) {
    // A DPI import, or a slot a failed lowering left empty, has no body.
    if (ir.inst_count() != 0) {
        print(ir, os);
    }
}

} // namespace

void print_module(const Module& m, std::ostream& os, const LocResolver& resolve) {
    // Appends " at <file:line:col>" when a resolver is set and the location is
    // real. Compiler-synthesized entities carry SourceLoc{0} and print nothing.
    const auto at = [&](SourceLoc l) {
        if (resolve && l != SourceLoc{ 0 }) {
            os << " at " << resolve(SourceSpan{ l, SourceLoc{ 0 } }).where;
        }
    };

    os << "module " << m.name << "\n";
    render_class_table(m.pool, os);

    const auto     signals = m.signals();
    ConstantTables tables;
    for (size_t i = 0; i < signals.size(); ++i) {
        const SignalInfo& s = signals[i];
        render_signal(m.pool, i, s, &tables, os);
        at(s.loc);
        os << "\n";
    }

    const auto processes = m.processes();
    for (size_t i = 0; i < processes.size(); ++i) {
        const Process& p = processes[i];
        os << "process[" << i << "] " << activation_name(p.activation);
        render_waits(p, os);
        at(p.span.start);
        os << "\n";
        print(p.ir, os);
    }

    // Every function, task, method and fork child, in FunctionId order: the order
    // the `fn<id>` references count in.
    for (size_t i = 0; i < m.function_count(); ++i) {
        const Function& f = m.function(static_cast<FunctionId>(i));
        render_function_header(m.pool, i, f, os);
        at(f.span.start);
        os << "\n";
        print_body(f.ir, os);
    }

    // What a virtual call dispatches to.
    for (const ClassDesc& cd : m.class_descs()) {
        if (cd.slots.empty()) {
            continue;
        }
        os << "vtable ";
        render_class_label(m.pool, cd.class_ref, os);
        for (const FunctionId f : cd.slots) {
            os << " fn" << static_cast<uint32_t>(f);
        }
        for (const IfaceTable& t : cd.ifaces) {
            os << ", iface" << t.iface;
            for (const FunctionId f : t.methods) {
                os << " fn" << static_cast<uint32_t>(f);
            }
        }
        os << "\n";
    }
}

std::string toString(const Module& m) {
    std::ostringstream os;
    print_module(m, os);

    return os.str();
}

namespace {

void render_ref(const InstanceRef& r, std::ostream& os) {
    switch (r.base) {
        case InstanceRef::Base::Up:
            os << "up" << r.index;
            break;
        case InstanceRef::Base::Root:
            os << "root" << r.index;
            break;
        case InstanceRef::Base::Port:
            os << "port" << r.index;
            break;
    }
    for (const uint32_t s : r.slots) {
        os << ".c" << s;
    }
}

} // namespace

void print_unit(const Design& d, UnitId id, std::ostream& os) {
    const Unit&       u    = d.unit(id);
    const InternPool& pool = *d.pool;
    os << "unit " << u.def_name << (u.kind == UnitKind::Module ? "" : " (static)") << "\n";
    for (const BoundPort& b : u.bound_ports) {
        os << "  bound " << b.name << (b.kind == BoundPort::Kind::Signal ? " signal" : " instance") << "\n";
    }
    for (size_t i = 0; i < u.imports.size(); ++i) {
        const Import& imp = u.imports[i];
        os << "  i" << i << ": ";
        switch (imp.kind) {
            case Import::Kind::Port:
                os << "port " << imp.port;
                break;
            case Import::Kind::Member:
                os << "member ";
                render_ref(imp.inst, os);
                os << " '" << imp.member << "'";
                break;
            case Import::Kind::Representative:
                os << "representative " << d.unit(imp.unit).def_name << " '" << imp.member << "'";
                break;
        }
        os << "\n";
    }
    for (size_t i = 0; i < u.inst_refs.size(); ++i) {
        os << "  r" << i << ": ";
        render_ref(u.inst_refs[i], os);
        os << "\n";
    }
    for (const ChildSlot& c : u.children) {
        os << "  child " << c.name << ": " << d.unit(c.unit).def_name << " at " << c.process_pos;
        for (const uint32_t b : c.bindings) {
            os << " " << b;
        }
        os << "\n";
    }
    ConstantTables tables;
    for (size_t i = 0; i < u.signals.size(); ++i) {
        const UnitSignal& s = u.signals[i];
        // An import names another unit's table, which that unit's dump holds.
        render_signal(pool, i, s.info, s.import == kLocal ? &tables : nullptr, os);
        if (s.import != kLocal) {
            os << " extern i" << s.import;
        } else if (!s.scoped) {
            os << " unscoped";
        }
        if (s.alias != kLocal) {
            os << " alias s" << s.alias;
        }
        os << "\n";
    }
    for (size_t i = 0; i < u.disable_targets.size(); ++i) {
        const UnitDisableTarget& t = u.disable_targets[i];
        os << "  t" << i << ": " << (t.is_task ? "task " : "block ") << t.name;
        if (t.import != kLocal) {
            os << " extern i" << t.import;
        } else if (t.flush_proc != Module::no_flush_proc) {
            os << " flushes process[" << t.flush_proc << "]";
        }
        os << "\n";
    }
    for (size_t i = 0; i < u.monitors.size(); ++i) {
        os << "  monitor " << i << ": clock s" << static_cast<uint32_t>(u.monitors[i].clock) << " "
           << u.monitors[i].banner << "\n";
    }
    for (size_t i = 0; i < u.cover_types.size(); ++i) {
        const UnitCoverType& t = u.cover_types[i];
        os << "  covergroup " << i << ": " << t.type.name;
        if (!t.name.empty()) {
            os << " '" << t.name << "'";
        }
        if (t.import != kLocal) {
            os << " extern i" << t.import;
        }
        os << "\n";
    }
    for (size_t i = 0; i < u.functions.size(); ++i) {
        const UnitFunction& f = u.functions[i];
        render_function_header(pool, i, f.fn, os);
        if (!f.name.empty()) {
            os << " '" << f.name << "'";
        }
        if (f.import != kLocal) {
            os << " extern i" << f.import << "\n";
            continue;
        }
        os << "\n";
        print_body(f.fn.ir, os);
    }
    for (size_t i = 0; i < u.processes.size(); ++i) {
        const Process& p = u.processes[i];
        os << "process[" << i << "] " << activation_name(p.activation);
        render_waits(p, os);
        os << "\n";
        print(p.ir, os);
    }
}

} // namespace clotho::ir
