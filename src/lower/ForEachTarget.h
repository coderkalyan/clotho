#pragma once

#include "lower/Lowerer.h"

#include <ranges>

#include <slang/ast/Expression.h>
#include <slang/ast/expressions/AssignmentExpressions.h>
#include <slang/ast/expressions/ConversionExpression.h>
#include <slang/ast/expressions/OperatorExpressions.h>
#include <slang/ast/expressions/SelectExpressions.h>
#include <slang/util/SmallVector.h>

namespace clotho::lower {

// Walks an assignment target and calls `on_place` for each variable, net, or select or member
// of one that it writes, in source order. Concatenations, streaming concatenations, assignment
// patterns, conversions and the wrapper of an output argument are looked through, nested ones
// included (LRM 10.9, 11.4.12, 11.4.14.3, 13.5).
//
// After each place, `on_read` gets the expressions that the target only reads to find it: the
// indices and part-select bounds of the place, from the one nearest the variable, those of a
// `with` range included.
//
// A class handle in a stream is no place, since the stream writes the members of its object (LRM
// 11.4.14.3). `on_object` gets each operand of a stream that holds a handle, before the places of
// that stream, and `on_place` gets the operand too if something else in it is written.
template<class OnPlace, class OnRead, class OnObject>
void for_each_target(const slang::ast::Expression& lhs, OnPlace&& on_place, OnRead&& on_read, OnObject&& on_object) {
    using slang::ast::Expression;
    using slang::ast::ExpressionKind;

    // The next in source order is on top.
    slang::SmallVector<const Expression*, 8> work;
    work.push_back(&lhs);
    const auto push_in_order = [&](auto&& expressions) {
        for (const Expression* e : std::views::reverse(expressions)) {
            work.push_back(e);
        }
    };
    slang::SmallVector<const Expression*, 4> selects;
    while (!work.empty()) {
        const Expression& e = *work.back();
        work.pop_back();
        switch (e.kind) {
            case ExpressionKind::Concatenation:
                push_in_order(e.as<slang::ast::ConcatenationExpression>().operands());
                continue;
            case ExpressionKind::Streaming: {
                const auto streams = e.as<slang::ast::StreamingConcatenationExpression>().streams();
                // A `with` range is a select of the operand it follows.
                const auto target = [](const auto& stream) -> const Expression& {
                    return stream.withExpr != nullptr ? *stream.withExpr : *stream.operand;
                };
                const auto nested = [](const auto& stream) {
                    return stream.operand->kind == ExpressionKind::Streaming;
                };
                for (const auto& stream : streams) {
                    if (!nested(stream) && Lowerer::streams_objects(*stream.operand->type)) {
                        on_object(target(stream));
                    }
                }
                for (const auto& stream : std::views::reverse(streams)) {
                    if (nested(stream) || !Lowerer::streams_only_objects(*stream.operand->type)) {
                        work.push_back(&target(stream));
                    }
                }
                continue;
            }
            case ExpressionKind::SimpleAssignmentPattern:
            case ExpressionKind::StructuredAssignmentPattern:
            case ExpressionKind::ReplicatedAssignmentPattern:
                push_in_order(static_cast<const slang::ast::AssignmentPatternExpressionBase&>(e).elements());
                continue;
            case ExpressionKind::Conversion:
                work.push_back(&e.as<slang::ast::ConversionExpression>().operand());
                continue;
            case ExpressionKind::Assignment:
                work.push_back(&e.as<slang::ast::AssignmentExpression>().left());
                continue;
            default:
                break;
        }

        on_place(e);
        selects.clear();
        for (const Expression* cur = &e;;) {
            if (cur->kind == ExpressionKind::ElementSelect) {
                selects.push_back(cur);
                cur = &cur->as<slang::ast::ElementSelectExpression>().value();
            } else if (cur->kind == ExpressionKind::RangeSelect) {
                selects.push_back(cur);
                cur = &cur->as<slang::ast::RangeSelectExpression>().value();
            } else if (cur->kind == ExpressionKind::MemberAccess) {
                cur = &cur->as<slang::ast::MemberAccessExpression>().value();
            } else if (cur->kind == ExpressionKind::Conversion) {
                cur = &cur->as<slang::ast::ConversionExpression>().operand();
            } else {
                break;
            }
        }
        for (const Expression* select : std::views::reverse(selects)) {
            if (const auto* element = select->as_if<slang::ast::ElementSelectExpression>()) {
                on_read(element->selector());
            } else {
                const auto& range = select->as<slang::ast::RangeSelectExpression>();
                on_read(range.left());
                on_read(range.right());
            }
        }
    }
}

// As above, where the handle of an object in a stream is one more expression that is read.
template<class OnPlace, class OnRead>
void for_each_target(const slang::ast::Expression& lhs, OnPlace&& on_place, OnRead&& on_read) {
    for_each_target(lhs, on_place, on_read, on_read);
}

} // namespace clotho::lower
