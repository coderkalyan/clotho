// SPDX-License-Identifier: MIT

//! Distributions (18.5.3): what a model keeps of them, and the constraint that says
//! which values one allows.

use super::{BlockId, ConstraintId, Expr, ModelBuilder, Node, Soft};
use crate::set::bit_ranges;
use crate::width::Width;

/// One item of a distribution (18.5.3).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct DistItem {
    /// The values of the item.
    pub range: DistRange,
    /// The weight, an expression of any width whose value is read as unsigned. It
    /// must not depend on random variables in a call.
    pub weight: Expr,
    /// What the weight is given to.
    pub per: Per,
}

/// The values of a [`DistItem`].
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DistRange {
    /// From `low` to `high`, of the width of the expression; nothing if `low` is
    /// above `high`. A single value has `low` equal to `high`. The bounds must not
    /// depend on random variables in a call.
    Values {
        /// The least value.
        low: Expr,
        /// The greatest value.
        high: Expr,
    },
    /// Every value that no other item lists, as `default :/ w` has it.
    Default,
}

/// Whether the weight of a [`DistItem`] is that of each value or of the whole range.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Per {
    /// `:=`: the range weighs the weight times its number of values.
    Value,
    /// `:/`: the range weighs the weight.
    Range,
}

/// A distribution of a model, beside the constraint that says its expression has one
/// of its values.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Distribution {
    pub(crate) constraint: ConstraintId,
    pub(crate) guard: Option<Expr>,
    pub(crate) expr: Expr,
    pub(crate) signed: bool,
    pub(crate) items: Box<[Weighted]>,
}

impl Distribution {
    /// The condition, the expression and every weight and bound. If one of them is
    /// undefined, so is the distribution (18.5.3, 18.5.12).
    pub(crate) fn parts(&self) -> impl Iterator<Item = Expr> {
        let items = self.items.iter().flat_map(Weighted::parts);
        self.guard.into_iter().chain([self.expr]).chain(items)
    }
}

/// A [`DistItem`] as a model keeps it; no bounds are the default.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Weighted {
    pub(crate) bounds: Option<(Expr, Expr)>,
    pub(crate) weight: Expr,
    pub(crate) per_value: bool,
}

impl Weighted {
    /// The weight and the bounds.
    pub(crate) fn parts(&self) -> impl Iterator<Item = Expr> {
        let (low, high) = self.bounds.unzip();
        [Some(self.weight), low, high].into_iter().flatten()
    }
}

impl ModelBuilder {
    /// A [`dist`](Self::dist) whose values are a [`soft`](Self::soft) constraint.
    /// Its weights apply if it is kept.
    ///
    /// Panics where [`dist`](Self::dist) does.
    #[track_caller]
    pub fn soft_dist(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        let constraint = self.dist(block, guard, expr, items);
        self.model.softs.push(Soft {
            constraint,
            mentions: expr,
        });
        constraint
    }

    /// [`soft_dist`](Self::soft_dist) with the expression and the bounds read as two's
    /// complement numbers.
    ///
    /// Panics where [`dist`](Self::dist) does.
    #[track_caller]
    pub fn soft_dist_signed(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        let constraint = self.dist_signed(block, guard, expr, items);
        self.model.softs.push(Soft {
            constraint,
            mentions: expr,
        });
        constraint
    }

    /// Requires, while `block` is enabled and `guard`, if there is one, is 1, that
    /// `expr` has a value of one of the `items` with a weight above 0, and weighs
    /// these values as `expr dist { items }` does (18.5.3). There is at least one
    /// item, and at most one default, which weighs its whole range.
    ///
    /// Panics if the builder does not have the block, the guard is not a Boolean,
    /// there is no item, the defaults are not as said or a bound does not have the
    /// width of `expr`.
    #[track_caller]
    pub fn dist(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        self.distribution(block, guard, expr, false, items)
    }

    /// [`dist`](Self::dist) with the expression and the bounds read as two's
    /// complement numbers.
    ///
    /// Panics where [`dist`](Self::dist) does.
    #[track_caller]
    pub fn dist_signed(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        self.distribution(block, guard, expr, true, items)
    }

    #[track_caller]
    fn distribution(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        signed: bool,
        items: &[DistItem],
    ) -> ConstraintId {
        let items: Box<[Weighted]> = items
            .iter()
            .map(|item| Weighted {
                bounds: match item.range {
                    DistRange::Values { low, high } => Some((low, high)),
                    DistRange::Default => None,
                },
                weight: item.weight,
                per_value: item.per == Per::Value,
            })
            .collect();
        let member = self.member(guard, expr, signed, &items);
        let constraint = self.constraint(block, member);
        self.model.dists.push(Distribution {
            constraint,
            guard,
            expr,
            signed,
            items,
        });
        constraint
    }

    /// The Boolean that says that `expr` may have its value under a distribution:
    /// it is in an item with a weight above 0, or the guard is 0. Without such an
    /// item it is 0.
    #[track_caller]
    fn member(
        &mut self,
        guard: Option<Expr>,
        expr: Expr,
        signed: bool,
        items: &[Weighted],
    ) -> Expr {
        let width = self.width(expr);
        let defaults: Vec<&Weighted> = items.iter().filter(|i| i.bounds.is_none()).collect();
        assert!(
            !items.is_empty(),
            "`dist`, operand 0: the list of values is empty"
        );
        assert!(
            defaults.len() <= 1 && !defaults.iter().any(|item| item.per_value),
            "`dist`, operand 0: there can be one default, which weighs its whole range"
        );
        for (position, item) in items.iter().enumerate() {
            if let Some((low, high)) = item.bounds {
                self.require("dist", position, low, width);
                self.require("dist", position, high, width);
            }
        }
        // Constant ranges are kept as one list, which is drawn from exactly.
        let mut weighted = Vec::new();
        let mut listed = Vec::new();
        // The values of all items, if all bounds are constants, and whether a weight
        // is not one.
        let mut possible = Some(Vec::new());
        let mut random_weight = false;
        let (mut any, mut in_list) = (None, None);
        for item in items {
            let Some((low, high)) = item.bounds else {
                continue;
            };
            let constant = |m: &Self, e: Expr| match *m.model.node(e) {
                Node::Constant(value) => Some(value),
                _ => None,
            };
            let bounds = constant(self, low).zip(constant(self, high));
            match (&mut possible, bounds) {
                (Some(ranges), Some((low, high))) => {
                    let found = bit_ranges(width, signed, low, high);
                    ranges.extend(found.into_iter().map(|range| range.low..=range.high));
                }
                _ => possible = None,
            }
            random_weight |= constant(self, item.weight).is_none();
            if let (Some((low, high)), Some(weight)) = (bounds, constant(self, item.weight)) {
                for range in bit_ranges(width, signed, low, high) {
                    let range = range.low..=range.high;
                    listed.push(range.clone());
                    if weight > 0 {
                        weighted.push(range);
                    }
                }
                continue;
            }
            let (below, above) = if signed {
                (
                    self.less_equal_signed(low, expr),
                    self.less_equal_signed(expr, high),
                )
            } else {
                (self.less_equal(low, expr), self.less_equal(expr, high))
            };
            let within = self.logical_and(below, above);
            in_list = Some(self.either(in_list, within));
            let nonzero = self.nonzero(item.weight);
            let part = self.logical_and(within, nonzero);
            any = Some(self.either(any, part));
        }
        if !weighted.is_empty() {
            let part = self.inside(expr, &weighted);
            any = Some(self.either(any, part));
        }
        if let Some(default) = defaults.first() {
            if !listed.is_empty() {
                let part = self.inside(expr, &listed);
                in_list = Some(self.either(in_list, part));
            }
            let mut part = self.nonzero(default.weight);
            if let Some(in_list) = in_list {
                let outside = self.logical_not(in_list);
                part = self.logical_and(outside, part);
            }
            any = Some(self.either(any, part));
        }
        let mut member = any.unwrap_or_else(|| self.constant(Width::BOOLEAN, 0));
        // What the items list, whatever their weights turn out to be: the values
        // can be drawn from it, where the disjunction above can only be checked.
        if let Some(ranges) = possible.filter(|_| random_weight && defaults.is_empty()) {
            let listed = self.inside(expr, &ranges);
            member = self.logical_and(listed, member);
        }
        // An undefined operand makes the distribution undefined, whichever item
        // holds the value, so it is not 1 then (18.5.12).
        let parts = items.iter().flat_map(Weighted::parts);
        for part in std::iter::once(expr).chain(parts) {
            member = self.and_defined(member, part);
        }
        match guard {
            Some(guard) => {
                let implied = self.implies(guard, member);
                self.and_defined(implied, guard)
            }
            None => member,
        }
    }

    /// `boolean`, and that `part` is defined if the values of variables can make it
    /// undefined. An error of a state value is found by settling instead.
    fn and_defined(&mut self, boolean: Expr, part: Expr) -> Expr {
        if !self.model.can_be_undefined(part) {
            return boolean;
        }
        let defined = self.equal(part, part);
        self.logical_and(boolean, defined)
    }

    fn either(&mut self, so_far: Option<Expr>, part: Expr) -> Expr {
        match so_far {
            Some(other) => self.logical_or(other, part),
            None => part,
        }
    }

    fn nonzero(&mut self, value: Expr) -> Expr {
        let zero = self.constant(self.width(value), 0);
        self.not_equal(value, zero)
    }

    /// Adds `dist`, whose constraint the builder already has, if it is what
    /// [`dist`](Self::dist) would make.
    pub(crate) fn add_distribution(&mut self, dist: Distribution) -> bool {
        let last = self.model.dists.last().map(|d| d.constraint.0);
        let id = dist.constraint.0;
        if id >= self.model.constraints.len() || last.is_some_and(|last| last >= id) {
            return false;
        }
        let nodes = self.model.nodes.len();
        let member = self.member(dist.guard, dist.expr, dist.signed, &dist.items);
        let same = self.model.nodes.len() == nodes && self.model.constraints[id].0 == member;
        if same {
            self.model.dists.push(dist);
        }
        same
    }
}
