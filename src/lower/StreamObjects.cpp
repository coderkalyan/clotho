// Class handles in streams (LRM 11.4.14.1): what a stream takes from or gives an object.
//
// The members of an object depend on its class, which can extend the class of the handle, so each
// class has functions that walk the members it declares, after those of its base class. A stream
// calls a dispatcher, which picks the function of the class of the object. A bit-stream cast goes
// by the class of the handle (docs/LRM_NOTES.md) and calls its function.
//
// Only a class that a stream can reach has these functions: one that extends or implements
// the class of an operand, or of a handle in an object that a stream can reach. The classes of a
// design are known when all of it is lowered, so the bodies are built then (build_object_streams).
//
// An unpack writes no object before every range is evaluated. Where a range can read an object that is an operand
// before it, the objects of the statement are copied. In a copy each handle refers to the copy of its object, so the
// functions that measure and fill objects work on copies as they are. The range finds the copy of an object
// (StreamReads.cpp), and at the end the members of the copies are stored in the objects.

#include "lower/Lowerer.h"

#include <slang/ast/Bitstream.h>

#include <algorithm>
#include <ranges>

namespace clotho::lower {

using slang::ast::Bitstream;
using ObjectOp = ObjectStreams::Op;

namespace {

// More objects one inside the other than this are taken for a cycle, whose stream is undefined
// (LRM 11.4.14.1). The functions nest as the objects do, so this also bounds the stack that a stream takes.
constexpr uint64_t kMaxNesting = 4096;

// The formals of every function: `this`, what called it, another object, and the variables its op works on. The
// other object is the one whose constructor the stream is in or null, and for an op on a copy that copy.
constexpr uint32_t kScopeLocal = 1;
constexpr uint32_t kDepthLocal = 2;
constexpr uint32_t kOtherLocal = 3;
constexpr uint32_t kFirstRef   = 4;

constexpr std::string_view op_name(ObjectOp op) {
    switch (op) {
        case ObjectOp::Put:
            return ".stream.put";
        case ObjectOp::Measure:
            return ".stream.measure";
        case ObjectOp::Fill:
            return ".stream.fill";
        case ObjectOp::Copy:
            return ".stream.copy";
        case ObjectOp::Store:
            return ".stream.store";
        case ObjectOp::ReadRef:
            return ".stream.read_ref";
        case ObjectOp::WriteRef:
            return ".stream.write_ref";
    }
    return "";
}

// The properties of an object that `cls` declares, those of its base class aside.
auto streamed_properties(const slang::ast::ClassType& cls) {
    return cls.membersOfType<ClassPropertySymbol>() | std::views::filter(&Bitstream::isDeclaredProperty);
}

// What the classes have in common that a handle of `cls` can refer to objects of. Each instance of an interface has its
// own version of a class that the interface declares, and so has a virtual interface, whose handles refer to objects of
// the others. This gives the declaration there, and otherwise the class.
const void* class_family(const slang::ast::ClassType& cls) {
    for (const Scope* scope = cls.getParentScope(); scope != nullptr; scope = scope->asSymbol().getParentScope()) {
        if (const auto* body = scope->asSymbol().as_if<InstanceBodySymbol>()) {
            return body->getDefinition().definitionKind == slang::ast::DefinitionKind::Interface
                     ? static_cast<const void*>(cls.getSyntax())
                     : &cls;
        }
    }
    return &cls;
}

// The classes of `std` hold no members of the design.
bool is_std_class(const slang::ast::ClassType& cls) {
    const Scope* parent = cls.getParentScope();
    return parent != nullptr && parent->asSymbol().kind == SymbolKind::Package && parent->asSymbol().name == "std";
}

} // namespace

// The constructor that the code being lowered is in, or null. A `fork` block that reads `this` has the variable of the
// method around it.
const SubroutineSymbol* Lowerer::constructor_here() const {
    if (fn_ctx_ == nullptr || fn_ctx_->this_var == nullptr) {
        return nullptr;
    }
    const auto& sub = fn_ctx_->this_var->getParentScope()->asSymbol().as<SubroutineSymbol>();
    return sub.flags.has(MethodFlags::Constructor) ? &sub : nullptr;
}

// The number of the place where the stream being lowered is written, which decides what it can do with the
// members of an object: its class, or the constructor it is in (LRM 8.18, 8.19). It is 0 outside of
// all classes, and otherwise one more than the index in ObjectStreams::scopes.
uint32_t Lowerer::stream_scope() {
    assert(stream_written_in_ != nullptr && "a stream or bit count of an object says where it is written");
    const Scope* scope = Bitstream::findConstructor(*stream_written_in_);
    if (scope == nullptr) {
        scope = stream_written_in_;
        while (scope != nullptr && scope->asSymbol().kind != SymbolKind::ClassType) {
            scope = scope->asSymbol().getParentScope();
        }
    }
    if (scope == nullptr) {
        return 0;
    }
    std::vector<const Scope*>& scopes = object_streams_->scopes;
    const auto                 it     = std::ranges::find(scopes, scope);
    if (it != scopes.end()) {
        return static_cast<uint32_t>(it - scopes.begin()) + 1;
    }
    scopes.push_back(scope);
    return static_cast<uint32_t>(scopes.size());
}

// Applies `op` to the object that the handle in `lv`, of class `cls`, refers to. A null handle has
// no members. `refs` are the variables of the op, in the order of object_op_types.
void Lowerer::emit_object_op(ObjectOp                     op,
                             ir::Place                    lv,
                             const slang::ast::ClassType& cls,
                             std::span<const ir::Place>   refs,
                             ObjectWalk                   objects,
                             hir::Builder&                b,
                             ir::SourceLoc                l) {
    using T = hir::Inst::Tag;
    if (is_std_class(cls)) {
        return;
    }
    const ir::Ref   u32    = make_int_type(32, false);
    const ir::Index handle = b.load(lv, l);
    const ir::Index object =
      b.binary(T::Ne, b.convert(handle, make_int_type(64, false), false, l), int_const(0, 64, b, l), l);
    const bool hidden = Bitstream::findHiddenProperty(cls, nullptr) != nullptr;
    const auto call   = [&] {
        const bool      nested = objects.nested;
        const ir::Index depth = nested
                                  ? b.binary(T::Add, b.load(b.local(kDepthLocal, u32, l), l), int_const(1, 32, b, l), l)
                                  : int_const(0, 32, b, l);
        const ir::Index scope = nested ? b.load(b.local(kScopeLocal, u32, l), l)
                                       : int_const(objects.by_handle ? 0 : stream_scope(), 32, b, l);
        ir::Index       made  = int_const(0, 64, b, l);
        if (nested) {
            made = b.load(b.local(kOtherLocal, make_int_type(64, false), l), l);
        } else if (constructor_here() != nullptr) {
            made = b.convert(this_handle(b, l), make_int_type(64, false), false, l);
            if (default_scope_.copies) {
                const ir::Index copy = find_copy(made, *default_scope_.copies, l, b);
                made                 = b.select(b.binary(T::Ne, copy, int_const(0, 64, b, l), l), copy, made, l);
            }
        }
        std::vector<ir::Operand> args{ handle, scope, depth, made };
        args.insert(args.end(), refs.begin(), refs.end());
        const ir::FunctionId callee = objects.by_handle ? object_function(cls, { .op = op, .by_handle = true })
                                                        : object_dispatcher({ .op = op }, cls);
        if (!nested) {
            b.call(callee, args, l);
            return;
        }
        b.open_region();
        b.call(callee, args, l);
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        report_object(op,
                      ir::Severity::Fatal,
                      "a stream takes more than 4096 objects one inside the other, which is a cycle of handles or a "
                      "longer list than Clotho supports (LRM 11.4.14.1)",
                      b,
                      l);
        const ir::ExtraSlice else_r = b.close_region();
        b.cond(b.binary(T::ULt, depth, int_const(kMaxNesting, 32, b, l), l), then_r, else_r, l);
    };
    const auto refuse = [&] {
        report_object(
          op,
          ir::Severity::Error,
          "a handle of class '" + std::string(cls.name) +
            "' is not streamed, because it has members that are not accessible here (LRM 11.4.14.1, 6.24.3)",
          b,
          l);
    };
    const ir::Index applies = op == ObjectOp::Copy // each object once
                                ? b.binary(T::Band,
                                           object,
                                           b.binary(T::Eq,
                                                    find_object(handle, refs[0], int_const(0, 64, b, l), false, b, l),
                                                    int_const(0, 64, b, l),
                                                    l),
                                           l)
                                : object;
    emit_when(applies, b, l, [&] {
        if (!hidden || objects.checked || objects.by_handle) {
            call(); // slang rejects a cast of what has them (LRM 6.24.3), and `$bits` counts them
        } else if (!objects.nested) {
            if (Bitstream::findHiddenProperty(cls, stream_written_in_) == nullptr) {
                call();
            } else {
                refuse();
            }
        } else if (std::ranges::none_of(object_streams_->scopes, [&](const Scope* from) {
                       return Bitstream::findHiddenProperty(cls, from) == nullptr;
                   })) {
            // Every body that has a stream is built, so no other place can follow.
            refuse();
        } else {
            const std::array<ir::Operand, 1> args{ b.load(b.local(kScopeLocal, u32, l), l) };
            const ir::Index                  may = ir::as_value(b.call(object_access(cls), args, l));
            b.open_region();
            call();
            const ir::ExtraSlice then_r = b.close_region();
            b.open_region();
            refuse();
            const ir::ExtraSlice else_r = b.close_region();
            b.cond(may, then_r, else_r, l);
        }
    });
}

// Reports what a stream finds in an object, once per stream: where the stream is built or its bits
// are stored.
void Lowerer::report_object(ObjectOp         op,
                            ir::Severity     severity,
                            std::string_view what,
                            hir::Builder&    b,
                            ir::SourceLoc    l) {
    if (op != ObjectOp::Put && op != ObjectOp::Fill && severity != ir::Severity::Fatal) {
        return;
    }
    const std::string banner = banner_at(cur_range_.start());
    emit_report(b, static_cast<uint32_t>(severity), banner, what, {}, l);
    if (severity == ir::Severity::Fatal) {
        b.finish(banner + "stream", 1, l);
    }
}

// Reports a member of an object whose type cannot be streamed, which the stream leaves out.
void Lowerer::report_unstreamed(ObjectOp op, const slang::ast::Type& type, hir::Builder& b, ir::SourceLoc l) {
    report_object(op,
                  ir::Severity::Error,
                  "a member of type '" + type.toString() + "' cannot be streamed and is left out (LRM 11.4.14.1)",
                  b,
                  l);
}

// A class that `t` holds a handle of.
const slang::ast::ClassType& Lowerer::class_in(const slang::ast::Type& t) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (ct.isUnpackedArray()) {
        return class_in(*ct.getArrayElementType());
    }
    if (ct.isUnpackedStruct()) {
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            if (stream_shape(f->getType()).objects) {
                return class_in(f->getType());
            }
        }
    }
    return ct.as<slang::ast::ClassType>();
}

// Calls `use` with the place and class of every handle in what `lv` holds, in stream order.
template<typename Use>
void Lowerer::for_each_handle(ir::Place               lv,
                              ir::Ref                 ty,
                              const slang::ast::Type& t,
                              hir::Builder&           b,
                              ir::SourceLoc           l,
                              const Use&              use) {
    const slang::ast::Type& ct = t.getCanonicalType();
    if (!stream_shape(ct).objects) {
        return;
    }
    if (ct.isClass()) {
        use(lv, ct.as<slang::ast::ClassType>());
        return;
    }
    const ir::Type it = std::get<ir::Type>(module_.pool.get(ty));
    if (ct.isUnpackedStruct()) {
        const auto fields = module_.pool.struct_fields(it.fields_id);
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            const ir::Place member = b.member_select(lv, f->fieldIndex, ty, l);
            for_each_handle(member, fields[f->fieldIndex].type, f->getType(), b, l, use);
        }
        return;
    }
    const auto each = [&](ir::Place elem) { for_each_handle(elem, it.element, *ct.getArrayElementType(), b, l, use); };
    if (it.kind == ir::Type::Kind::Assoc) {
        emit_entry_loop(lv, ty, b, l, each);
    } else {
        emit_elem_loop(lv, ty, b, l, each);
    }
}

// The copy of the object `handle` in `copies`, if its number is `from` or higher, or with `back` the object that
// `handle` is a copy of. 0 if there is none.
ir::Index Lowerer::find_object(ir::Index     handle,
                               ir::Place     copies,
                               ir::Index     from,
                               bool          back,
                               hir::Builder& b,
                               ir::SourceLoc l) {
    if (!object_streams_->find) {
        object_streams_->find = module_.reserve_function(make_int_type(64, false));
        const ir::Owner glue{ .kind = ir::Owner::Kind::Glue };
        record_function(*object_streams_->find, glue, unique_import_name(glue, "$object.stream.find", ""));
    }
    const std::array<ir::Operand, 4> args{
        b.convert(handle, make_int_type(64, false), false, l), copies, from, int_const(back ? 1 : 0, 1, b, l)
    };
    return ir::as_value(b.call(*object_streams_->find, args, l));
}

ir::Index Lowerer::find_copy(ir::Index handle, const ObjectCopies& copies, ir::SourceLoc l, hir::Builder& b) {
    return find_object(handle, copies.table, int_const(0, 64, b, l), /*back=*/false, b, l);
}

void Lowerer::build_object_find() {
    using T                   = hir::Inst::Tag;
    const ir::Ref       u64   = make_int_type(64, false);
    const ir::Ref       bit1  = make_int_type(1, false);
    const ir::Ref       table = object_streams_->copies;
    const ir::SourceLoc l{};
    MethodFrame         frame(*this, u64, { table, u64, bit1 });
    hir::Builder        b(module_, this);
    const ir::Index     wanted = b.load(b.local(0, u64, l), l);
    const CopyTable     copies = copy_table(b.local(1, table, l), b, l);
    const ir::Index     from   = b.load(b.local(2, u64, l), l);
    const ir::Index     back   = b.convert(b.load(b.local(3, bit1, l), l), u64, false, l);
    const ir::Index     known  = b.assoc_exists(copies.numbers, wanted, copies.numbers_type, l);
    emit_when(b.binary(T::Ne, known, int_const(0, 32, b, l), l), b, l, [&] {
        const ir::Index one    = int_const(1, 64, b, l);
        const ir::Index number = b.load(b.assoc_select(copies.numbers, wanted, copies.numbers_type, l), l);
        const ir::Index side   = b.binary(T::Eq, b.binary(T::Band, number, one, l), back, l);
        const ir::Index late   = b.binary(T::UGe, b.binary(T::UDiv, number, int_const(2, 64, b, l), l), from, l);
        emit_when(b.binary(T::Band, side, late, l), b, l, [&] {
            const ir::Index other = b.convert(b.binary(T::Bxor, number, one, l), make_int_type(32, false), false, l);
            b.ret(b.convert(b.load(b.elem_select(copies.list, other, copies.list_type, l), l), u64, false, l), l);
        });
    });
    b.ret(int_const(0, 64, b, l), l);
    module_.set_function(*object_streams_->find,
                         ir::Function{ .name        = "$object.stream.find",
                                       .return_type = u64,
                                       .param_types = { u64, table, u64, bit1 },
                                       .arg_dirs = { ir::ArgDir::In, ir::ArgDir::Ref, ir::ArgDir::In, ir::ArgDir::In },
                                       .ir       = b.finish(),
                                       .local_types = std::move(frame.ctx.local_types) });
}

Lowerer::CopyTable Lowerer::copy_table(ir::Place table, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref type   = object_streams_->copies;
    const auto    fields = module_.pool.struct_fields(std::get<ir::Type>(module_.pool.get(type)).fields_id);
    return { .list         = b.member_select(table, 0, type, l),
             .list_type    = fields[0].type,
             .numbers      = b.member_select(table, 1, type, l),
             .numbers_type = fields[1].type };
}

// Adds an object and its copy, `made`, to `table`.
void Lowerer::add_copy(ir::Place table, ir::Index object, ir::Index made, hir::Builder& b, ir::SourceLoc l) {
    const ir::Ref   u64    = make_int_type(64, false);
    const CopyTable copies = copy_table(table, b, l);
    for (const ir::Index handle : { object, made }) {
        const ir::Index number = b.convert(b.container_size(copies.list, l), u64, false, l);
        const ir::Index key    = b.convert(handle, u64, false, l);
        b.assign(b.assoc_select(copies.numbers, key, copies.numbers_type, l), number, l);
        b.queue_push(copies.list, handle, /*front=*/false, copies.list_type, l);
    }
}

// Copies the objects that the handles in `lv`, a temporary or a copy, refer to and that have no copy yet, and makes
// the handles refer to the copies.
void Lowerer::link_objects(ir::Place               lv,
                           ir::Ref                 ty,
                           const slang::ast::Type& t,
                           ir::Place               copies,
                           ObjectWalk              objects,
                           hir::Builder&           b,
                           ir::SourceLoc           l) {
    for_each_handle(lv, ty, t, b, l, [&](ir::Place handle, const slang::ast::ClassType& cls) {
        emit_object_op(ObjectOp::Copy, handle, cls, std::span(&copies, 1), objects, b, l);
        relink(handle, copies, /*back=*/false, b, l);
    });
}

// Makes the handles in `lv` that refer to copies refer to the objects again.
void Lowerer::unlink_objects(ir::Place               lv,
                             ir::Ref                 ty,
                             const slang::ast::Type& t,
                             ir::Place               copies,
                             hir::Builder&           b,
                             ir::SourceLoc           l) {
    for_each_handle(lv, ty, t, b, l, [&](ir::Place handle, const slang::ast::ClassType&) {
        relink(handle, copies, /*back=*/true, b, l);
    });
}

void Lowerer::relink(ir::Place handle, ir::Place copies, bool back, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index zero  = int_const(0, 64, b, l);
    const ir::Index other = find_object(b.load(handle, l), copies, zero, back, b, l);
    emit_when(b.binary(hir::Inst::Tag::Ne, other, zero, l), b, l, [&] {
        b.assign(handle, b.convert(other, type_of_place(handle, b), false, l), l);
    });
}

// Calls the function of `op`, one on a copy, for each object in `copies` from number `from` on.
void Lowerer::emit_on_copies(ObjectStreams::Kind        kind,
                             const ObjectCopies&        copies,
                             std::span<const ir::Place> refs,
                             ir::Index                  from,
                             hir::Builder&              b,
                             ir::SourceLoc              l) {
    using T                     = hir::Inst::Tag;
    const CopyTable      table  = copy_table(copies.table, b, l);
    const ir::Ref        u64    = make_int_type(64, false);
    const ir::Ref        i32    = make_int_type(32, false);
    const ir::FunctionId callee = object_dispatcher(kind, *copies.cls);
    const ir::Index      count  = b.binary(T::Sub, count_copies(copies, b, l), from, l);
    emit_count_loop(count, b, l, [&](ir::Index k) {
        const ir::Index first = b.binary(T::Mul, b.binary(T::Add, from, k, l), int_const(2, 64, b, l), l);
        const auto      at    = [&](uint64_t side) {
            const ir::Index index = b.convert(b.binary(T::Add, first, int_const(side, 64, b, l), l), i32, false, l);
            return b.load(b.elem_select(table.list, index, table.list_type, l), l);
        };
        std::vector<ir::Operand> args{
            at(0), int_const(0, 32, b, l), int_const(0, 32, b, l), b.convert(at(1), u64, false, l)
        };
        args.insert(args.end(), refs.begin(), refs.end());
        b.call(callee, args, l);
    });
}

ir::Index Lowerer::count_copies(const ObjectCopies& copies, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index size =
      b.convert(b.container_size(copy_table(copies.table, b, l).list, l), make_int_type(64, false), false, l);
    return b.binary(hir::Inst::Tag::UDiv, size, int_const(2, 64, b, l), l);
}

// Assigns what a stream has written of `from`, a variable of the type `t`, to `to`. Handles, and what cannot be
// streamed, are left alone.
void Lowerer::store_written(ir::Place               to,
                            ir::Place               from,
                            ir::Ref                 ty,
                            const slang::ast::Type& t,
                            hir::Builder&           b,
                            ir::SourceLoc           l,
                            WriteWhen               when) {
    const StreamShape shape = stream_shape(t);
    if (!shape.written) {
        return;
    }
    const slang::ast::Type& ct = t.getCanonicalType();
    const ir::Type          it = std::get<ir::Type>(module_.pool.get(ty));
    if ((shape.objects || shape.skipped) && ct.isUnpackedStruct()) {
        const auto fields = module_.pool.struct_fields(it.fields_id);
        for (const FieldSymbol* f : ct.as<slang::ast::UnpackedStructType>().fields) {
            store_written(b.member_select(to, f->fieldIndex, ty, l),
                          b.member_select(from, f->fieldIndex, ty, l),
                          fields[f->fieldIndex].type,
                          f->getType(),
                          b,
                          l,
                          when);
        }
    } else if ((shape.objects || shape.skipped) && ct.isUnpackedArray() && ct.hasFixedRange()) {
        emit_elem_loop(to, ty, b, l, [&](ir::Place elem) {
            store_written(elem, b.select_again(elem, from, l), it.element, *ct.getArrayElementType(), b, l, when);
        });
    } else if (ct.isAssociativeArray()) {
        // The entries stay where they are, since a `ref` can refer to one, unless they have become others.
        const TempCell  same = make_temp_cell(make_int_type(1, false), "stream_same_entries");
        const ir::Index size = b.binary(hir::Inst::Tag::Eq, b.container_size(to, l), b.container_size(from, l), l);
        same.set(size, b, l);
        const auto each = [&](const auto& use) {
            emit_entry_loop(to, ty, b, l, [&](ir::Place entry) { use(entry, b.select_again(entry, from, l)); });
        };
        each([&](ir::Place, ir::Place other) {
            const ir::Index at = b.find_place(other, other, /*elements=*/false, l); // no entry has no address
            emit_when(b.binary(hir::Inst::Tag::Ne, at, int_const(0, 64, b, l), l), b, l, [&] {
                same.set(int_const(0, 1, b, l), b, l);
            });
        });
        b.open_region();
        each([&](ir::Place entry, ir::Place other) {
            store_written(entry, other, it.element, *ct.getArrayElementType(), b, l, when);
        });
        const ir::ExtraSlice then_r = b.close_region();
        b.open_region();
        emit_agg_copy(to, from, ty, b, l, when);
        const ir::ExtraSlice else_r = b.close_region();
        b.cond(same.get(b, l), then_r, else_r, l);
    } else {
        emit_agg_copy(to, from, ty, b, l, when);
    }
}

// The types of the variables that `op` works on.
std::vector<ir::Ref> Lowerer::object_op_types(ObjectStreams::Kind kind) {
    const ir::Ref u64 = make_int_type(64, false);
    switch (kind.op) {
        case ObjectOp::Put:
            return {};
        case ObjectOp::Measure: {
            std::vector<ir::Ref> types;
            for (const SizeCell& c : kSizeCells) {
                types.push_back(make_int_type(c.bits, false));
            }
            return types;
        }
        case ObjectOp::Fill:
            return { u64, u64 }; // StreamCursor: at, rest
        case ObjectOp::Copy:
        case ObjectOp::Store:
            return { object_streams_->copies };
        case ObjectOp::ReadRef:
        case ObjectOp::WriteRef:
            return { kind.type, kind.type }; // the reference, and the value of what it refers to
    }
    return {};
}

// The type of ObjectCopies::table, for objects of any class.
ir::Ref Lowerer::object_copies_type(ir::Ref any_class) {
    if (object_streams_->copies == ir::Ref::Invalid) {
        const ir::Ref u64 = make_int_type(64, false);
        ir::Type      list;
        list.kind    = ir::Type::Kind::Queue;
        list.element = any_class;
        ir::Type numbers;
        numbers.kind      = ir::Type::Kind::Assoc;
        numbers.element   = u64;
        numbers.right     = 1; // any key, as 64 bits
        numbers.fields_id = static_cast<uint32_t>(u64);
        std::vector<ir::FieldRow> fields;
        fields.push_back({ "list", module_.pool.put(ir::Item{ list }), 0, false });
        fields.push_back({ "numbers", module_.pool.put(ir::Item{ numbers }), 1, false });
        ir::Type table;
        table.kind              = ir::Type::Kind::Struct;
        table.element           = module_.pool.void_type;
        table.fields_id         = module_.pool.intern_struct_fields(std::move(fields));
        object_streams_->copies = module_.pool.put(ir::Item{ table });
    }
    return object_streams_->copies;
}

// The function that picks the one of the class of an object for `kind`, called on a handle of `cls`.
ir::FunctionId Lowerer::object_dispatcher(ObjectStreams::Kind kind, const slang::ast::ClassType& cls) {
    ObjectStreams::Dispatcher& d = object_streams_->dispatchers[kind];
    d.roots.insert(class_family(cls));
    if (!d.id) {
        d.id        = module_.reserve_function(module_.pool.void_type);
        d.any_class = lower_class_type(cls);
        const ir::Owner glue{ .kind = ir::Owner::Kind::Glue };
        record_function(*d.id, glue, unique_import_name(glue, "$object" + std::string(op_name(kind.op)), ""));
    }
    return *d.id;
}

// The function of `cls` for `kind`.
ir::FunctionId Lowerer::object_function(const slang::ast::ClassType& cls, ObjectStreams::Kind kind) {
    const auto [it, inserted] = object_streams_->functions.try_emplace({ &cls, kind });
    if (inserted) {
        const ir::Ref ref = lower_class_type(cls);
        it->second        = module_.reserve_function(module_.pool.void_type);
        std::string name(op_name(kind.op));
        name += kind.by_handle ? ".cast" : "";
        name += kind.type != ir::Ref::Invalid ? "." + std::to_string(static_cast<uint32_t>(kind.type)) : "";
        own_function(it->second, cls, name);
        object_streams_->pending.push_back({ this, &cls, ref, kind, it->second });
    }
    return it->second;
}

// The function that tells whether code in the class numbered `scope` (stream_scope) can access every
// member of `cls`.
ir::FunctionId Lowerer::object_access(const slang::ast::ClassType& cls) {
    const auto [it, inserted] = object_streams_->access.try_emplace(&cls);
    if (inserted) {
        it->second = module_.reserve_function(make_int_type(1, false));
        own_function(it->second, cls, ".stream.access");
    }
    return it->second;
}

void Lowerer::build_object_access(const slang::ast::ClassType& cls, ir::FunctionId id) {
    const ir::Ref       u32 = make_int_type(32, false);
    const ir::SourceLoc l   = to_source_loc(cls.location);
    hir::Builder        b(module_, this);
    const ir::Index     from = b.load(b.local(0, u32, l), l);
    for (size_t k = 0; k < object_streams_->scopes.size(); ++k) {
        if (Bitstream::findHiddenProperty(cls, object_streams_->scopes[k]) == nullptr) {
            emit_when(b.binary(hir::Inst::Tag::Eq, from, int_const(k + 1, 32, b, l), l), b, l, [&] {
                b.ret(int_const(1, 1, b, l), l);
            });
        }
    }
    b.ret(int_const(0, 1, b, l), l);
    module_.set_function(id,
                         ir::Function{ .name        = std::string(cls.name) + ".stream.access",
                                       .return_type = make_int_type(1, false),
                                       .param_types = { u32 },
                                       .arg_dirs    = { ir::ArgDir::In },
                                       .span        = span_of(cls),
                                       .ir          = b.finish(),
                                       .local_types = { u32 } });
}

// Sets `found` where an unpack would write the constant property `prop`. A constructor that can give it its value does
// so only in the object that it makes (LRM 8.19).
void Lowerer::note_constant(const ClassPropertySymbol& prop, ir::Index self, const TempCell& found, hir::Builder& b) {
    using T                   = hir::Inst::Tag;
    const ir::SourceLoc l     = to_source_loc(prop.location);
    const auto          note  = [&] { found.set(int_const(1, 1, b, l), b, l); };
    const auto&         sites = object_streams_->scopes;
    const auto here = std::ranges::find_if(sites, [&](const Scope* s) { return Bitstream::canAssignConst(prop, *s); });
    if (here == sites.end()) {
        note();
        return;
    }
    const ir::Ref   u64  = make_int_type(64, false);
    const ir::Index from = b.load(b.local(kScopeLocal, make_int_type(32, false), l), l);
    const ir::Index made = b.load(b.local(kOtherLocal, u64, l), l);
    const ir::Index site = int_const(static_cast<uint64_t>(here - sites.begin()) + 1, 32, b, l);
    emit_when(b.binary(T::Ne, from, site, l), b, l, note);
    emit_when(b.binary(T::Ne, made, b.convert(self, u64, false, l), l), b, l, note);
}

// Builds the function of `f.cls` for `f.kind`: that of its base class, then the members it declares.
void Lowerer::build_object_function(const ObjectStreams::Function& f) {
    using T = hir::Inst::Tag;
    const DeclScope                   decl(*this, f.cls->getParentScope());
    const Restore<slang::SourceRange> at(cur_range_);
    const ir::Ref                     u32 = make_int_type(32, false);
    const ir::Ref                     u64 = make_int_type(64, false);
    MethodFrame                       frame(*this, f.ref, { u32, u32, u64 });
    const std::vector<ir::Ref>        types = object_op_types(f.kind);
    frame.param_types.insert(frame.param_types.end(), types.begin(), types.end());
    frame.ctx.local_types = frame.param_types;
    const ObjectWalk objects{ .by_handle = f.kind.by_handle, .nested = true };

    hir::Builder        b(module_, this);
    const ir::SourceLoc l    = to_source_loc(f.cls->location);
    const ir::Index     self = b.load(b.local(0, f.ref, l), l);
    const ObjectOp      op   = f.kind.op;
    // A number is worked on in a local and stored back at the end, since each access through a `ref`
    // checks the reference.
    const bool numbers = op == ObjectOp::Measure || op == ObjectOp::Fill;
    const auto held_in = [&](uint32_t k) {
        return numbers && storage_class(types[k]) == StorageClass::Plane
                 ? static_cast<uint32_t>(frame.param_types.size()) + k
                 : kFirstRef + k;
    };
    frame.ctx.local_types.insert(frame.ctx.local_types.end(), types.begin(), types.end());
    const auto cell = [&](uint32_t k) { return TempCell{ .type = types[k], .is_local = true, .local = held_in(k) }; };
    std::vector<ir::Place> refs;
    for (uint32_t k = 0; k < types.size(); ++k) {
        if (held_in(k) != kFirstRef + k) {
            cell(k).set(b.load(b.local(kFirstRef + k, types[k], l), l), b, l);
        }
        refs.push_back(b.local(held_in(k), types[k], l));
    }

    if (const slang::ast::ClassType* base = base_class_of(*f.cls); base != nullptr && !is_std_class(*base)) {
        std::vector<ir::Operand> args{ self };
        for (uint32_t k = 1; k < kFirstRef; ++k) {
            args.push_back(b.load(b.local(k, frame.param_types[k], l), l));
        }
        args.insert(args.end(), refs.begin(), refs.end());
        b.call(object_function(*base, f.kind), args, l);
    } else if (op == ObjectOp::Copy) {
        // The copy is one of all classes of the object, and the first of them makes it.
        const uint32_t    slot = ensure_vtable(*f.cls).at(kCopySlot);
        const ir::Operand made =
          b.call_virtual(copy_thunk_id(*f.cls, f.ref), slot, f.ref, std::array<ir::Operand, 1>{ self }, l);
        add_copy(refs[0], self, ir::as_value(made), b, l);
    }
    std::optional<ir::Index> copy;
    if (op == ObjectOp::Copy) {
        copy = find_object(self, refs[0], int_const(0, 64, b, l), /*back=*/false, b, l);
    } else if (op == ObjectOp::Store || op == ObjectOp::ReadRef || op == ObjectOp::WriteRef) {
        copy = b.load(b.local(kOtherLocal, u64, l), l);
    }
    SizeCells size{ .objects = objects };
    if (op == ObjectOp::Measure) {
        for (uint32_t k = 0; k < kSizeCells.size(); ++k) {
            size.*kSizeCells[k].cell = cell(k);
        }
        uint64_t bits = 0;
        for (const ClassPropertySymbol& prop : streamed_properties(*f.cls)) {
            const StreamShape shape = stream_shape(prop.getType());
            bits += shape.bits;
            if (shape.written && prop.flags.has(slang::ast::VariableFlags::Const)) {
                note_constant(prop, self, size.constant, b);
            }
        }
        size.need.set(b.binary(T::Add, size.need.get(b, l), int_const(bits, 64, b, l), l), b, l);
    }
    for (const ClassPropertySymbol& prop : streamed_properties(*f.cls)) {
        const slang::ast::Type& t   = prop.getType();
        cur_range_                  = { prop.location, prop.location + prop.name.size() };
        const ir::SourceLoc pl      = to_source_loc(prop.location);
        const ir::Ref       ty      = lower_type(t);
        const ir::Place     lv      = class_member_lvalue(self, prop, f.ref, b, pl);
        const StreamShape   shape   = stream_shape(t);
        const auto          in_copy = [&] {
            return class_member_lvalue(b.convert(*copy, f.ref, false, pl), prop, f.ref, b, pl);
        };
        switch (op) {
            case ObjectOp::Put:
                put_stream_place(lv, ty, t, objects, b, pl);
                break;
            case ObjectOp::Measure:
                measure_stream_place(lv, ty, t, size, b, pl);
                break;
            case ObjectOp::Fill: {
                StreamSource src{ .from = StreamCursor{ .at = cell(0), .rest = cell(1) }, .objects = objects };
                fill_from_stream(lv, ty, t, src, b, pl);
                break;
            }
            case ObjectOp::Copy:
                if (shape.objects) {
                    link_objects(in_copy(), ty, t, refs[0], objects, b, pl);
                }
                break;
            case ObjectOp::Store:
                if (shape.written && shape.objects) {
                    const ir::Place value = make_arg_temp(ty, b, pl);
                    emit_place_copy(value, in_copy(), ty, b, pl);
                    unlink_objects(value, ty, t, refs[0], b, pl);
                    store_written(lv, value, ty, t, b, pl);
                } else {
                    store_written(lv, in_copy(), ty, t, b, pl);
                }
                break;
            case ObjectOp::ReadRef:
            case ObjectOp::WriteRef:
                if (shape.written) {
                    copy_referenced(refs[0], lv, in_copy(), ty, refs[1], op == ObjectOp::WriteRef, b, pl);
                }
                break;
        }
    }
    for (uint32_t k = 0; k < types.size(); ++k) {
        if (held_in(k) != kFirstRef + k) {
            const ir::Place ref = b.local(kFirstRef + k, types[k], l);
            b.assign(ref, cell(k).get(b, l), l);
        }
    }
    b.ret_void(l);
    std::vector<ir::ArgDir> dirs(kFirstRef, ir::ArgDir::In);
    dirs.resize(frame.param_types.size(), ir::ArgDir::Ref);
    module_.set_function(f.id,
                         ir::Function{ .name        = std::string(f.cls->name) + std::string(op_name(op)),
                                       .return_type = module_.pool.void_type,
                                       .param_types = std::move(frame.param_types),
                                       .arg_dirs    = std::move(dirs),
                                       .span        = span_of(*f.cls),
                                       .ir          = b.finish(),
                                       .local_types = std::move(frame.ctx.local_types) });
}

// Builds the dispatcher of `kind`: a test for each class an object can have, the ones that extend
// most classes first, so that the first that holds is the class of the object.
void Lowerer::build_object_dispatcher(ObjectStreams::Kind kind) {
    ObjectStreams::Dispatcher& d = object_streams_->dispatchers.at(kind);
    std::ranges::stable_sort(d.classes, std::ranges::greater{}, &ObjectStreams::Target::depth);
    const ir::Ref              u32 = make_int_type(32, false);
    std::vector<ir::Ref>       params{ d.any_class, u32, u32, make_int_type(64, false) };
    const std::vector<ir::Ref> types = object_op_types(kind);
    params.insert(params.end(), types.begin(), types.end());

    hir::Builder             b(module_, this);
    const ir::SourceLoc      l{};
    std::vector<ir::Operand> args;
    for (uint32_t k = 0; k < kFirstRef; ++k) {
        args.push_back(b.load(b.local(k, params[k], l), l));
    }
    for (uint32_t k = kFirstRef; k < params.size(); ++k) {
        args.push_back(b.local(k, params[k], l));
    }
    const ir::Index handle = b.load(b.local(0, params[0], l), l);
    for (const ObjectStreams::Target& target : d.classes) {
        emit_when(b.class_is_a(handle, target.ref, l), b, l, [&] {
            b.call(target.function, args, l);
            b.ret_void(l);
        });
    }
    // It is called only on an object, whose class is one of those above.
    b.severity(static_cast<uint32_t>(ir::Severity::Fatal),
               "",
               "internal: a stream takes an object of a class that it has no function for",
               {},
               l);
    b.finish("", 1, l);
    b.ret_void(l);
    std::vector<ir::ArgDir> dirs(kFirstRef, ir::ArgDir::In);
    dirs.resize(params.size(), ir::ArgDir::Ref);
    std::vector<ir::Ref> locals = params;
    module_.set_function(*d.id,
                         ir::Function{ .name        = "$object" + std::string(op_name(kind.op)),
                                       .return_type = module_.pool.void_type,
                                       .param_types = std::move(params),
                                       .arg_dirs    = std::move(dirs),
                                       .ir          = b.finish(),
                                       .local_types = std::move(locals) });
}

// Gives the dispatchers the classes this Lowerer has lowered that a handle in a stream can refer
// to, and returns whether there was a new one.
bool Lowerer::add_object_classes() {
    if (object_streams_->dispatchers.empty()) {
        return false;
    }
    const auto reached = [&](const slang::ast::ClassType& cls, ObjectStreams::Kind kind) {
        // An op on a copy is called on every object that has one.
        const bool on_copy =
          kind.op == ObjectOp::Store || kind.op == ObjectOp::ReadRef || kind.op == ObjectOp::WriteRef;
        const auto& roots =
          object_streams_->dispatchers.at(on_copy ? ObjectStreams::Kind{ ObjectOp::Copy } : kind).roots;
        const auto is_root = [&](const slang::ast::ClassType* k) { return roots.contains(class_family(*k)); };
        for (const slang::ast::ClassType* k = &cls; k != nullptr; k = base_class_of(*k)) {
            if (is_root(k)) {
                return true;
            }
        }
        return std::ranges::any_of(iface_closure(cls), is_root);
    };
    const std::vector<std::pair<const slang::ast::ClassType*, ir::Ref>> classes(class_type_cache_.begin(),
                                                                                class_type_cache_.end());
    bool                                                                added = false;
    for (const auto& [cls, ref] : classes) {
        if (cls->isAbstract || cls->isInterface || is_std_class(*cls)) {
            continue;
        }
        uint32_t depth = 0;
        for (const slang::ast::ClassType* k = base_class_of(*cls); k != nullptr; k = base_class_of(*k)) {
            ++depth;
        }
        for (auto& [kind, d] : object_streams_->dispatchers) {
            if (d.id && !d.known.contains(cls) && reached(*cls, kind)) {
                d.known.insert(cls);
                d.classes.push_back({ .ref = ref, .function = object_function(*cls, kind), .depth = depth });
                added = true;
            }
        }
    }
    return added;
}

// Builds the functions that the streams of the whole design call on objects. Runs when every other
// body is built, so every class that an object can have is known.
void Lowerer::build_object_streams(ObjectStreams& streams, std::span<Lowerer* const> lowerers) {
    bool more = true;
    while (more) {
        more = false;
        while (!streams.pending.empty()) {
            const ObjectStreams::Function f = streams.pending.back();
            streams.pending.pop_back();
            f.lowerer->build_object_function(f);
        }
        for (Lowerer* l : lowerers) {
            more |= l->add_object_classes();
        }
    }
    for (const auto& [kind, dispatcher] : streams.dispatchers) {
        lowerers.front()->build_object_dispatcher(kind);
    }
    if (streams.find) {
        lowerers.front()->build_object_find();
    }
    for (const auto& [cls, id] : streams.access) {
        lowerers.front()->build_object_access(*cls, id);
    }
}

} // namespace clotho::lower
