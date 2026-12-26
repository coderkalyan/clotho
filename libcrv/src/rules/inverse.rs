// SPDX-License-Identifier: MIT

//! Finding an operand from the result of an operator and its other operands.
//!
//! An operator is *invertible* in an operand if, whatever values the other operands
//! have, no two values of that operand give the same result. Where the operand is
//! looked for, it can then be computed instead of chosen.

use crate::model::{BinaryOperator, Expr, Node, UnaryOperator};
use crate::width::Width;

/// Whether `node` is invertible in the operand at `position`, in the order of
/// [`Node::operands`].
///
/// `result` is the value of the node if it has only one possibility, and `operand`
/// gives the width of an operand and likewise its value. A comparison of operands
/// wider than one bit is invertible only if it has to be 1, a product only by a known
/// odd factor, and a `?:` only in the arm that a known condition selects.
pub(crate) fn is_invertible(
    node: &Node,
    position: usize,
    result: Option<u64>,
    operand: impl Fn(Expr) -> (Width, Option<u64>),
) -> bool {
    use BinaryOperator::*;
    match node {
        Node::Unary { operator, .. } => matches!(
            operator,
            UnaryOperator::Not | UnaryOperator::ZeroExtend | UnaryOperator::SignExtend
        ),
        Node::Binary {
            operator,
            left,
            right,
        } => {
            let (followed, other) = if position == 0 {
                (*left, *right)
            } else {
                (*right, *left)
            };
            match operator {
                Subtract | Xor | Concat => true,
                Equal => result == Some(1) || operand(followed).0 == Width::BOOLEAN,
                Multiply => operand(other).1.is_some_and(|factor| factor & 1 == 1),
                _ => false,
            }
        }
        Node::Select { condition, .. } => operand(*condition)
            .1
            .is_some_and(|condition| position == if condition == 1 { 1 } else { 2 }),
        Node::Sum(_) => true,
        _ => false,
    }
}

/// The value of the operand at `position` with which `node` is `result`, for a
/// position in which it [is invertible](is_invertible). `operand` gives the width and
/// value of the other operands; `None` if one of them is undefined.
///
/// If some value of the operand gives `result`, this returns it. Otherwise it returns
/// some value of the operand's width, so the caller has to check the outcome.
pub(crate) fn inverse(
    node: &Node,
    position: usize,
    result: u64,
    operand: impl Fn(Expr) -> (Width, Option<u64>),
) -> Option<u64> {
    use BinaryOperator::*;
    let followed = node.operands().nth(position).expect("an operand");
    let width = operand(followed).0;
    let found = match node {
        Node::Unary {
            operator: UnaryOperator::Not,
            ..
        } => !result,
        // An extension keeps the operand in its low bits, and a `?:` passes it on.
        Node::Unary { .. } | Node::Select { .. } => result,
        Node::Binary {
            operator,
            left,
            right,
        } => {
            let (other_width, other) = operand(if position == 0 { *right } else { *left });
            let other = other?;
            match operator {
                Subtract if position == 0 => result.wrapping_add(other),
                Subtract => other.wrapping_sub(result),
                Xor => result ^ other,
                // 1 keeps the other value; 0, of one bit, takes the opposite one.
                Equal => other ^ result ^ 1,
                Multiply => result.wrapping_mul(odd_inverse(other)),
                // The high part is above the low one, which is `right`.
                Concat if position == 0 => result >> other_width.bits(),
                Concat => result,
                _ => unreachable!("{operator:?} is not invertible"),
            }
        }
        Node::Sum(operands) => {
            let mut rest = result;
            for (at, &term) in operands.iter().enumerate() {
                if at != position {
                    rest = rest.wrapping_sub(operand(term).1?);
                }
            }
            rest
        }
        _ => unreachable!("not invertible"),
    };
    Some(found & width.max_value())
}

/// The `choice`-th of the values `y` with `factor * y` equal to `product` modulo
/// 2^width, or `None` if there are not that many.
///
/// Write `factor` as `2^k` times an odd number, with `k` the width for a `factor` of
/// 0. There is no such `y` unless `2^k` divides `product`, and else there are `2^k`:
/// the odd number fixes the low `width - k` bits of `y`, and its top `k` bits are
/// free. So different choices give different values, and every such `y` has one.
pub(crate) fn factor_of(product: u64, factor: u64, choice: u64, width: Width) -> Option<u64> {
    let bits = width.bits();
    let k = factor.trailing_zeros().min(bits);
    if product.trailing_zeros().min(bits) < k || u128::from(choice) >= 1 << k {
        return None;
    }
    let low = if k == bits {
        0
    } else {
        let odd = odd_inverse(factor >> k);
        (product >> k).wrapping_mul(odd) & (width.max_value() >> k)
    };
    // With all 64 bits low there is no free one, and `choice` is 0.
    Some(low | choice.checked_shl(bits - k).unwrap_or(0))
}

/// The number that the odd `factor` times is 1 modulo 2^64, and so modulo every
/// smaller power of two.
fn odd_inverse(factor: u64) -> u64 {
    // An odd number is its own inverse modulo 8, and each step of Newton's method
    // doubles the number of correct low bits.
    (0..5).fold(factor, |guess, _| {
        guess.wrapping_mul(2u64.wrapping_sub(factor.wrapping_mul(guess)))
    })
}
