// SPDX-License-Identifier: MIT

//! Splitting a group whose plan misses too often into parts that miss less, all
//! solutions still equally likely (18.5.9).
//!
//! The split is a tree. A *leaf* is a [`Plan`] of a box: the group with the sets of
//! its variables narrowed further. An *or* node halves one variable's set, so its
//! children are boxes without a common solution that together have all of the node's.
//! An *and* node is a box that has fallen apart into groups without a common variable.
//!
//! Each node has a weight `W`, and a try of a node gives each of its solutions with
//! the probability exactly `1 / W`, and otherwise misses:
//!
//! - A leaf tries its plan, whose `U` is its `W`.
//! - An and node tries all its children, which are independent, so `W` is the product
//!   of theirs.
//! - An or node chooses a child with the probability `W_i / W` and tries it, so `W`
//!   is the sum of theirs.
//!
//! A miss anywhere misses the whole try, and the next one starts at the root again.
//! Trying a child again instead would make the solutions of the children that miss
//! more often more likely.
//!
//! `W` does not fit in an integer, so it is a mantissa and an exponent, rounded *up*.
//! Wherever a number `x` is rounded up to `y`, a try goes on only with the probability
//! `x / y`, which is exact. So rounding costs some misses and changes no probability.
//!
//! Where to split is found by tries with a stream of random numbers of its own. So a
//! split is a function of the narrowed group, the work it may use and nothing else.
//! Splitting can stop at any point, as every tree is a sampler with these properties.

use std::cmp::Reverse;

use smallvec::SmallVec;

use super::Plan;
use crate::budget::Budget;
use crate::model::{Expr, Model, Node};
use crate::narrow::{Group, Narrowed};
use crate::random::{Choose, SplitMix64, Uniform};
use crate::rules::Domain;
use crate::search::keep_of;
use crate::set::Set;

/// The work of tries of the unsplit plan without enough hits after which it is split.
const TRIGGER: u64 = 4_000;

/// Splitting stops once [`HITS`] of at most [`TRIALS`] tries in a row hit.
const HITS: u32 = 4;
const TRIALS: u32 = 16;

/// The most values of a variable that is split before any with more.
const FEW: u128 = 16;

/// The seed of the stream of the tries that splitting makes.
const SEED: u64 = 0x5917_7e11_b0c5_2d6f;

/// The groups of a box that are over some of `variables`, ascending, which were in
/// one group before the box was narrowed: what a leaf of the box draws.
pub(crate) type GroupsOfBox = fn(&Model, &Narrowed, &[Expr]) -> Vec<Group>;

/// [`GroupsOfBox`] for a draw of all the variables of a group in one step.
pub(crate) fn groups_of_box(model: &Model, next: &Narrowed, variables: &[Expr]) -> Vec<Group> {
    let mut groups = next.groups(model);
    keep_of(&mut groups, variables);
    groups
}

/// What splitting a group gives.
pub(crate) enum Outcome {
    /// The plan is as good as any split that was found.
    Keep,
    Split(Split),
    /// Proved: the group has no solution.
    NoSolution,
}

/// A number of at least 0, `mantissa * 2^exponent`. The mantissa has all of its bits
/// if the exponent is not 0, so that the order of the fields is that of the numbers.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, PartialOrd, Ord)]
pub(crate) struct Weight {
    exponent: u32,
    mantissa: u64,
}

impl Weight {
    pub(crate) const ONE: Weight = Weight {
        exponent: 0,
        mantissa: 1,
    };

    /// The product with `count`, which is above 0, rounded up.
    pub(crate) fn times(self, count: u128) -> Weight {
        // What rounding leaves out has no coin here, so this is for estimates only.
        let mut coins = Coins::new();
        let count = round(count, 0, 64, &mut coins);
        product([self, count].into_iter(), 64, &mut coins)
    }

    /// This weight, at most `largest`, in units of 2 to the exponent of `largest`,
    /// rounded up.
    pub(crate) fn units_at(self, largest: Weight) -> u128 {
        let shift = largest.exponent - self.exponent;
        let mantissa = u128::from(self.mantissa);
        if shift < 64 {
            mantissa.div_ceil(1 << shift)
        } else {
            u128::from(self.mantissa > 0)
        }
    }
}

/// To be passed with the probability `value / (ceiling * 2^shift)`, which is at most
/// 1: what makes up for rounding `value` up. From a shift of 128 on, `ceiling` is 1
/// and `value` below 2^64.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Coin {
    value: u128,
    ceiling: u64,
    shift: u32,
}

impl Coin {
    /// Draws whether the try goes on.
    fn pass(self, choose: &mut impl Choose) -> bool {
        let Coin {
            value,
            ceiling,
            mut shift,
        } = self;
        if shift < 128 {
            // Modulo 2^128, which is exact as the gap is below `2^shift`.
            let gap = (u128::from(ceiling) << shift).wrapping_sub(value);
            // Of the `ceiling * 2^shift` equally likely pairs, `gap` are refused.
            return gap == 0
                || choose.below(u128::from(ceiling)) != 0
                || choose.below_wide(1 << shift) >= gap;
        }
        // `value / 2^shift`: the bits above the low 64 all have to be 0.
        shift -= 64;
        while shift > 0 {
            let bits = shift.min(64);
            if choose.below(1 << bits) != 0 {
                return false;
            }
            shift -= bits;
        }
        u128::from(choose.below(1 << 64)) < value
    }
}

type Coins = SmallVec<[Coin; 1]>;

/// `value * 2^exponent` rounded up to a mantissa of `bits` bits, with the coin for the
/// rounding, if any.
fn round(value: u128, exponent: u32, bits: u32, coins: &mut Coins) -> Weight {
    let length = 128 - value.leading_zeros();
    if length <= bits {
        return Weight {
            exponent,
            mantissa: value as u64,
        };
    }
    let mut shift = length - bits;
    let mut mantissa = (value >> shift) + u128::from(value & ((1 << shift) - 1) != 0);
    if mantissa >> bits != 0 {
        mantissa >>= 1;
        shift += 1;
    }
    let mantissa = mantissa as u64;
    if value.trailing_zeros() < shift {
        coins.push(Coin {
            value,
            ceiling: mantissa,
            shift,
        });
    }
    Weight {
        exponent: exponent + shift,
        mantissa,
    }
}

/// The product of the weights and numbers, rounded up.
fn product(factors: impl Iterator<Item = Weight>, bits: u32, coins: &mut Coins) -> Weight {
    let one = Weight {
        exponent: 0,
        mantissa: 1,
    };
    factors.fold(one, |product, factor| {
        let value = u128::from(product.mantissa) * u128::from(factor.mantissa);
        if value == 0 {
            return Weight::default();
        }
        round(value, product.exponent + factor.exponent, bits, coins)
    })
}

/// A child of an or node with a weight above 0.
#[derive(Clone, Copy, Debug)]
struct Branch {
    node: usize,
    /// The sum of the units of this child and those before it, of which the child has
    /// its weight divided by the largest exponent among the children, rounded up.
    end: u128,
    coin: Coin,
}

#[derive(Clone, Debug)]
enum Kind {
    Leaf {
        plan: Box<Plan>,
        /// The box, while splitting.
        open: Option<Box<(Narrowed, Group)>>,
    },
    Or {
        children: SmallVec<[usize; 2]>,
        /// Those of `children` with a solution as far as is known.
        branches: SmallVec<[Branch; 2]>,
    },
    And {
        /// The number and value of each variable that the box decides.
        fixed: Vec<(usize, u64)>,
        children: Vec<usize>,
    },
}

#[derive(Clone, Debug)]
struct Part {
    kind: Kind,
    weight: Weight,
    /// What makes up for the rounding of the weight.
    coins: Coins,
}

/// The split of a group: a sampler of its solutions. The root is the first part, and
/// every part comes before its children.
#[derive(Clone, Debug)]
pub(crate) struct Split {
    parts: Vec<Part>,
}

/// Why a try missed.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Miss {
    /// The plan of this part did.
    Leaf(usize),
    Rounding,
}

fn number(model: &Model, variable: Expr) -> usize {
    let Node::Variable(number) = *model.node(variable) else {
        unreachable!("a group holds variables");
    };
    number
}

impl Split {
    /// Splits `group`, of which `plan` is the plan, if tries of the plan hit too
    /// rarely; `groups_of` gives the groups of its boxes. All that it does is spent
    /// from `work`.
    pub(crate) fn of(
        model: &Model,
        narrowed: &Narrowed,
        group: &Group,
        plan: &Plan,
        work: &mut Budget,
        groups_of: GroupsOfBox,
    ) -> Outcome {
        let mut buffer = vec![None; model.nodes().len()];
        let mut stream = SplitMix64(SEED);
        let mut choose = Uniform::new(&mut stream);
        let mut hits = 0;
        let mut spent = 0;
        while spent < TRIGGER {
            if work.is_spent() {
                return Outcome::Keep;
            }
            spent += plan.cost();
            work.spend(plan.cost());
            hits += u32::from(plan.attempt(model, &mut buffer, &mut choose));
            if hits == HITS {
                return Outcome::Keep;
            }
        }

        let mut splitter = Splitter::new(model, narrowed, group, plan.clone(), 64);
        splitter.groups_of = groups_of;
        let plain = splitter.split.parts[0].weight;
        // Every variable of the model has a number below the number of expressions.
        let mut solution = vec![0; model.nodes().len()];
        let (mut hits, mut trials) = (0, 0);
        while hits < HITS && !work.is_spent() {
            if splitter.split.parts[0].weight == Weight::default() {
                return Outcome::NoSolution;
            }
            if trials == TRIALS {
                (hits, trials) = (0, 0);
            }
            trials += 1;
            let split = &splitter.split;
            match split.attempt(model, &mut buffer, &mut choose, &mut solution, work) {
                Ok(()) => hits += 1,
                Err(Miss::Leaf(leaf)) => splitter.split_leaf(leaf, work),
                Err(Miss::Rounding) => {}
            }
        }
        let weight = splitter.split.parts[0].weight;
        if weight == Weight::default() {
            Outcome::NoSolution
        } else if weight < plain {
            Outcome::Split(splitter.finish())
        } else {
            Outcome::Keep
        }
    }

    /// One try. On success, `solution` has the value of each variable of the group at
    /// its number. The `model` is the one the split was made for. Spends what the try
    /// costs, which depends on the parts it goes through.
    pub(crate) fn attempt(
        &self,
        model: &Model,
        buffer: &mut [Option<u64>],
        choose: &mut impl Choose,
        solution: &mut [u64],
        work: &mut Budget,
    ) -> Result<(), Miss> {
        // The parts still to be tried.
        let mut pending: SmallVec<[usize; 16]> = SmallVec::from_slice(&[0]);
        while let Some(at) = pending.pop() {
            let part = &self.parts[at];
            work.spend(1);
            if !part.coins.iter().all(|coin| coin.pass(choose)) {
                return Err(Miss::Rounding);
            }
            match &part.kind {
                Kind::Leaf { plan, .. } => {
                    work.spend(plan.cost());
                    if !plan.attempt(model, buffer, choose) {
                        return Err(Miss::Leaf(at));
                    }
                    for (&variable, value) in plan.variables().iter().zip(plan.values(buffer)) {
                        solution[number(model, variable)] = value;
                    }
                }
                Kind::Or { branches, .. } => {
                    // Without a branch there is no solution.
                    let Some(last) = branches.last() else {
                        return Err(Miss::Rounding);
                    };
                    let unit = choose.below_wide(last.end);
                    let branch = branches[branches.partition_point(|branch| branch.end <= unit)];
                    if !branch.coin.pass(choose) {
                        return Err(Miss::Rounding);
                    }
                    pending.push(branch.node);
                }
                Kind::And { fixed, children } => {
                    for &(number, value) in fixed {
                        solution[number] = value;
                    }
                    pending.extend(children.iter().rev().copied());
                }
            }
        }
        Ok(())
    }

    /// The memory the split keeps, in units of about one step of a plan.
    pub(crate) fn size(&self) -> usize {
        let parts = self.parts.iter().map(|part| match &part.kind {
            Kind::Leaf { plan, .. } => 1 + plan.size(),
            Kind::Or { .. } => 1,
            Kind::And { fixed, .. } => 1 + fixed.len() / 8,
        });
        parts.sum()
    }
}

/// A split being made.
struct Splitter<'a> {
    model: &'a Model,
    split: Split,
    /// The parent of each part but the root.
    parents: Vec<usize>,
    /// The bits of the mantissas.
    bits: u32,
    groups_of: GroupsOfBox,
}

impl<'a> Splitter<'a> {
    /// A split of one leaf, the group.
    fn new(
        model: &'a Model,
        narrowed: &Narrowed,
        group: &Group,
        plan: Plan,
        bits: u32,
    ) -> Splitter<'a> {
        let mut splitter = Splitter {
            model,
            split: Split { parts: Vec::new() },
            parents: Vec::new(),
            bits,
            groups_of: groups_of_box,
        };
        let open = Some(Box::new((narrowed.clone(), group.clone())));
        let plan = Box::new(plan);
        splitter.add(0, Kind::Leaf { plan, open });
        splitter.weigh(0);
        splitter
    }

    fn add(&mut self, parent: usize, kind: Kind) -> usize {
        let at = self.split.parts.len();
        self.split.parts.push(Part {
            kind,
            weight: Weight::default(),
            coins: Coins::new(),
        });
        self.parents.push(parent);
        at
    }

    /// Computes the weight of a part from its plan or its children.
    fn weigh(&mut self, at: usize) {
        let bits = self.bits;
        let mut coins = Coins::new();
        let parts = &self.split.parts;
        let mut new_branches = SmallVec::new();
        let weight = match &parts[at].kind {
            Kind::Leaf { plan, .. } => {
                let factors: SmallVec<[Weight; 8]> = plan
                    .factors()
                    .map(|factor| round(factor, 0, bits, &mut coins))
                    .collect();
                product(factors.into_iter(), bits, &mut coins)
            }
            Kind::And { children, .. } => {
                let weights = children.iter().map(|&child| parts[child].weight);
                product(weights, bits, &mut coins)
            }
            Kind::Or { children, .. } => {
                let live = |&child: &usize| parts[child].weight != Weight::default();
                let live = children.iter().copied().filter(live);
                let exponents = live.clone().map(|child| parts[child].weight.exponent);
                let top = exponents.max().unwrap_or(0);
                let mut end = 0;
                for node in live {
                    let Weight { exponent, mantissa } = parts[node].weight;
                    let shift = top - exponent;
                    let units = if shift < 64 {
                        (mantissa >> shift) + u64::from(mantissa & ((1 << shift) - 1) != 0)
                    } else {
                        1
                    };
                    end += u128::from(units);
                    let value = u128::from(mantissa);
                    let coin = Coin {
                        value,
                        ceiling: units,
                        shift,
                    };
                    new_branches.push(Branch { node, end, coin });
                }
                if end == 0 {
                    Weight::default()
                } else {
                    round(end, top, bits, &mut coins)
                }
            }
        };
        let part = &mut self.split.parts[at];
        if let Kind::Or { branches, .. } = &mut part.kind {
            *branches = new_branches;
        }
        part.weight = weight;
        part.coins = coins;
    }

    /// Halves the set of one variable of a leaf, which makes it an or node.
    fn split_leaf(&mut self, at: usize, work: &mut Budget) {
        let model = self.model;
        let Kind::Leaf { plan, open } = &self.split.parts[at].kind else {
            unreachable!("only a leaf misses by its plan");
        };
        let (narrowed, group) = &**open.as_ref().expect("open while splitting");
        // A variable with few values first: it is often a flag or an index that says
        // which constraints hold, and halving it decides them, where halving a wide
        // variable leaves them all open. Otherwise the widest. Both among those that
        // are not computed, as `U` has no factor for a computed one and halving it can
        // double `U`; if every one is computed, among all.
        let computed: SmallVec<[Expr; 8]> = plan.computed_variables().collect();
        let preference = |variable: Expr| {
            let count = narrowed.domain(variable).values.count();
            let chosen = !computed.contains(&variable);
            (chosen, count <= FEW, count, Reverse(variable.index()))
        };
        let variable = group
            .variables
            .iter()
            .copied()
            .max_by_key(|&v| preference(v));
        let variable = variable.expect("a group has variables");
        let set = &narrowed.domain(variable).values;
        let (low, high) = (set.min().expect("a value"), set.max().expect("a value"));
        // The highest bit in which the least and the greatest value differ: the
        // values without it and those with it are two halves, neither empty.
        let bit = 63 - (low ^ high).leading_zeros();
        let below = low | ((1 << bit) - 1);
        let width = model.width(variable);
        let halves = [(low, below), (below + 1, high)]
            .map(|(from, to)| Domain::defined(set.intersect(&Set::range(width, from, to))));
        let boxes = halves.map(|half| {
            // Copying the box and finding its groups take time in proportion to it,
            // whatever the rules that run.
            work.spend(narrowed.len() as u64);
            let mut next = narrowed.clone();
            next.require(model, variable, &half, work)?;
            Some(next)
        });
        let variables = group.variables.clone();
        let mut children = SmallVec::new();
        for next in boxes.into_iter().flatten() {
            children.extend(self.part_of_box(at, &next, &variables, work));
        }
        self.split.parts[at].kind = Kind::Or {
            children,
            branches: SmallVec::new(),
        };
        // Weights change from here up to where one is as before.
        let mut at = at;
        loop {
            let old = self.split.parts[at].weight;
            self.weigh(at);
            if at == 0 || self.split.parts[at].weight == old {
                break;
            }
            at = self.parents[at];
        }
    }

    /// Adds the part for the box `next` over `variables`, a child of `parent`, or
    /// `None` if the box has no solution.
    fn part_of_box(
        &mut self,
        parent: usize,
        next: &Narrowed,
        variables: &[Expr],
        work: &mut Budget,
    ) -> Option<usize> {
        let model = self.model;
        let groups = (self.groups_of)(model, next, variables);
        let fixed: Vec<(usize, u64)> = variables
            .iter()
            .filter_map(|&v| Some((number(model, v), next.decided(v)??)))
            .collect();
        let mut plans = Vec::with_capacity(groups.len());
        for group in groups {
            let plan = Plan::new(model, next, &group)?;
            work.spend(1 + plan.build_cost() + plan.size() as u64);
            let open = Some(Box::new((next.clone(), group)));
            let plan = Box::new(plan);
            plans.push(Kind::Leaf { plan, open });
        }
        // A box that is one group is its leaf.
        if fixed.is_empty() && plans.len() == 1 {
            let at = self.add(parent, plans.pop().expect("one plan"));
            self.weigh(at);
            return Some(at);
        }
        let at = self.add(
            parent,
            Kind::And {
                fixed,
                children: Vec::new(),
            },
        );
        let leaves: Vec<usize> = plans.into_iter().map(|leaf| self.add(at, leaf)).collect();
        for &leaf in &leaves {
            self.weigh(leaf);
        }
        let Kind::And { children, .. } = &mut self.split.parts[at].kind else {
            unreachable!("just made");
        };
        *children = leaves;
        self.weigh(at);
        Some(at)
    }

    /// The split without what only splitting needs and without the parts that no try
    /// reaches.
    fn finish(self) -> Split {
        let mut parts = self.split.parts;
        let mut reached = vec![false; parts.len()];
        reached[0] = true;
        // The place of each part that stays. Parents come before their children.
        let mut places = vec![0; parts.len()];
        let mut kept = 0;
        for (at, part) in parts.iter().enumerate() {
            if !reached[at] {
                continue;
            }
            places[at] = kept;
            kept += 1;
            match &part.kind {
                Kind::Leaf { .. } => {}
                Kind::Or { branches, .. } => {
                    branches.iter().for_each(|b| reached[b.node] = true);
                }
                Kind::And { children, .. } => {
                    children.iter().for_each(|&child| reached[child] = true);
                }
            }
        }
        let mut reached = reached.into_iter();
        parts.retain_mut(|part| {
            if !reached.next().expect("one per part") {
                return false;
            }
            match &mut part.kind {
                Kind::Leaf { open, .. } => *open = None,
                Kind::Or { children, branches } => {
                    children.clear();
                    branches.iter_mut().for_each(|b| b.node = places[b.node]);
                }
                Kind::And { children, .. } => {
                    children
                        .iter_mut()
                        .for_each(|child| *child = places[*child]);
                }
            }
            true
        });
        parts.shrink_to_fit();
        Split { parts }
    }
}

#[cfg(test)]
mod tests;
