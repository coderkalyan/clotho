// SPDX-License-Identifier: MIT

//! What the operators of a model mean.

use crate::model::{BinaryOperator, Expr, Node, UnaryOperator};
use crate::request::{Cause, Value};
use crate::width::Width;

/// [`evaluate`] when operands can depend on random variables: the [`Value`] of an
/// operator, given those of its operands.
///
/// The errors follow the guard rules of 18.5.12 and Figure 18-3, in which ERROR
/// takes precedence over RANDOM: `random || error` is an error, although some values
/// of the random variables would make the left side true. In Examples 1 and 2 of
/// that clause, Case 2, a null handle in one term of a disjunction is an error
/// "irrespective of the other conditions", including the terms on random variables.
/// Only a known operand that decides the result (0 for `&&`, 1 for `||`) hides an
/// error, and with a known condition so does `?:` for the operand it does not select
/// (11.4.11).
///
/// A division or remainder by a known 0 is an error even if the dividend is random,
/// because the error follows from the values of the call alone (18.3, 18.5.12).
pub(crate) fn evaluate_state(
    node: &Node,
    width: Width,
    operand: impl Fn(Expr) -> (Width, Value),
) -> Value {
    let known = |expr: Expr| match operand(expr) {
        (width, Value::Known(value)) => (width, Some(value)),
        (width, Value::Random | Value::Error(_)) => (width, None),
    };
    // An error of a member is only one of the result where state selects that member.
    if let Node::Element { position, members } = node {
        return match operand(*position).1 {
            Value::Known(at) => {
                let member = usize::try_from(at).ok().and_then(|at| members.get(at));
                member.map_or(Value::Error(Cause::Missing), |&member| operand(member).1)
            }
            other => other,
        };
    }
    // `evaluate` has a result without all operands only where the known ones decide
    // it. The caller gives the values of variables, so it needs none here.
    if let Some(value) = evaluate(node, width, &[], known) {
        return Value::Known(value);
    }
    let mut cause = None;
    let mut random = false;
    for expr in node.relevant_operands(|expr| known(expr).1) {
        match operand(expr).1 {
            Value::Error(of) => cause = cause.max(Some(of)),
            Value::Random => random = true,
            Value::Known(_) => {}
        }
    }
    // An error wins over a random operand (Figure 18-3).
    if let Some(cause) = cause {
        return Value::Error(cause);
    }
    let by_zero = matches!(
        node,
        Node::Binary {
            operator: BinaryOperator::DivideUnsigned
                | BinaryOperator::RemainderUnsigned
                | BinaryOperator::DivideSigned
                | BinaryOperator::RemainderSigned,
            right,
            ..
        } if known(*right).1 == Some(0)
    );
    // If all operands that count are known, the operator is undefined for them, which
    // is an error too (11.4.3, 18.5.12).
    if random && !by_zero {
        Value::Random
    } else {
        Value::Error(Cause::Invalid)
    }
}

/// The value of an expression of width `width` that is `node`, or `None` if it is
/// undefined.
///
/// `operand` gives the width and the value of an operand, and `variables` gives the
/// values of the variables. Every value fits its width.
pub(crate) fn evaluate(
    node: &Node,
    width: Width,
    variables: &[u64],
    operand: impl Fn(Expr) -> (Width, Option<u64>),
) -> Option<u64> {
    let value_of = |expr: Expr| operand(expr).1;
    let result = match node {
        Node::Variable(number) => variables[*number],
        Node::Constant(constant) => *constant,
        Node::Unary {
            operator,
            operand: expr,
        } => unary(*operator, operand(*expr))?,
        Node::Binary {
            operator,
            left,
            right,
        } => binary(*operator, operand(*left), operand(*right))?,
        // Only the selected operand counts, so the other one may be undefined.
        Node::Select {
            condition,
            then,
            otherwise,
        } => value_of(if value_of(*condition)? == 1 {
            *then
        } else {
            *otherwise
        })?,
        Node::Inside { value, ranges } => {
            let value = value_of(*value)?;
            // Only the first range that does not end below the value can hold it.
            let first = ranges.partition_point(|range| range.high < value);
            u64::from(ranges.get(first).is_some_and(|range| range.low <= value))
        }
        Node::Table { index, entries } => *entries.get(usize::try_from(value_of(*index)?).ok()?)?,
        Node::Element { position, members } => {
            value_of(*members.get(usize::try_from(value_of(*position)?).ok()?)?)?
        }
        Node::Unique(operands) => {
            let values = operands.iter().map(|&expr| value_of(expr));
            let mut values = values.collect::<Option<Vec<_>>>()?;
            values.sort_unstable();
            u64::from(values.windows(2).all(|pair| pair[0] != pair[1]))
        }
        Node::Sum(operands) => operands.iter().try_fold(0u64, |total, &expr| {
            Some(total.wrapping_add(value_of(expr)?))
        })?,
        Node::List { .. } => unreachable!("joining replaces a list"),
    };
    // Operators compute in 64 bits; this is where a result is cut to its width.
    Some(result & width.max_value())
}

/// The result of a one-operand operator on the width and value of its operand, before
/// it is cut to the width of the expression.
fn unary(operator: UnaryOperator, (width, value): (Width, Option<u64>)) -> Option<u64> {
    let value = value?;
    Some(match operator {
        UnaryOperator::Not => !value,
        UnaryOperator::ZeroExtend | UnaryOperator::Truncate => value,
        UnaryOperator::SignExtend => signed(value, width) as u64,
        UnaryOperator::CountOnes => u64::from(value.count_ones()),
    })
}

/// The result of a two-operand operator on the widths and values of its operands. The
/// caller cuts it to the width of the expression.
pub(crate) fn binary(
    operator: BinaryOperator,
    (width, left): (Width, Option<u64>),
    (right_width, right): (Width, Option<u64>),
) -> Option<u64> {
    use BinaryOperator::*;
    let (a, b) = match (operator, left, right) {
        // A 0 decides `logical_and` and a 1 decides `logical_or`, whatever the other
        // operand is, undefined included (Figure 18-3).
        (LogicalAnd, Some(0), _) | (LogicalAnd, _, Some(0)) => return Some(0),
        (LogicalOr, Some(1), _) | (LogicalOr, _, Some(1)) => return Some(1),
        _ => (left?, right?),
    };
    // `width` is that of both operands, except for shifts and `concat`, where it is
    // that of the first one.
    Some(match operator {
        Subtract => a.wrapping_sub(b),
        Multiply => a.wrapping_mul(b),
        DivideUnsigned => a.checked_div(b)?,
        RemainderUnsigned => a.checked_rem(b)?,
        // The wrapping forms give `min / -1 = min` with remainder 0 at width 64. At
        // smaller widths the quotient 2^(width - 1) is cut to `min`.
        DivideSigned => (b != 0).then(|| signed(a, width).wrapping_div(signed(b, width)) as u64)?,
        RemainderSigned => {
            (b != 0).then(|| signed(a, width).wrapping_rem(signed(b, width)) as u64)?
        }
        And | LogicalAnd => a & b,
        Or | LogicalOr => a | b,
        Xor => a ^ b,
        // Amounts from the width to 63 leave nothing inside the width.
        ShiftLeft => {
            if b < 64 {
                a << b
            } else {
                0
            }
        }
        ShiftRight => {
            if b < 64 {
                a >> b
            } else {
                0
            }
        }
        // A shift by 63 already leaves only copies of the sign bit.
        ShiftRightSigned => (signed(a, width) >> b.min(63)) as u64,
        Concat => (a << right_width.bits()) | b,
        Equal => u64::from(a == b),
        Less => u64::from(a < b),
        LessSigned => u64::from(signed(a, width) < signed(b, width)),
    })
}

/// The two's complement value of the low `width` bits of `value`.
fn signed(value: u64, width: Width) -> i64 {
    let unused = 64 - width.bits();
    ((value << unused) as i64) >> unused
}
