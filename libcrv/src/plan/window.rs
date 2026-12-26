// SPDX-License-Identifier: MIT

//! Windows: a variable `b` that every solution has between two bounds which are the
//! same terms plus constants, as in `a <= b && b <= a + 63`. A try takes `b` as one of
//! the `n` values from the lower bound on, so it rarely misses, however wide `b` is.
//! The comparisons stay checks, which a value outside the window fails.
//!
//! Why there are at most `n` values of `b` for any value of the terms: with both
//! bounds of one width `w`, the lower one is `A = T + c1` and the upper one is
//! `B = A + D` with `D = c2 - c1`, both modulo `2^w`. Where `A + D` stays below `2^w`,
//! the window has `D + 1` values, less one for each strict bound, and where it does
//! not, `B < A` and the window is empty. A signed comparison adds `2^(w-1)` to both,
//! which changes neither case. Bounds of two widths are taken only if neither sum can
//! reach the end of its width, so that they are the integers `T + c1` and `T + c2`.

use smallvec::SmallVec;

use crate::model::{BinaryOperator, Expr, Model, Node, UnaryOperator};
use crate::narrow::Narrowed;
use crate::random::Choose;
use crate::rules::Domain;

/// The window that a try takes a variable from.
#[derive(Clone, Debug)]
pub(super) struct Window {
    /// The lower bound.
    pub(super) low: Expr,
    strict: bool,
    /// The sign bit of a signed comparison, which turns its values into ones in the
    /// order of unsigned ones.
    flip: u64,
    /// The largest value of the variable and of the comparisons, if the variable is
    /// compared sign-extended.
    signed_from: Option<(u64, u64)>,
    /// The most values that the window has.
    pub(super) count: u128,
}

impl Window {
    /// The value of the variable, or `None` if the try misses.
    pub(super) fn draw(&self, buffer: &[Option<u64>], choose: &mut impl Choose) -> Option<u64> {
        // An undefined bound fails its comparison in any case.
        let key = buffer[self.low.index()]? ^ self.flip;
        let index = choose.below(self.count);
        // Past the largest number there is no value.
        let found = key
            .checked_add(u64::from(self.strict))?
            .checked_add(index)?;
        let value = found ^ self.flip;
        let Some((own, compared)) = self.signed_from else {
            return Some(value);
        };
        let low_bits = value & own;
        let negative = low_bits & (own ^ (own >> 1)) != 0;
        let extended = if negative {
            low_bits | (compared & !own)
        } else {
            low_bits
        };
        (extended == value).then_some(low_bits)
    }
}

/// A bound as its terms, without the zero extensions, and the constant added to them.
struct Linear {
    terms: SmallVec<[Expr; 2]>,
    constant: u64,
}

/// `None` for a bound that has one value, which narrowing has used already.
fn linear(model: &Model, narrowed: &Narrowed, bound: Expr, signed: bool) -> Option<Linear> {
    if narrowed.decided_if_known(bound).is_some() {
        return None;
    }
    let mut found = Linear {
        terms: SmallVec::new(),
        constant: 0,
    };
    found.add(model, narrowed, bound);
    // A term is the value below a zero extension. Only here at the end, as a sum
    // below one wraps in its own width and so is a term by itself.
    if !signed {
        for term in &mut found.terms {
            if let Node::Unary {
                operator: UnaryOperator::ZeroExtend,
                operand,
            } = *model.node(*term)
            {
                *term = operand;
            }
        }
    }
    found.terms.sort_unstable_by_key(|term| term.index());
    Some(found)
}

impl Linear {
    /// Adds `expr`, through the sums and the subtractions of constants that have its
    /// width. The constant is modulo that width.
    fn add(&mut self, model: &Model, narrowed: &Narrowed, expr: Expr) {
        let max = model.width(expr).max_value();
        if let Some(Some(value)) = narrowed.decided_if_known(expr) {
            self.constant = self.constant.wrapping_add(value) & max;
            return;
        }
        match model.node(expr) {
            Node::Sum(operands) => {
                for &operand in operands {
                    self.add(model, narrowed, operand);
                }
            }
            &Node::Binary {
                operator: BinaryOperator::Subtract,
                left,
                right,
            } if let Some(Some(value)) = narrowed.decided_if_known(right) => {
                self.add(model, narrowed, left);
                self.constant = self.constant.wrapping_sub(value) & max;
            }
            _ => self.terms.push(expr),
        }
    }
}

/// A comparison that every solution satisfies, seen from a variable on one side.
struct Bound {
    variable: Expr,
    /// The other side.
    bound: Expr,
    upper: bool,
    strict: bool,
    signed: bool,
    /// Whether the variable is compared sign-extended.
    extended: bool,
}

/// The bounds that the decided comparisons among `evaluated` put on variables.
fn bounds(model: &Model, narrowed: &Narrowed, evaluated: &[Expr]) -> Vec<Bound> {
    let mut found = Vec::new();
    for &expr in evaluated {
        let Node::Binary {
            operator: operator @ (BinaryOperator::Less | BinaryOperator::LessSigned),
            left,
            right,
        } = *model.node(expr)
        else {
            continue;
        };
        let Some(Some(value)) = narrowed.decided_if_known(expr) else {
            continue;
        };
        // `left < right`, or else `right <= left`.
        let (small, large, strict) = match value {
            1 => (left, right, true),
            _ => (right, left, false),
        };
        let signed = operator == BinaryOperator::LessSigned;
        for (side, other, upper) in [(small, large, true), (large, small, false)] {
            let (variable, extended) = match *model.node(side) {
                Node::Unary {
                    operator: UnaryOperator::ZeroExtend,
                    operand,
                } if !signed => (operand, false),
                Node::Unary {
                    operator: UnaryOperator::SignExtend,
                    operand,
                } if signed => (operand, true),
                _ => (side, false),
            };
            // A side with one value, or a state variable that narrowing does not
            // have, is nothing that a try draws.
            let open = |domain: &Domain| domain.as_only().is_none();
            if matches!(model.node(variable), Node::Variable(_))
                && narrowed.domain_if_known(variable).is_some_and(open)
            {
                found.push(Bound {
                    variable,
                    bound: other,
                    upper,
                    strict,
                    signed,
                    extended,
                });
            }
        }
    }
    found
}

/// The most values of the window from `low` to `high`, if there is a bound on that.
fn count(model: &Model, narrowed: &Narrowed, low: &Bound, high: &Bound) -> Option<u128> {
    let below = linear(model, narrowed, low.bound, low.signed)?;
    let above = linear(model, narrowed, high.bound, high.signed)?;
    if below.terms != above.terms {
        return None;
    }
    let (low_width, high_width) = (model.width(low.bound), model.width(high.bound));
    let apart = if low_width == high_width {
        above.constant.wrapping_sub(below.constant) & low_width.max_value()
    } else {
        if low.signed {
            return None;
        }
        // Where narrowing stopped early, a term can have no domain, and then may
        // be anything.
        let largest = (below.terms.iter()).try_fold(0u128, |sum, &term| {
            let max = match narrowed.domain_if_known(term) {
                Some(domain) => domain.values.max()?,
                None => model.width(term).max_value(),
            };
            Some(sum + u128::from(max))
        })?;
        let fits = |constant: u64, max: u64| largest + u128::from(constant) <= u128::from(max);
        if !fits(below.constant, low_width.max_value())
            || !fits(above.constant, high_width.max_value())
        {
            return None;
        }
        above.constant.checked_sub(below.constant)?
    };
    let strict = u128::from(low.strict) + u128::from(high.strict);
    let count = (u128::from(apart) + 1).checked_sub(strict)?;
    (count > 0).then_some(count)
}

/// The narrowest window of each variable that has one, in the order of the variables.
pub(super) fn find(model: &Model, narrowed: &Narrowed, evaluated: &[Expr]) -> Vec<(Expr, Window)> {
    let mut bounds = bounds(model, narrowed, evaluated);
    // Stable, so the choice among equally narrow windows is that of the comparisons.
    bounds.sort_by_key(|bound| bound.variable.index());
    let mut found = Vec::new();
    for own in bounds.chunk_by(|a, b| a.variable == b.variable) {
        let variable = own[0].variable;
        let lows = own.iter().filter(|bound| !bound.upper);
        let pairs = lows.flat_map(|low| {
            let highs = own.iter().filter(move |high| {
                high.upper && high.signed == low.signed && high.extended == low.extended
            });
            highs.filter_map(move |high| Some((count(model, narrowed, low, high)?, low, high)))
        });
        let Some((count, low, _)) = pairs.min_by_key(|&(count, ..)| count) else {
            continue;
        };
        let compared = model.width(low.bound);
        let flip = match low.signed {
            true => 1 << (compared.bits() - 1),
            false => 0,
        };
        let signed_from =
            (low.extended).then(|| (model.width(variable).max_value(), compared.max_value()));
        found.push((
            variable,
            Window {
                low: low.bound,
                strict: low.strict,
                flip,
                signed_from,
                count,
            },
        ));
    }
    found
}
