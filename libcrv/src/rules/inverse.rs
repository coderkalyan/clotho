// SPDX-License-Identifier: MIT

//! Finding an operand from the result of an operator and its other operands.
//!
//! An operator is *invertible* in an operand if, whatever values the other operands
//! have, no two values of that operand give the same result. Where the operand is
//! looked for, it can then be computed instead of chosen.
//!
//! A product by `odd * 2^k` is a product by `odd` and a left shift by `k`, and the
//! result of it, or of a left shift by `k`, says nothing of the top `k` bits of the
//! operand. They count as invertible up to those bits, which are then
//! [chosen](lost_values).
//!
//! A product of two factors that are not known is invertible in neither. Once one of
//! them has been drawn, the other has as many lost bits as that one has trailing
//! zeros, which the [result](factor_bits) bounds unless it is 0.

use super::bits::high_bits;
use crate::model::{BinaryOperator, Expr, Node, UnaryOperator};
use crate::set::Set;
use crate::width::Width;

/// Whether `node` is invertible in the operand at `position`, in the order of
/// [`Node::operands`].
///
/// `result` is the value of the node if it has only one possibility, and `operand`
/// gives the width of an operand and likewise its value. A comparison of operands
/// wider than one bit is invertible only if it has to be 1, a product only by a known
/// factor other than 0, a left shift only by a known amount below the width, and a
/// `?:` only in the arm that a known condition selects.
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
            let followed = if position == 0 { *left } else { *right };
            match operator {
                Subtract | Xor | Concat => true,
                Equal => result == Some(1) || operand(followed).0 == Width::BOOLEAN,
                Multiply | ShiftLeft => odd_and_shift(node, position, operand).is_some(),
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

/// The odd factor and the shift that `node` applies to its operand at `position`, if
/// it is a product by a known factor other than 0 or a left shift by a known amount
/// below the width.
fn odd_and_shift(
    node: &Node,
    position: usize,
    operand: impl Fn(Expr) -> (Width, Option<u64>),
) -> Option<(u64, u32)> {
    let Node::Binary {
        operator,
        left,
        right,
    } = *node
    else {
        return None;
    };
    let other = if position == 0 { right } else { left };
    let (_, other) = operand(other);
    match operator {
        BinaryOperator::Multiply => {
            let factor = other.filter(|&factor| factor != 0)?;
            let shift = factor.trailing_zeros();
            Some((factor >> shift, shift))
        }
        // The amount has a width of its own, the shifted operand that of the result.
        BinaryOperator::ShiftLeft if position == 0 => {
            let amount = other.filter(|&amount| amount < u64::from(operand(left).0.bits()))?;
            Some((1, amount as u32))
        }
        _ => None,
    }
}

/// The number of top bits of the operand at `position` that the result of `node` and
/// its other operands say nothing of, for a position in which it
/// [is invertible](is_invertible).
pub(super) fn lost_bits(
    node: &Node,
    position: usize,
    operand: impl Fn(Expr) -> (Width, Option<u64>),
) -> u32 {
    odd_and_shift(node, position, operand).map_or(0, |(_, shift)| shift)
}

/// What the [`lost_bits`] of the operand at `position` can be if it takes only
/// `values`: their top bits. `None` if the result of `node` loses none.
pub(crate) fn lost_values(
    node: &Node,
    position: usize,
    operand: impl Fn(Expr) -> (Width, Option<u64>),
    values: &Set,
) -> Option<Set> {
    let lost = Width::new(lost_bits(node, position, operand))?;
    Some(high_bits(values, lost))
}

/// What the lost bits of a factor of `node`, a product, can be if the other factor is
/// drawn first and the result is one of `results`: with `k` trailing zeros of the
/// drawn one they are its top `k` bits, and `k` is at most the number of trailing
/// zeros of the result. So there is one choice for each value of `m` bits, `m` being
/// the most trailing zeros of a result, and [`inverse`] rejects those that `k` leaves
/// no room for. `None` if `node` is no product, or if it can be 0, which says nothing
/// of one factor if the other is 0.
pub(crate) fn factor_bits(node: &Node, results: &Set, width: Width) -> Option<Set> {
    let Node::Binary {
        operator: BinaryOperator::Multiply,
        ..
    } = node
    else {
        return None;
    };
    if results.contains(0) {
        return None;
    }
    // The multiple of the highest power of two between `low` and `high` has a 1 where
    // `low - 1` and `high` differ first.
    let zeros = results.ranges().iter();
    let zeros = zeros.map(|range| 63 - ((range.low - 1) ^ range.high).leading_zeros());
    Some(Set::range(width, 0, (1 << zeros.max()?) - 1))
}

/// The value of the operand at `position` with which `node` is `result`, for a
/// position in which it [is invertible](is_invertible). `operand` gives the width and
/// value of the other operands; `None` if one of them is undefined. `top` is the
/// [`lost_bits`] of the operand, 0 if none are lost.
///
/// If some value of the operand gives `result`, this returns the one with `top`.
/// Otherwise it returns some value of the operand's width, so the caller has to check
/// the outcome. A product or a left shift gives `None` for a `top` of more bits than
/// are lost, which would give the operand that a smaller one does.
pub(crate) fn inverse(
    node: &Node,
    position: usize,
    result: u64,
    operand: impl Fn(Expr) -> (Width, Option<u64>),
    top: u64,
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
                Multiply | ShiftLeft => {
                    let (odd, shift) = odd_and_shift(node, position, &operand)?;
                    if top >> shift != 0 {
                        return None;
                    }
                    let found = (result >> shift).wrapping_mul(odd_inverse(odd));
                    match shift {
                        0 => found,
                        _ => {
                            let below = width.bits() - shift;
                            found & (u64::MAX >> (64 - below)) | top << below
                        }
                    }
                }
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

/// The number that the odd `factor` times is 1 modulo 2^64, and so modulo every
/// smaller power of two.
pub(super) fn odd_inverse(factor: u64) -> u64 {
    // An odd number is its own inverse modulo 8, and each step of Newton's method
    // doubles the number of correct low bits.
    (0..5).fold(factor, |guess, _| {
        guess.wrapping_mul(2u64.wrapping_sub(factor.wrapping_mul(guess)))
    })
}
