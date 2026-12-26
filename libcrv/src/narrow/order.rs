// SPDX-License-Identifier: MIT

//! The comparisons that every solution satisfies.

use super::Narrowed;
use crate::model::{BinaryOperator, Expr, Model, Node};

/// That `from` is at most `to` in every solution, or below it if `strict`.
#[derive(Clone, Copy)]
pub(crate) struct Comparison {
    pub(crate) from: Expr,
    pub(crate) to: Expr,
    pub(crate) strict: bool,
    /// Whether the order is that of two's complement numbers.
    pub(crate) signed: bool,
}

/// What `expr` says, if it is a `<` whose outcome `narrowed` has decided.
pub(crate) fn comparison(model: &Model, narrowed: &Narrowed, expr: Expr) -> Option<Comparison> {
    let Node::Binary {
        operator: operator @ (BinaryOperator::Less | BinaryOperator::LessSigned),
        left,
        right,
    } = *model.node(expr)
    else {
        return None;
    };
    // It is so in every solution: `left < right`, or else `right <= left`.
    let value = narrowed.decided(expr)??;
    let (from, to, strict) = match value {
        1 => (left, right, true),
        _ => (right, left, false),
    };
    let signed = operator == BinaryOperator::LessSigned;
    Some(Comparison {
        from,
        to,
        strict,
        signed,
    })
}
