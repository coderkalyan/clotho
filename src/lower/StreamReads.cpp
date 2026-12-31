// What the range of a streaming `with` reads (LRM 11.4.14.4): "the expression can refer to data that are
// unpacked by the same operator but before the array".
//
// No operand of a target is written before every range has been evaluated, so a read in a range of
// what an operand before it overlaps is given a value made from what that one will be assigned. Only
// what the range expression reads itself is; a function it calls, and a `ref` argument, read the
// variable (docs/LRM_NOTES.md).

#include "lower/ForEachTarget.h"
#include "lower/Lowerer.h"

namespace clotho::lower {

namespace {

bool names_dollar(const Expression& e) {
    struct Scan : slang::ast::ASTVisitor<Scan, slang::ast::VisitFlags::AllGood> {
        bool found = false;
        void handle(const slang::ast::UnboundedLiteral&) {
            found = true;
        }
    } scan;
    e.visit(scan);
    return scan.found;
}

// Whether `call` reads only the size of a queue or dynamic array, its first argument (LRM 7.5.2, 7.10.2.1, 20.7).
bool reads_size(const CallExpression& call) {
    const std::string_view name = call.getSubroutineName();
    if (!call.isSystemCall() || call.arguments().size() != 1 || (name != "size" && name != "$size")) {
        return false;
    }
    const slang::ast::Type& t = call.arguments()[0]->type->getCanonicalType();
    return t.isQueue() || t.kind == SymbolKind::DynamicArrayType;
}

// Whether `call` needs only the type of `argument`: its size is fixed (LRM 6.19.5.5, 20.6.2, 20.7).
bool reads_type(const CallExpression& call, const Expression& argument) {
    const std::string_view name = call.getSubroutineName();
    return call.isSystemCall() && argument.type->isFixedSize() &&
           (Lowerer::is_query_sysfn(name) || (name == "num" && argument.type->isEnum()));
}

// Walks an expression or the body of a function for the variables, or parts of one, that it uses itself:
// the largest part that has storage. What an index in a place reads is a use of its own. A `$` reads the
// queue it is in, `array` outside any other.
struct PlaceUses : BodyVisitor<PlaceUses> {
    using Use = ArgumentUse;

    const Expression*                           array = nullptr;
    bool                                        size  = false; // only the size of what is read matters
    std::function<void(const Expression&, Use)> use;
    std::function<void(const CallExpression&)>  called; // for a user subroutine
    std::function<void(const Expression&)>      taken;  // for an operand whose objects are taken as bits
    bool                                        in_select = false;

    using BodyVisitor<PlaceUses>::handle;

    void handle(const slang::ast::NamedValueExpression& e) {
        place(e, Use::Read);
    }
    void handle(const slang::ast::HierarchicalValueExpression& e) {
        place(e, Use::Read);
    }
    void handle(const ElementSelectExpression& e) {
        place(e, Use::Read);
    }
    void handle(const RangeSelectExpression& e) {
        place(e, Use::Read);
    }
    void handle(const MemberAccessExpression& e) {
        place(e, Use::Read);
    }
    void handle(const slang::ast::UnboundedLiteral&) {
        if (!in_select && array != nullptr) {
            const bool outer = std::exchange(size, true);
            use(*array, Use::Read);
            size = outer;
        }
    }
    void handle(const slang::ast::VariableDeclStatement& s) {
        const Expression* init = s.symbol.getInitializer();
        if (init != nullptr && s.symbol.lifetime == slang::ast::VariableLifetime::Automatic) {
            init->visit(*this); // a static one is initialized before the run
        }
    }
    void handle(const slang::ast::ConversionExpression& e) {
        take_objects(e);
        this->visitDefault(e);
    }
    void handle(const slang::ast::StreamingConcatenationExpression& e) {
        take_objects(e);
        this->visitDefault(e);
    }
    void take_objects(const Expression& e) {
        if (taken) {
            each_object_operand(e, taken);
        }
    }
    void handle(const AssignmentExpression& e) {
        take_objects(e);
        targets(e.left(), e.isCompound() ? Use::Change : Use::Write);
        e.right().visit(*this);
    }
    void handle(const UnaryExpression& e) {
        using U = slang::ast::UnaryOperator;
        if (e.op == U::Preincrement || e.op == U::Postincrement || e.op == U::Predecrement ||
            e.op == U::Postdecrement) {
            place(e.operand(), Use::Change);
        } else {
            this->visitDefault(e);
        }
    }
    void handle(const CallExpression& e) {
        take_objects(e);
        for (size_t i = 0; i < e.arguments().size(); ++i) {
            const Expression& actual = unwrap_lvalue_elem(*e.arguments()[i]);
            const ArgumentUse how    = argument_use(e, i);
            if (i == 0 && reads_type(e, actual)) { // the dimension of an array query is read
                continue;
            }
            if (how == ArgumentUse::Read) {
                const bool outer = std::exchange(size, reads_size(e));
                actual.visit(*this);
                size = outer;
            } else {
                targets(actual, how);
            }
        }
        if (e.isSystemCall()) {
            e.visitExprsNoArgs(*this);
            return;
        }
        if (e.thisClass() != nullptr) {
            e.thisClass()->visit(*this);
        }
        if (called) {
            called(e);
        }
    }

    void targets(const Expression& lhs, Use how) {
        for_each_target(lhs, [&](const Expression& e) { place(e, how); }, [](const Expression&) {});
    }

    // `e`, or what it selects from where a part of it has no storage of its own or an index in it
    // needs the size of a queue that is read.
    void place(const Expression& e, Use how) {
        const Expression* whole = &e;
        const auto        index = [&](const Expression& selector) {
            const bool outer = std::exchange(in_select, true);
            const bool sized = std::exchange(size, false);
            selector.visit(*this);
            in_select = outer;
            size      = sized;
        };
        for (const Expression* at = &e;;) {
            switch (at->kind) {
                case ExpressionKind::NamedValue:
                case ExpressionKind::HierarchicalValue:
                    use(*whole, how);
                    return;
                case ExpressionKind::ElementSelect: {
                    const auto& select = at->as<ElementSelectExpression>();
                    index(select.selector());
                    if (select.value().type->isString() || names_dollar(select.selector())) {
                        whole = &select.value();
                    }
                    at = &select.value();
                    break;
                }
                case ExpressionKind::RangeSelect: {
                    const auto& select = at->as<RangeSelectExpression>();
                    index(select.left());
                    index(select.right());
                    if (!select.value().type->isIntegral()) {
                        whole = &select.value();
                    }
                    at = &select.value();
                    break;
                }
                case ExpressionKind::MemberAccess: {
                    const auto& member = at->as<MemberAccessExpression>();
                    if (member.member.kind != SymbolKind::Field) {
                        // A property or a member of an interface is a variable of its own, and the
                        // handle is another read.
                        member.value().visit(*this);
                        use(*whole, how);
                        return;
                    }
                    at = &member.value();
                    break;
                }
                default: // no variable
                    at->visit(*this);
                    return;
            }
        }
    }
};

} // namespace

// Finds what the range of `item` reads and writes of `before`, the operands before it, and marks those whose
// value it needs.
void Lowerer::find_range_uses(std::span<StreamItem> before, StreamItem& item) {
    using Use           = PlaceUses::Use;
    const auto overlaps = [&](auto&& self, const Expression& place, const Expression& operand) -> bool {
        if (const auto* parts = operand.as_if<slang::ast::ConcatenationExpression>()) {
            return std::ranges::any_of(parts->operands(), [&](const Expression* p) { return self(self, place, *p); });
        }
        return may_overlap(place, operand, Sharing::OneVariable);
    };
    const auto note = [](std::vector<size_t>& operands, size_t i) {
        if (!std::ranges::contains(operands, i)) {
            operands.push_back(i);
        }
    };
    // Whether assigning `operand` can change the size of `array`. TODO: #1488, a write to the element after the last of
    // a queue appends it, so then an element can.
    const auto resizes = [&](const Expression& operand, const Expression& array) {
        return type_holds(lower_type(*operand.type), lower_type(*array.type));
    };
    std::vector<const Expression*> object_writes;
    const auto                     scan = [&](const Expression& bound, bool sizes) {
        PlaceUses uses;
        uses.array = item.operand;
        uses.use   = [&](const Expression& place, Use how) {
            item.uses.changes |= how != Use::Read;
            if (how != Use::Read && how != Use::Pass && may_be_in_object(place)) {
                object_writes.push_back(&place);
            }
            if (how == Use::Pass) {
                return; // a `ref` argument is the variable
            }
            for (size_t i = 0; i < before.size(); ++i) {
                const bool object = before[i].shape.objects && may_be_in_object(place);
                if (!object && (!before[i].shape.written || place.type->isClass() ||
                                !overlaps(overlaps, place, before[i].written()))) {
                    continue; // a handle is never written
                }
                if (sizes && how != Use::Write) {
                    item.size_from = std::max(item.size_from.value_or(0), i);
                }
                if (uses.size && !object && !resizes(*before[i].operand, place)) {
                    continue;
                }
                note(item.uses.places[&place], i);
                if (how != Use::Read) {
                    note(item.uses.written, i);
                }
                before[i].unpack_early = true;
            }
        };
        uses.taken = [&](const Expression& operand) {
            item.uses.objects = &operand;
            for (size_t i = 0; i < before.size(); ++i) {
                if (may_write_object(before[i])) {
                    before[i].unpack_early = true;
                    if (sizes) {
                        item.size_from = std::max(item.size_from.value_or(0), i);
                    }
                }
            }
        };
        bound.visit(uses);
    };
    // Which entries the associative arrays in an element have depends on which element it is.
    const bool placed = item.shape.held;
    if (const auto* element = item.range->as_if<ElementSelectExpression>()) {
        scan(element->selector(), placed);
    } else {
        const auto& rs     = item.range->as<RangeSelectExpression>();
        const bool  simple = rs.getSelectionKind() == RangeSelectionKind::Simple;
        scan(rs.left(), placed || (simple && !item.const_count));
        scan(rs.right(), placed || !item.const_count);
    }
    item.uses.changes |= has_user_call(*item.range);
    item.uses.writes_object = !object_writes.empty();
    if (item.uses.objects == nullptr &&
        std::ranges::none_of(before, [](const StreamItem& i) { return i.shape.objects; })) {
        return;
    }
    // After such a write the range reads the objects and not the copies, so they get what every operand before the
    // range writes to them.
    for (const Expression* place : object_writes) {
        for (size_t i = 0; i < before.size(); ++i) {
            if (may_write_object(before[i])) {
                note(item.uses.places[place], i);
                note(item.uses.written, i);
            }
        }
    }
}

// Whether `place` can be a part of an object that a stream writes, by its declaration: a property, or a `ref` formal,
// which can refer to one (LRM 13.5.2).
bool Lowerer::may_be_in_object(const Expression& place) {
    const PlacePath path = place_path(place);
    return !place.type->isClass() &&
           (path.symbol == nullptr || path.property() || SpeculationScan::is_ref_formal(*path.symbol));
}

// Whether `item` can write to an object: it holds a handle, or a part of it is a part of one.
bool Lowerer::may_write_object(const StreamItem& item) {
    bool found = item.shape.objects;
    for_each_target(
      item.written(), [&](const Expression& e) { found |= may_be_in_object(e); }, [](const Expression&) {});
    return found;
}

// Whether a range reads what a stream writes to an object, so that the statement works on copies of the objects.
bool Lowerer::works_on_copies(std::span<const StreamItem> items) {
    const bool early = std::ranges::any_of(items, &StreamItem::unpack_early);
    return early && std::ranges::any_of(items, [](const StreamItem& i) {
               return (i.unpack_early && i.shape.objects) || i.uses.objects != nullptr;
           });
}

std::optional<Lowerer::ObjectCopies> Lowerer::copy_for_ranges(std::span<const StreamItem> items,
                                                              hir::Builder&               b,
                                                              ir::SourceLoc               l) {
    if (!works_on_copies(items)) {
        return std::nullopt;
    }
    const slang::ast::ClassType* cls = nullptr;
    for (const StreamItem& item : items) {
        cls = item.shape.objects                               ? &class_in(*item.operand->type)
              : item.uses.objects != nullptr && cls == nullptr ? &class_in(*item.uses.objects->type)
                                                               : cls;
    }
    const ObjectCopies copies{ .table = make_arg_temp(object_copies_type(lower_class_type(*cls)), b, l), .cls = cls };
    const CopyTable    table = copy_table(copies.table, b, l);
    b.container_reset(table.list, l);
    b.container_reset(table.numbers, l);
    return copies;
}

void Lowerer::store_copies(const ObjectCopies& copies, hir::Builder& b, ir::SourceLoc l) {
    emit_on_copies(
      { .op = ObjectStreams::Op::Store }, copies, std::span(&copies.table, 1), int_const(0, 64, b, l), b, l);
}

// The object or the interface instance that `path`, used by code in `scope`, belongs to, if it is one of several.
std::optional<HandleRef> Lowerer::owner_of(const PlacePath& path, const CalleeScope& scope) {
    if (path.handle != nullptr && (path.property() || path.interface)) {
        return scope.resolve(*path.handle);
    }
    if (path.property()) {
        return scope.in_callee ? scope.self : HandleRef{ .from_this = true };
    }
    const auto* value = path.symbol->as_if<ValueSymbol>();
    return value != nullptr && scope.bare_member(*value) ? std::optional(scope.handle) : std::nullopt;
}

// Warns of the functions in the ranges of `items` that read the old value of an operand before the range, or
// write a value to an operand that the unpacked one replaces.
void Lowerer::warn_range_calls(std::span<const StreamItem> items) {
    using Use = PlaceUses::Use;
    struct Operand {
        size_t                   item;
        PlacePath                path;
        std::optional<HandleRef> owner;
        bool                     object = false; // the operand is an object, that `owner` refers to
    };
    std::vector<Operand> operands;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].operand->type->isClass()) {
            operands.push_back({ i, {}, CalleeScope{}.resolve(*items[i].operand), true });
            continue;
        }
        for_each_target(
          items[i].written(),
          [&](const Expression& e) {
              if (PlacePath path = place_path(e); path.symbol != nullptr) {
                  std::optional<HandleRef> owner = owner_of(path, {});
                  operands.push_back({ i, std::move(path), std::move(owner) });
              }
          },
          [](const Expression&) {});
    }
    for (size_t k = 0; k < items.size(); ++k) {
        if (!items[k].checked || !has_user_call(*items[k].range)) {
            continue;
        }
        CalleeScope           scope;
        EnteredBodies         entered;
        const CallExpression* outermost = nullptr;
        PlaceUses             uses;
        const auto            check = [&](const Expression& place, Use how) {
            const PlacePath path = place_path(place);
            if (path.symbol == nullptr) {
                return;
            }
            const auto* variable = path.symbol->as_if<slang::ast::VariableSymbol>();
            if (scope.in_callee && variable != nullptr && !path.property() &&
                variable->lifetime == slang::ast::VariableLifetime::Automatic) {
                return; // of another activation, if the statement is in the same function
            }
            std::optional<std::optional<HandleRef>> owner; // resolved for the first operand it can be
            for (const Operand& operand : operands) {
                const bool one = path.symbol == operand.path.symbol;
                if (operand.object ? !path.property() || !stream_shape(*place.type).written
                                   : !one && path.symbol->getSyntax() != operand.path.symbol->getSyntax()) {
                    continue;
                }
                if (!owner) {
                    owner = owner_of(path, scope);
                }
                const bool same = owner->has_value() && operand.owner ? same_handle(**owner, *operand.owner)
                                                                      : one && !owner->has_value() && !operand.owner;
                if (!same || (!operand.object && common_part(path, operand.path) != Common::Part)) {
                    continue;
                }
                const std::string function = "'" + std::string(called_subroutine(*outermost).name) + "'";
                const std::string name     = "'" + std::string(path.symbol->name) + "'";
                std::string       text;
                if (operand.item < k && how == Use::Pass) {
                    text = function + " uses " + name +
                           " by reference, which has its old value, and what it writes is " +
                           "lost: the range of this `with` sees what is unpacked into " + name + ". Pass " + name +
                           " by value (LRM 11.4.14.4)";
                } else if (operand.item < k && how != Use::Write) {
                    text = function + (how == Use::Change ? " changes" : " reads") + " the old value of " + name +
                           ": the range of this `with` sees what is unpacked into " + name +
                           ", but a function called in it does not. Pass " + name +
                           " to the function by value (LRM 11.4.14.4)";
                } else if (how == Use::Write || how == Use::Change) {
                    text = "this assignment unpacks " + name + " after " + function +
                           ", called in the range of a `with`, has written to it, and replaces what it has written" +
                           (operand.item < k ? ". The rest of that range does not see it either" : "") +
                           " (LRM 11.4.14.4)";
                } else {
                    continue;
                }
                report_once(Severity::Warning, W(11), text, to_source_span(outermost->sourceRange));
            }
        };
        uses.use = [&](const Expression& place, Use how) {
            if (scope.in_callee) {
                check(place, how);
            }
        };
        uses.taken = [&](const Expression& taken) {
            const std::optional<HandleRef> owner = scope.in_callee ? std::optional(scope.resolve(taken)) : std::nullopt;
            for (const Operand& operand : operands) {
                if (operand.item < k && operand.object && owner && operand.owner &&
                    same_handle(*owner, *operand.owner)) {
                    const slang::ast::Symbol* object = items[operand.item].operand->getSymbolReference();
                    const std::string name = object != nullptr ? "'" + std::string(object->name) + "'" : "an object";
                    report_once(Severity::Warning,
                                W(11),
                                "'" + std::string(called_subroutine(*outermost).name) + "' takes the bits of " + name +
                                  ", which still has its old values: the range of this `with` sees what is unpacked "
                                  "into it, but a function called in it does not (LRM 11.4.14.4)",
                                to_source_span(outermost->sourceRange));
                }
            }
        };
        uses.called = [&](const CallExpression& call) {
            const SubroutineSymbol&              sub = called_subroutine(call);
            const Restore<const CallExpression*> top(outermost, outermost != nullptr ? outermost : &call);
            if (!scope.in_callee) {
                for (size_t i = 0; i < sub.getArguments().size(); ++i) {
                    if (argument_use(call, i) == Use::Pass) {
                        check(unwrap_lvalue_elem(*call.arguments()[i]), Use::Pass);
                    }
                }
            }
            enter_bodies(
              entered, sub, scope.enter(call, sub), &method_overrides(), [&](const auto& body, const auto& inner) {
                  const Restore<CalleeScope> outer(scope, inner);
                  body.getBody().visit(uses);
              });
        };
        items[k].range->visit(uses);
    }
}

// Starts the evaluation of the range of `item`, which has written nothing yet.
void Lowerer::begin_range(StreamItem& item, hir::Builder& b, ir::SourceLoc l) {
    item.bounds.emplace(StreamBounds{ .range = *item.range, .array = std::get<ir::Place>(item.target->storage) });
    for (size_t k = 0; k < item.uses.written.size(); ++k) {
        item.changed.push_back(make_temp_cell(make_int_type(1, false), "range_changed"));
        item.changed.back().set(int_const(0, 1, b, l), b, l);
    }
    if (default_scope_.copies && item.uses.writes_object) {
        item.objects_changed = make_temp_cell(make_int_type(1, false), "range_changed_objects");
        item.objects_changed->set(int_const(0, 1, b, l), b, l);
    }
}

// Whether the range being evaluated has written operand `operand`, if it can.
std::optional<Lowerer::TempCell> Lowerer::changed_in_range(size_t operand) const {
    const StreamItem& item = *default_scope_.range.item;
    const auto        at   = std::ranges::find(item.uses.written, operand);
    return at == item.uses.written.end()
             ? std::nullopt
             : std::optional(item.changed[static_cast<size_t>(at - item.uses.written.begin())]);
}

// The place to read or write for `e`, an expression of a range that may overlap operands before the
// range, or nothing for any other.
//
// A read is given a value made from those of the operands. A write goes to the variable, which first gets the
// value of each such operand, and from then on the range reads that one from the variable, so that
// `n++ > 0 && n == 3` counts on (LRM 11.3.5). The operand keeps its value, which is assigned in the end.
std::optional<ir::Place> Lowerer::range_place(const Expression& e, Access access, hir::Builder& b) {
    const RangeScope& range = default_scope_.range;
    if (range.item == nullptr || range.current == &e) {
        return std::nullopt;
    }
    const auto it = range.item->uses.places.find(&e);
    if (it == range.item->uses.places.end()) {
        return std::nullopt;
    }
    const ir::SourceLoc              l = loc(e);
    const Restore<const Expression*> self(default_scope_.range.current, &e);
    if (access == Access::Read) {
        const ir::Place seen = range_view(lower_lvalue(e, b, access), it->second, b, l);
        if (!range.copies || !streams_objects(*e.type)) {
            return seen;
        }
        // The handles in it refer to copies.
        const ir::Ref   ty    = lower_type(*e.type);
        const ir::Place value = make_arg_temp(ty, b, l);
        emit_place_copy(value, seen, ty, b, l);
        unlink_objects(value, ty, *e.type, range.copies->table, b, l);
        return value;
    }
    std::vector<size_t> operands = it->second;
    std::ranges::sort(operands);
    for (const size_t i : operands) {
        const std::optional<TempCell> changed = changed_in_range(i);
        assert(changed && "find_range_uses takes this place for one that is only read");
        if (!range.items[i].value) {
            continue; // a range sized before its turn reads nothing of this operand (`size_from`)
        }
        emit_when(b.binary(hir::Inst::Tag::Eq, changed->get(b, l), int_const(0, 1, b, l), l), b, l, [&] {
            StreamItem item = range.items[i];
            if (item.shape.objects) {
                const ir::Ref ty = type_of_place(*item.value, b);
                item.value       = make_arg_temp(ty, b, l);
                emit_place_copy(*item.value, *range.items[i].value, ty, b, l);
                const Restore<std::optional<ObjectCopies>> copies(default_scope_.copies, range.copies);
                unlink_value(item, b, l);
            }
            if (item.shape.written) {
                for_each_part(*item.target, 0, [&](const AssignTarget& part, uint32_t offset) {
                    store_part(item, part, offset, part_storage(part), b, l, {});
                });
            }
            changed->set(int_const(1, 1, b, l), b, l);
        });
    }
    if (range.item->objects_changed && may_be_in_object(e)) {
        const ir::Index first = *unchanged_objects(b, l);
        emit_when(first, b, l, [&] {
            store_copies(*range.copies, b, l);
            range.item->objects_changed->set(int_const(1, 1, b, l), b, l);
        });
    }
    return lower_lvalue(e, b, access);
}

// The number of elements that `e`, a queue or dynamic array, has: in a range, once the operands before the range are
// assigned.
ir::Index Lowerer::container_size_of(const Expression& e, ir::Place live, hir::Builder& b, ir::SourceLoc l) {
    const RangeScope& range = default_scope_.range;
    if (range.item != nullptr) {
        if (const auto it = range.item->uses.places.find(&e); it != range.item->uses.places.end()) {
            if (const std::optional<ir::Index> size = resized(live, it->second, range.items, b, l)) {
                return *size;
            }
            live = range_view(live, it->second, b, l);
        }
    }
    return b.container_size(live, l);
}

ir::Index Lowerer::container_size_of(const Expression& e, hir::Builder& b, ir::SourceLoc l) {
    const auto live = [&] {
        const Restore<const Expression*> self(default_scope_.range.current, &e);
        return lower_lvalue(e, b, Access::Read);
    }();
    return container_size_of(e, live, b, l);
}

// container_size_of from the size that `live` has now and the ranges `which` of it that are assigned. Nothing if one
// of these operands is no range of it.
std::optional<ir::Index> Lowerer::resized(ir::Place                   live,
                                          std::span<const size_t>     which,
                                          std::span<const StreamItem> items,
                                          hir::Builder&               b,
                                          ir::SourceLoc               l) {
    using T                = hir::Inst::Tag;
    const ir::Ref type     = type_of_place(live, b);
    const auto    is_range = [&](size_t i) {
        const StreamItem& item = items[i];
        return item.range != nullptr && item.first && !item.shape.objects &&
               same_shape(lower_type(*item.operand->type), type) &&
               !type_holds(std::get<ir::Type>(module_.pool.get(type)).element, type);
    };
    if (!std::ranges::all_of(which, is_range)) {
        return std::nullopt;
    }
    ir::Index size = b.container_size(live, l);
    for (const size_t i : which) {
        const StreamItem& item = items[i];
        if (!item.checked) {
            continue; // a slice leaves the size alone
        }
        // A legal range ends below 2^31.
        const ir::Ref   wide  = make_int_type(b.type_of(*item.first).width + 1, false);
        const ir::Index count = b.convert(*item.count, wide, false, l);
        const ir::Index end   = b.binary(T::Add, b.convert(*item.first, wide, true, l), count, l);
        const ir::Index more  = b.binary(T::SLt, b.convert(size, wide, false, l), end, l);
        const ir::Index some  = b.binary(T::Ne, count, b.convert(int_const(0, 64, b, l), wide, false, l), l);
        const auto      bit   = [&](ir::Index v) { return b.convert(v, make_int_type(1, false), false, l); };
        ir::Index       grows = b.binary(T::Band, bit(more), bit(some), l);
        const auto      array = std::get<ir::Place>(item.target->storage);
        grows                 = b.binary(T::Band, grows, same_place(live, array, b, l), l);
        if (const std::optional<TempCell> changed = changed_in_range(i)) {
            grows = b.binary(T::Band, grows, b.binary(T::Eq, changed->get(b, l), int_const(0, 1, b, l), l), l);
        }
        size = b.select(grows, b.convert(end, make_int_type(32, false), false, l), size, l);
    }
    if (const ir::Ref unbounded = without_bound(type); unbounded != type) {
        const ir::Index most =
          b.convert(int_const(static_cast<uint64_t>(std::get<ir::Type>(module_.pool.get(type)).left) + 1, 64, b, l),
                    make_int_type(33, false),
                    false,
                    l); // LRM 7.10.5
        const ir::Index now = b.convert(size, make_int_type(33, false), false, l);
        size = b.convert(b.select(b.binary(T::ULt, most, now, l), most, now, l), make_int_type(32, false), false, l);
    }
    return size;
}

// `operand`, whose objects the range being evaluated takes as bits, with the handles in it made to refer to the
// copies: the range reads the members of its objects itself.
Lowerer::StreamOperand Lowerer::with_copies(StreamOperand operand, hir::Builder& b, ir::SourceLoc l) {
    const RangeScope& range = default_scope_.range;
    if (range.item == nullptr || !range.copies || !streams_objects(*operand.type)) {
        return operand;
    }
    const ir::Ref   ty    = lower_type(*operand.type);
    const ir::Place value = make_arg_temp(ty, b, l);
    const auto      copy  = [&] {
        emit_place_copy(value, operand.place(), ty, b, l);
        const TempCell before = make_temp_cell(make_int_type(64, false), "stream_copies");
        before.set(count_copies(*range.copies, b, l), b, l);
        emit_where_fits(unchanged_objects(b, l), b, l, [&] {
            link_objects(value, ty, *operand.type, range.copies->table, { .checked = operand.type->isClass() }, b, l);
            for (const StreamItem& item : range.items) {
                if (item.filled) {
                    mirror_item(item, *range.copies, before.get(b, l), b, l);
                }
            }
        });
    };
    emit_where_fits(operand.fits, b, l, copy);
    operand.bits = value;
    return operand;
}

// The condition that the range being evaluated has written no object, or nothing if it cannot.
Lowerer::Fits Lowerer::unchanged_objects(hir::Builder& b, ir::SourceLoc l) {
    const std::optional<TempCell>& changed = default_scope_.range.item->objects_changed;
    return changed ? Fits(b.binary(hir::Inst::Tag::Eq, changed->get(b, l), int_const(0, 1, b, l), l)) : std::nullopt;
}

namespace {

using Tag = hir::Inst::Tag;

Tag tag_of(ir::Place p, const hir::Builder& b) {
    return b.tag(ir::place_as_value(p));
}

} // namespace

// The selects of a place from its variable on. `at[0]` is the variable, and a property of an object
// or a member of an interface is one. The first `whole` have an address; the others select bits.
struct Lowerer::SelectPath {
    std::vector<ir::Place> at;
    size_t                 whole = 0;
};

Lowerer::SelectPath Lowerer::select_path(ir::Place p, const hir::Builder& b) {
    SelectPath path;
    for (;;) {
        path.at.push_back(p);
        const std::optional<ir::Place> base = b.selected_from(p);
        if (!base || tag_of(*base, b) == Tag::HandleDeref) {
            break;
        }
        p = *base;
    }
    std::ranges::reverse(path.at);
    const auto bits = [&](ir::Place q) {
        const Tag tag = tag_of(q, b);
        return tag == Tag::BitSelect || tag == Tag::PartSelect || tag == Tag::DynPartSelect;
    };
    path.whole = static_cast<size_t>(std::ranges::find_if(path.at, bits) - path.at.begin());
    return path;
}

// What the selects of `path` from number `from` on, up to `to`, select from `base`.
ir::Place Lowerer::select_along(const SelectPath& path,
                                size_t            from,
                                size_t            to,
                                ir::Place         base,
                                hir::Builder&     b,
                                ir::SourceLoc     l) {
    for (size_t k = from; k < to; ++k) {
        base = b.select_again(path.at[k], base, l);
    }
    return base;
}

// How a read lines up with an operand, or with a part of one that is a concatenation: `at[read]` of
// the one is `at[operand]` of the other, where `cond` holds, and always if it is empty. If `element`
// is set, the operand has a range, and `at[read]` is the element of that number in it.
struct Lowerer::Overlap {
    const StreamItem*        item;
    const AssignTarget*      part;
    uint32_t                 offset; // of the part in the value of the operand
    SelectPath               path;
    size_t                   read;
    size_t                   operand;
    std::optional<ir::Index> cond{};
    std::optional<ir::Index> element{};
};

// Whether two entry selects name one entry, or nothing if that is not compared here. No entry has a key with
// an unknown bit (LRM 7.8.6).
std::optional<ir::Index> Lowerer::same_entry(ir::Place x, ir::Place y, hir::Builder& b, ir::SourceLoc l) {
    const auto select = [&](ir::Place p) {
        return b.extra_data<ir::AssocArg>(b.payload(ir::place_as_value(p)).op_extra.extra);
    };
    const auto     i       = select(x);
    const auto     j       = select(y);
    const ir::Type at      = std::get<ir::Type>(module_.pool.get(i.assoc_type));
    const auto     compare = [&](Tag tag, ir::Index p, ir::Index q) {
        return b.convert(b.binary(tag, p, q, l), make_int_type(1, false), false, l);
    };
    const bool wildcard = at.right != 0; // compared by its number
    if (!wildcard) {
        const auto key = static_cast<ir::Ref>(at.fields_id);
        if (is_string_ref(key)) {
            return compare(Tag::Eq, i.arg, j.arg);
        }
        if (is_agg_abi_ref(key) || is_handle_ref(key) || b.type_of(i.arg).is_real) {
            return std::nullopt;
        }
    }
    const ir::ValueType s  = b.type_of(i.arg);
    const ir::ValueType t  = b.type_of(j.arg);
    const ir::Ref       ty = make_int_type(std::max(s.width, t.width), s.four_state || t.four_state);
    const ir::Index     known =
      b.convert(b.unary(Tag::Lnot, b.unary(Tag::IsUnknown, j.arg, l), l), make_int_type(1, false), false, l);
    return b.binary(
      Tag::Band, known, compare(Tag::CaseEq, b.convert(i.arg, ty, false, l), b.convert(j.arg, ty, false, l)), l);
}

// Whether `variable` is the local that holds a `ref` formal, which can be a part of another variable.
bool Lowerer::is_ref_local(ir::Place variable, const hir::Builder& b) const {
    if (fn_ctx_ == nullptr || tag_of(variable, b) != Tag::Local) {
        return false;
    }
    const uint32_t index = b.payload(ir::place_as_value(variable)).local.index;
    return std::ranges::any_of(fn_ctx_->localmap, [&](const auto& local) {
        return local.second == index && SpeculationScan::is_ref_formal(*local.first);
    });
}

ir::Ref Lowerer::type_of_place(ir::Place p, const hir::Builder& b) const {
    return ir::place_type(module_, nullptr, b, ir::place_as_value(p));
}

// Whether two whole places of one shape are the same storage. One that an invalid index selects is the same as no
// other.
ir::Index Lowerer::same_place(ir::Place x, ir::Place y, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index at = b.find_place(x, y, /*elements=*/false, l);
    return b.convert(b.binary(hir::Inst::Tag::Eq, at, int_const(0, 64, b, l), l), make_int_type(1, false), false, l);
}

// How many elements of an array of the type `array` come before the one with the index `at`, a signed value with
// room for the difference.
ir::Index Lowerer::position_in(ir::Ref array, ir::Index at, hir::Builder& b, ir::SourceLoc l) {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(array));
    if (t.kind != ir::Type::Kind::UnpackedArray) {
        return at;
    }
    const ir::Index left = b.convert(int_const(static_cast<uint64_t>(int64_t{ t.left }), 64, b, l),
                                     make_int_type(b.type_of(at).width, false),
                                     true,
                                     l);
    return t.left > t.right ? b.binary(Tag::Sub, left, at, l) : b.binary(Tag::Sub, at, left, l);
}

// Follows the selects of a read and of an operand from the places `from`, which are one variable where
// `from.cond` holds, and adds what they lead to unless that is two different parts. `several` is whether the
// read may overlap other operands as well.
void Lowerer::follow_selects(const SelectPath&     read,
                             Overlap               from,
                             bool                  several,
                             std::vector<Overlap>& out,
                             hir::Builder&         b,
                             ir::SourceLoc         l) {
    const auto require = [&](ir::Index cond) {
        from.cond = from.cond ? b.binary(Tag::Band, *from.cond, cond, l) : cond;
    };
    // Which elements a queue or dynamic array has once several operands are assigned is found by assigning them
    // to a copy of it.
    const auto grows = [&] {
        return several && storage_class(type_of_place(read.at[from.read], b)) == StorageClass::Container;
    };
    while (from.read + 1 < read.whole && from.operand + 1 < from.path.whole) {
        const ir::Place x   = read.at[from.read + 1];
        const ir::Place y   = from.path.at[from.operand + 1];
        const Tag       tag = tag_of(x, b);
        if (tag != tag_of(y, b) || grows()) {
            break;
        }
        if (tag == Tag::MemberSelect) {
            const auto field = [&](ir::Place p) {
                return b.extra_data<ir::MemberSelect>(b.payload(ir::place_as_value(p)).op_extra.extra).field_index;
            };
            if (field(x) != field(y)) {
                return;
            }
        } else if (tag == Tag::ElemSelect) {
            // By address, which an element that does not exist has none of (LRM 7.4.5). The indices of one
            // element differ where a `ref` formal has another range than its actual. TODO: #1458, a read of the
            // element that a write appends after the last of a queue is not given its value.
            require(same_place(x, y, b, l));
        } else if (tag == Tag::AssocSelect) {
            const std::optional<ir::Index> same = same_entry(x, y, b, l);
            if (!same) {
                break;
            }
            require(*same);
        } else {
            break; // a slice, whose elements have other indices than the array
        }
        ++from.read;
        ++from.operand;
    }
    if (from.item->range != nullptr && from.operand + 1 == from.path.at.size() && from.read + 1 < read.whole &&
        tag_of(read.at[from.read + 1], b) == Tag::ElemSelect && !grows()) {
        // The number of the element, counted in stream order from the first of the range.
        const auto extra = b.payload(ir::place_as_value(read.at[from.read + 1])).op_extra.extra;
        const auto index = b.extra_data<ir::ElemSelect>(extra).index;
        const auto width = std::max(b.type_of(index).width, b.type_of(*from.item->first).width) + 2;
        const auto wide  = make_int_type(width, false);
        const auto i =
          b.convert(b.convert(index, make_int_type(width, b.type_of(index).four_state), true, l), wide, true, l);
        const auto bit1   = make_int_type(1, false);
        const auto holds  = [&](ir::Index v) { return b.convert(v, bit1, false, l); };
        const auto number = [&](int64_t v) {
            const ir::Index bits =
              b.constant(module_.pool.put_int(make_int_type(64, false), static_cast<uint64_t>(v)), l);
            return b.convert(bits, wide, true, l);
        };
        // The two arrays are one, but where a `ref` formal is involved they can have different ranges (LRM 6.22.2).
        const auto first =
          position_in(lower_type(*from.item->operand->type), b.convert(*from.item->first, wide, true, l), b, l);
        const auto k =
          b.binary(Tag::Sub, position_in(b.extra_data<ir::ElemSelect>(extra).array_type, i, b, l), first, l);
        require(holds(b.unary(Tag::Lnot, b.unary(Tag::IsUnknown, index, l), l)));
        require(holds(b.unary(Tag::Lnot, b.binary(Tag::SLt, k, number(0), l), l)));
        require(holds(b.binary(Tag::SLt, k, b.convert(*from.item->count, wide, false, l), l)));
        const ir::Ref array = type_of_place(read.at[from.read], b);
        if (!is_handle_ref(array) || !from.item->checked) {
            // The range can be partly outside an array that it does not resize.
            require(same_place(read.at[from.read + 1], read.at[from.read + 1], b, l));
        } else if (without_bound(array) != array) {
            const int64_t last = std::get<ir::Type>(module_.pool.get(array)).left;
            require(holds(b.unary(Tag::Lnot, b.binary(Tag::SLt, number(last), i, l), l))); // LRM 7.10.5
        }
        from.element = k;
        ++from.read;
    }
    out.push_back(std::move(from));
}

// Adds how the operand, or the part of one, `from` can line up with a read.
void Lowerer::find_overlaps(const SelectPath&     read,
                            Overlap               from,
                            bool                  several,
                            std::vector<Overlap>& out,
                            hir::Builder&         b,
                            ir::SourceLoc         l) {
    const ir::Place x  = read.at.front();
    const ir::Place y  = from.path.at.front();
    const auto      at = [&](size_t i, size_t j, bool certain) {
        if (!certain && !same_shape(type_of_place(read.at[i], b), type_of_place(from.path.at[j], b))) {
            return;
        }
        Overlap next = from;
        next.read    = i;
        next.operand = j;
        if (!certain) {
            const ir::Index same = same_place(read.at[i], next.path.at[j], b, l);
            next.cond            = next.cond ? b.binary(Tag::Band, *next.cond, same, l) : same;
        }
        follow_selects(read, std::move(next), several, out, b, l);
    };
    const auto& p     = b.payload(ir::place_as_value(x));
    const auto& q     = b.payload(ir::place_as_value(y));
    const bool  x_ref = is_ref_local(x, b);
    const bool  y_ref = is_ref_local(y, b);
    if (tag_of(x, b) == tag_of(y, b)) {
        if (tag_of(x, b) == Tag::Signal) {
            if (p.signal == q.signal) {
                at(0, 0, true);
            }
            return;
        }
        if (tag_of(x, b) == Tag::Local) {
            if (p.local.index == q.local.index) {
                at(0, 0, true);
                return;
            }
            if (!x_ref && !y_ref) {
                return;
            }
        }
    }
    at(0, 0, false);
    for (size_t i = 1; y_ref && i < read.whole; ++i) {
        at(i, 0, false);
    }
    for (size_t j = 1; x_ref && j < from.path.whole; ++j) {
        at(0, j, false);
    }
}

// Whether variables of the types `a` and `b` can be one: a `ref` formal and its actual have equivalent types
// (LRM 13.5.2, 6.22.2), which a packed structure and a vector can be, or two arrays of different ranges, and
// each instance of an interface has types of its own.
bool Lowerer::same_shape(ir::Ref a, ir::Ref b) const {
    if (a == b) {
        return true;
    }
    if (storage_class(a) != storage_class(b)) {
        return false;
    }
    const ir::Type s = std::get<ir::Type>(module_.pool.get(a));
    const ir::Type t = std::get<ir::Type>(module_.pool.get(b));
    using Kind       = ir::Type::Kind;
    if (storage_class(a) == StorageClass::Plane) {
        const auto x    = module_.pool.layout(a);
        const auto y    = module_.pool.layout(b);
        const auto bits = [](const ir::Type& type) { return type.kind != Kind::Real && type.kind != Kind::ShortReal; };
        return x.width == y.width && x.domain == y.domain && bits(s) && bits(t);
    }
    if (s.kind != t.kind) {
        return false;
    }
    if (s.kind == Kind::Struct) {
        const auto fields = module_.pool.struct_fields(s.fields_id);
        const auto others = module_.pool.struct_fields(t.fields_id);
        return std::ranges::equal(
          fields, others, [&](const auto& p, const auto& q) { return same_shape(p.type, q.type); });
    }
    if (s.kind == Kind::UnpackedArray && ir::types::array_dim(s) != ir::types::array_dim(t)) {
        return false;
    }
    if (s.kind == Kind::Assoc &&
        (s.right != t.right ||
         (s.right == 0 && !same_shape(static_cast<ir::Ref>(s.fields_id), static_cast<ir::Ref>(t.fields_id))))) {
        return false;
    }
    return same_shape(s.element, t.element);
}

// Whether a variable of the type `type` can hold one of the type `part`.
bool Lowerer::type_holds(ir::Ref type, ir::Ref part) const {
    const ir::Type t = std::get<ir::Type>(module_.pool.get(type));
    if (same_shape(type, part)) {
        return true;
    }
    if (t.kind == ir::Type::Kind::Struct && !t.is_packed) {
        return std::ranges::any_of(module_.pool.struct_fields(t.fields_id),
                                   [&](const auto& field) { return type_holds(field.type, part); });
    }
    return (t.kind == ir::Type::Kind::UnpackedArray || is_handle_ref(type)) && type_holds(t.element, part);
}

// Emits `use` where `ref` is in the storage of an element of `array`, for the position of that element.
template<typename Use>
void Lowerer::emit_where_held(ir::Place ref, ir::Place array, hir::Builder& b, ir::SourceLoc l, const Use& use) {
    const ir::Index at = b.find_place(ref, array, /*elements=*/true, l);
    emit_when(b.binary(Tag::Ne, at, int_const(UINT64_MAX, 64, b, l), l), b, l, [&] { use(at); });
}

// Calls `use` with the part of `mirror`, of type `type`, that is where `ref` is in `live`, a variable of
// that type, if it is in it.
template<typename Use>
void Lowerer::find_ref_inside(ir::Place     ref,
                              ir::Place     live,
                              ir::Place     mirror,
                              ir::Ref       type,
                              hir::Builder& b,
                              ir::SourceLoc l,
                              const Use&    use) {
    const ir::Ref wanted = type_of_place(ref, b);
    if (same_shape(type, wanted)) {
        emit_when(same_place(ref, live, b, l), b, l, [&] { use(mirror); });
        return;
    }
    if (!type_holds(type, wanted)) {
        return;
    }
    const ir::Type t    = std::get<ir::Type>(module_.pool.get(type));
    const auto     into = [&](ir::Ref part) {
        return [&, part](ir::Place at) { find_ref_inside(ref, at, b.select_again(at, mirror, l), part, b, l, use); };
    };
    if (t.kind == ir::Type::Kind::Struct) {
        const auto fields = module_.pool.struct_fields(t.fields_id);
        for (uint32_t i = 0; i < fields.size(); ++i) {
            into(fields[i].type)(b.member_select(live, i, type, l));
        }
    } else if (t.kind == ir::Type::Kind::Assoc) {
        emit_entry_loop(live, type, b, l, into(t.element));
    } else {
        emit_where_held(ref, live, b, l, [&](ir::Index at) {
            const bool      fixed = t.kind == ir::Type::Kind::UnpackedArray;
            const ir::Index first = int_const(fixed ? static_cast<uint64_t>(int64_t{ t.left }) : 0, 64, b, l);
            into(t.element)(stream_range_elem(live, type, first, at, fixed && t.left > t.right, b, l));
        });
    }
}

ir::Place Lowerer::range_value_element(const StreamItem& item, ir::Index number, hir::Builder& b, ir::SourceLoc l) {
    const ir::Index at = b.convert(number, make_int_type(32, false), false, l);
    return b.elem_select(*item.value, at, type_of_place(*item.value, b), l);
}

// A place that holds what `live` will once the operands `which` of `items` have been assigned, in that
// order: a part of the value of one, or a copy of `live` with their values put in.
ir::Place Lowerer::unpacked_place(ir::Place                   live,
                                  std::span<const size_t>     which,
                                  std::span<const StreamItem> items,
                                  hir::Builder&               b,
                                  ir::SourceLoc               l) {
    const SelectPath     read = select_path(live, b);
    std::vector<Overlap> overlaps;
    std::vector<Overlap> parts; // of the operands, not lined up
    for (const size_t i : which) {
        std::optional<ir::Index> unchanged;
        if (const std::optional<TempCell> changed = changed_in_range(i)) {
            unchanged = b.binary(Tag::Eq, changed->get(b, l), int_const(0, 1, b, l), l);
        }
        for_each_part(*items[i].target, 0, [&](const AssignTarget& part, uint32_t offset) {
            parts.push_back({ .item    = &items[i],
                              .part    = &part,
                              .offset  = offset,
                              .path    = select_path(part_storage(part), b),
                              .read    = 0,
                              .operand = 0,
                              .cond    = unchanged });
            find_overlaps(read, parts.back(), which.size() > 1, overlaps, b, l);
        });
    }
    // A `ref` formal can also be inside what is read, or what is read, inside an operand.
    const bool inside = is_ref_local(read.at.front(), b) || std::ranges::any_of(parts, [&](const Overlap& o) {
                            return is_ref_local(o.path.at.front(), b);
                        });
    if (overlaps.empty() && !inside) {
        return live;
    }
    if (!inside && !overlaps.back().cond && overlaps.back().operand + 1 == overlaps.back().path.at.size()) {
        const Overlap& last = overlaps.back();
        if (last.element || (last.item->range == nullptr && last.part == &*last.item->target &&
                             std::holds_alternative<ir::Place>(last.part->storage))) {
            const ir::Place value =
              last.element ? range_value_element(*last.item, *last.element, b, l) : *last.item->value;
            return select_along(read, last.read + 1, read.at.size(), value, b, l);
        }
    }

    // Copy the smallest part of the variable that holds the read and lines up with every operand.
    size_t level = read.whole - 1;
    for (const Overlap& o : overlaps) {
        level = std::min(level, o.read);
    }
    const ir::Ref   type = type_of_place(read.at[level], b);
    const ir::Place copy = make_arg_temp(type, b, l);
    emit_place_copy(copy, read.at[level], type, b, l);
    const auto put = [&](const Overlap& o, ir::Place at) {
        at = select_along(o.path, o.operand + 1, o.path.at.size(), at, b, l);
        if (o.element) {
            emit_place_copy(at, range_value_element(*o.item, *o.element, b, l), type_of_place(at, b), b, l);
        } else {
            store_part(*o.item, *o.part, o.offset, at, b, l, {});
        }
    };
    // In the order of the operands: the last one that has a part in common decides.
    for (const Overlap& o : parts) {
        for (const Overlap& lined_up : overlaps) {
            if (lined_up.item == o.item && lined_up.part == o.part) {
                emit_where_fits(lined_up.cond, b, l, [&] {
                    put(lined_up, select_along(read, level + 1, lined_up.read + 1, copy, b, l));
                });
            }
        }
        const ir::Place variable = o.path.at.front();
        emit_where_fits(o.cond, b, l, [&] {
            if (is_ref_local(variable, b) && !same_shape(type, type_of_place(variable, b))) {
                find_ref_inside(variable, read.at[level], copy, type, b, l, [&](ir::Place at) { put(o, at); });
            }
            if (is_ref_local(read.at.front(), b) && o.path.whole == o.path.at.size()) {
                const ir::Place ref = read.at.front();
                const auto      use = [&](ir::Place value) {
                    emit_place_copy(copy, select_along(read, 1, level + 1, value, b, l), type, b, l);
                };
                const ir::Ref whole = type_of_place(o.path.at.back(), b);
                const ir::Ref elem  = std::get<ir::Type>(module_.pool.get(whole)).element;
                if (o.item->range != nullptr && type_holds(elem, type_of_place(ref, b))) {
                    const ir::Place array   = o.path.at.back();
                    const ir::Ref   operand = lower_type(*o.item->operand->type);
                    emit_where_held(ref, array, b, l, [&](ir::Index at) {
                        const auto      wide  = make_int_type(b.type_of(*o.item->first).width + 2, false);
                        const ir::Index first = position_in(operand, b.convert(*o.item->first, wide, true, l), b, l);
                        const ir::Index k     = b.binary(Tag::Sub, b.convert(at, wide, false, l), first, l);
                        // A negative number of an element is a large one.
                        const ir::Index some = b.binary(Tag::ULt, k, b.convert(*o.item->count, wide, false, l), l);
                        emit_when(some, b, l, [&] {
                            const ir::Index number = b.convert(k, make_int_type(64, false), false, l);
                            const ir::Place element =
                              stream_range_elem(array, operand, *o.item->first, number, o.item->down, b, l);
                            find_ref_inside(ref, element, range_value_element(*o.item, number, b, l), elem, b, l, use);
                        });
                    });
                } else if (o.item->range == nullptr && !is_handle_ref(whole) &&
                           !same_shape(whole, type_of_place(ref, b))) {
                    find_ref_inside(ref, o.path.at.back(), *o.item->value, whole, b, l, use);
                }
            }
        });
    }
    return select_along(read, level + 1, read.at.size(), copy, b, l);
}

// What the range being evaluated sees at `live`, which the operands `which` can have written. An object that has a
// copy is read there: a copy has what all operands before the range write to its object.
ir::Place Lowerer::range_view(ir::Place live, std::span<const size_t> which, hir::Builder& b, ir::SourceLoc l) {
    const RangeScope&   range = default_scope_.range;
    std::vector<size_t> plain;
    std::ranges::copy_if(which, std::back_inserter(plain), [&](size_t i) { return range.items[i].shape.written; });
    const auto without_copies = [&](ir::Place at) {
        return plain.empty() ? at : unpacked_place(at, plain, range.items, b, l);
    };
    if (!range.copies || std::ranges::none_of(which, [&](size_t i) { return range.items[i].shape.objects; })) {
        return without_copies(live);
    }
    const Fits       unchanged = unchanged_objects(b, l);
    const SelectPath read      = select_path(live, b);
    const ir::Place  root      = read.at.front();
    const ir::Index  zero      = int_const(0, 64, b, l);
    if (is_ref_local(root, b)) {
        const ir::Ref   type  = type_of_place(root, b);
        const ir::Place value = make_arg_temp(type, b, l);
        emit_place_copy(value, without_copies(root), type, b, l);
        emit_where_fits(unchanged, b, l, [&] {
            const std::array<ir::Place, 2> refs{ root, value };
            emit_on_copies({ .op = ObjectStreams::Op::ReadRef, .type = type }, *range.copies, refs, zero, b, l);
        });
        return select_along(read, 1, read.at.size(), value, b, l);
    }
    const std::optional<ir::Index> handle = object_of(root, b);
    if (!handle) {
        return without_copies(live);
    }
    ir::Index copy = find_copy(*handle, *range.copies, l, b);
    if (unchanged) {
        copy = b.select(*unchanged, copy, zero, l);
    }
    const ir::Index found = b.binary(Tag::Ne, copy, zero, l);
    if (plain.empty()) {
        const ir::Index own = b.convert(*handle, make_int_type(64, false), false, l);
        return select_along(read, 1, read.at.size(), in_object(root, b.select(found, copy, own, l), b, l), b, l);
    }
    const ir::Ref   type  = type_of_place(read.at[read.whole - 1], b);
    const ir::Place value = make_arg_temp(type, b, l);
    emit_place_copy(value, without_copies(read.at[read.whole - 1]), type, b, l);
    emit_when(found, b, l, [&] {
        emit_place_copy(value, select_along(read, 1, read.whole, in_object(root, copy, b, l), b, l), type, b, l);
    });
    return select_along(read, read.whole, read.at.size(), value, b, l);
}

// The handle that `root`, the first place of a SelectPath, is a property of the object of.
std::optional<ir::Index> Lowerer::object_of(ir::Place root, const hir::Builder& b) {
    const std::optional<ir::Place> object = b.selected_from(root);
    if (!object || tag_of(*object, b) != Tag::HandleDeref) {
        return std::nullopt;
    }
    return b.payload(ir::place_as_value(*object)).op_type.op;
}

// The property `root` of another object of the class.
ir::Place Lowerer::in_object(ir::Place root, ir::Index handle, hir::Builder& b, ir::SourceLoc l) {
    const ir::Place object = *b.selected_from(root);
    const ir::Ref   cls    = b.payload(ir::place_as_value(object)).op_type.type;
    return b.select_again(root, b.handle_deref(b.convert(handle, cls, false, l), cls, l), l);
}

// Gives the copies with number `from` or higher what `item`, which has its value, writes to their objects by another
// name: a property, or a `ref` formal that refers to a part of one.
void Lowerer::mirror_item(const StreamItem&   item,
                          const ObjectCopies& copies,
                          ir::Index           from,
                          hir::Builder&       b,
                          ir::SourceLoc       l) {
    if (!item.shape.written) {
        return;
    }
    for_each_part(*item.target, 0, [&](const AssignTarget& part, uint32_t offset) {
        const SelectPath path  = select_path(part_storage(part), b);
        const ir::Place  root  = path.at.front();
        const auto       store = [&](ir::Place object) {
            store_part(item, part, offset, select_along(path, 1, path.at.size(), object, b, l), b, l, {});
        };
        if (is_ref_local(root, b)) {
            const ir::Ref                  type  = type_of_place(root, b);
            const ir::Place                value = make_arg_temp(type, b, l);
            const std::array<ir::Place, 2> refs{ root, value };
            emit_place_copy(value, root, type, b, l);
            emit_on_copies({ .op = ObjectStreams::Op::ReadRef, .type = type }, copies, refs, from, b, l);
            store(value);
            emit_on_copies({ .op = ObjectStreams::Op::WriteRef, .type = type }, copies, refs, from, b, l);
        } else if (const std::optional<ir::Index> handle = object_of(root, b)) {
            const ir::Index copy = find_object(*handle, copies.table, from, /*back=*/false, b, l);
            emit_when(
              b.binary(Tag::Ne, copy, int_const(0, 64, b, l), l), b, l, [&] { store(in_object(root, copy, b, l)); });
        }
    });
}

// Where `ref` refers to a part of `live`, a variable of the type `type`, gives `value` what that part of `mirror` has,
// or with `write` the reverse.
void Lowerer::copy_referenced(ir::Place     ref,
                              ir::Place     live,
                              ir::Place     mirror,
                              ir::Ref       type,
                              ir::Place     value,
                              bool          write,
                              hir::Builder& b,
                              ir::SourceLoc l) {
    find_ref_inside(ref, live, mirror, type, b, l, [&](ir::Place part) {
        emit_place_copy(write ? part : value, write ? value : part, type_of_place(value, b), b, l);
    });
}

} // namespace clotho::lower
