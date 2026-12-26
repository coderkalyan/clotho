// SPDX-License-Identifier: MIT

//! Short names for writing constraints in a [`ModelBuilder`].
//!
//! Widths follow 11.6 and 11.8: an operand is extended to the width of its context
//! by the caller, with [`M::zx`], before the operator.

use std::collections::HashMap;
use std::ops::RangeInclusive;

use crv::{BlockId, Expr, Model, ModelBuilder, Variable, Width};

pub(crate) type Ranges = Vec<RangeInclusive<u64>>;

/// A finished model and what a call needs of it.
pub(crate) struct Built {
    pub(crate) model: Model,
    pub(crate) variables: usize,
    pub(crate) knowns: Vec<usize>,
    pub(crate) declared: Vec<(usize, Ranges)>,
}

/// A model in the making. All constraints are in one block.
pub(crate) struct M {
    pub(crate) b: ModelBuilder,
    block: BlockId,
    /// The conditions of the `if`s around the constraint being added.
    guards: Vec<Expr>,
    variables: HashMap<Expr, Variable>,
    knowns: Vec<usize>,
    declared: Vec<(usize, Ranges)>,
}

pub(crate) fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64")
}

/// Defines methods of [`M`] that are methods of [`ModelBuilder`] with two operands.
macro_rules! binary {
    ($($name:ident = $method:ident,)*) => {
        impl M {
            $(pub(crate) fn $name(&mut self, left: Expr, right: Expr) -> Expr {
                self.b.$method(left, right)
            })*
        }
    };
}

binary! {
    add = add,
    sub = subtract,
    mul = multiply,
    srem = remainder_signed,
    urem = remainder_unsigned,
    sdiv = divide_signed,
    band = and,
    xor = xor,
    shl = shift_left,
    shr = shift_right,
    concat = concat,
    eq = equal,
    ne = not_equal,
    lt = less,
    le = less_equal,
    slt = less_signed,
    sle = less_equal_signed,
    and = logical_and,
    or = logical_or,
}

impl M {
    pub(crate) fn new() -> M {
        let mut b = ModelBuilder::new();
        let block = b.block();
        M {
            b,
            block,
            guards: Vec::new(),
            variables: HashMap::new(),
            knowns: Vec::new(),
            declared: Vec::new(),
        }
    }

    pub(crate) fn finish(self) -> Built {
        Built {
            variables: self.variables.len(),
            model: self.b.finish().expect("a well-formed model"),
            knowns: self.knowns,
            declared: self.declared,
        }
    }

    fn keep(&mut self, variable: Variable) -> Expr {
        self.variables.insert(variable.expr(), variable);
        variable.expr()
    }

    /// A `rand` variable.
    pub(crate) fn var(&mut self, bits: u32) -> Expr {
        let variable = self.b.variable(width(bits));
        self.keep(variable)
    }

    /// `count` `rand` variables, the elements of an array.
    pub(crate) fn vars(&mut self, count: usize, bits: u32) -> Vec<Expr> {
        (0..count).map(|_| self.var(bits)).collect()
    }

    /// A `rand` variable of an enum with these values.
    pub(crate) fn var_in(&mut self, bits: u32, ranges: &[RangeInclusive<u64>]) -> Expr {
        let variable = self.b.variable_in(width(bits), ranges);
        self.declared.push((variable.index(), ranges.to_vec()));
        self.keep(variable)
    }

    /// An outside value, given in each call.
    pub(crate) fn known(&mut self, bits: u32) -> Expr {
        let variable = self.b.variable(width(bits));
        self.knowns.push(variable.index());
        self.keep(variable)
    }

    pub(crate) fn c(&mut self, bits: u32, value: u64) -> Expr {
        self.b.constant(width(bits), value)
    }

    /// An `int` literal, or one of 32 bits.
    pub(crate) fn int(&mut self, value: u64) -> Expr {
        self.c(32, value)
    }

    pub(crate) fn zx(&mut self, value: Expr, bits: u32) -> Expr {
        self.b.zero_extend(value, width(bits))
    }

    /// The part-select `value[high:low]`.
    pub(crate) fn bits(&mut self, value: Expr, high: u32, low: u32) -> Expr {
        let amount = self.int(u64::from(low));
        let shifted = self.shr(value, amount);
        self.b.truncate(shifted, width(high - low + 1))
    }

    pub(crate) fn not(&mut self, value: Expr) -> Expr {
        self.b.not(value)
    }

    pub(crate) fn gt(&mut self, left: Expr, right: Expr) -> Expr {
        self.lt(right, left)
    }

    pub(crate) fn ge(&mut self, left: Expr, right: Expr) -> Expr {
        self.le(right, left)
    }

    pub(crate) fn sgt(&mut self, left: Expr, right: Expr) -> Expr {
        self.slt(right, left)
    }

    pub(crate) fn any(&mut self, operands: &[Expr]) -> Expr {
        let mut operands = operands.iter();
        let first = *operands.next().expect("an operand");
        operands.fold(first, |all, &each| self.or(all, each))
    }

    pub(crate) fn all(&mut self, operands: &[Expr]) -> Expr {
        let mut operands = operands.iter();
        let first = *operands.next().expect("an operand");
        operands.fold(first, |all, &each| self.and(all, each))
    }

    pub(crate) fn inside(&mut self, value: Expr, ranges: &[RangeInclusive<u64>]) -> Expr {
        self.b.inside(value, ranges)
    }

    /// `value inside {a, b, ...}` where the items are not constants.
    pub(crate) fn among(&mut self, value: Expr, items: &[Expr]) -> Expr {
        let equal: Vec<Expr> = items.iter().map(|&item| self.eq(value, item)).collect();
        self.any(&equal)
    }

    /// `value inside {[low:high]}` where the bounds are not constants, unsigned.
    pub(crate) fn within(&mut self, value: Expr, low: Expr, high: Expr) -> Expr {
        let above = self.le(low, value);
        let below = self.le(value, high);
        self.and(above, below)
    }

    /// [`within`](Self::within), signed.
    pub(crate) fn within_signed(&mut self, value: Expr, low: Expr, high: Expr) -> Expr {
        let above = self.sle(low, value);
        let below = self.sle(value, high);
        self.and(above, below)
    }

    /// Adds the constraint `expr`, under the `if`s around it.
    pub(crate) fn req(&mut self, mut expr: Expr) {
        for &guard in self.guards.iter().rev() {
            expr = self.b.implies(guard, expr);
        }
        self.b.constraint(self.block, expr);
    }

    /// `condition -> { body }`, or `if (condition) { body }`.
    pub(crate) fn when(&mut self, condition: Expr, body: impl FnOnce(&mut M)) {
        self.guards.push(condition);
        body(self);
        self.guards.pop();
    }

    /// `if (condition) { then } else { otherwise }`.
    pub(crate) fn when_else(
        &mut self,
        condition: Expr,
        then: impl FnOnce(&mut M),
        otherwise: impl FnOnce(&mut M),
    ) {
        self.when(condition, then);
        let not = self.not(condition);
        self.when(not, otherwise);
    }

    /// `solve before... before after...`.
    pub(crate) fn before(&mut self, before: &[Expr], after: &[Expr]) {
        let variables = |list: &[Expr]| list.iter().map(|e| self.variables[e]).collect::<Vec<_>>();
        let (before, after) = (variables(before), variables(after));
        self.b.solve_before(self.block, &before, &after);
    }
}
