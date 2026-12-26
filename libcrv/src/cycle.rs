// SPDX-License-Identifier: MIT

//! Values for `randc` variables (18.4.2), which are solved before the others and under
//! only the constraints that read no `rand` variable.
//!
//! The values of a `randc` variable are few, so a call enumerates every combination of
//! the variables that constraints link. Of the combinations that satisfy them, those
//! are eligible whose set of variables with a value not yet used in their cycle is not
//! contained in the set of another one, and one of them is chosen uniformly: no cycle
//! starts over while a solution does without that.

use crate::evaluate::evaluate;
use crate::model::{ConstraintId, Expr, Model, Node};
use crate::narrow::DisjointSets;
use crate::random::Choose;
use crate::request::{Request, Value};
use crate::settle::{Unsettled, Within, settle_within};

/// The most combinations of values of linked `randc` variables that a call enumerates.
/// Beyond it, a call ends without an answer.
pub(crate) const LINK_LIMIT: u64 = 1 << 16;

/// The most bits of a `randc` variable, as many as [`Cycle::used`] has one bit per
/// value of.
const MAX_BITS: u32 = 8;

/// A `randc` variable of a call, with what it keeps from one call to the next. A
/// variable starts with `used` and `permitted` all 0.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Cycle {
    /// The number of the part in the call, from 0.
    pub part: usize,
    /// The number of the variable in that part.
    pub variable: usize,
    /// The values taken in the current cycle, a bit for each.
    pub used: [u64; 4],
    /// A hash of the combinations that the constraints permitted in the last call. The
    /// cycle starts over when they differ (18.4.2).
    pub permitted: u64,
}

impl Cycle {
    fn is_used(&self, value: u64) -> bool {
        self.used[(value / 64) as usize] >> (value % 64) & 1 == 1
    }
}

/// Why a call has no values.
pub(crate) enum Failure {
    /// The constraint cannot be evaluated (18.3, 18.5.12).
    Invalid(ConstraintId),
    /// More than [`LINK_LIMIT`] combinations.
    TooMany,
}

/// No slot, for an expression that reads no variable.
const NONE: usize = usize::MAX;
/// The slot of an expression that reads a random variable that is not cycled.
const UNLISTED: usize = usize::MAX - 1;

/// The allocations of a call, kept for the next one.
#[derive(Clone, Debug, Default)]
pub(crate) struct Scratch {
    /// The enabled constraints and the declarations of the cycled variables.
    constraints: Vec<(ConstraintId, Expr)>,
    declared: Vec<Expr>,
    /// Whether one of those reads each expression, and these expressions, ascending.
    needed: Vec<bool>,
    expressions: Vec<Expr>,
    /// What the values of the call say about each needed expression.
    state: Vec<Value>,
    /// The values of the expressions in one combination.
    values: Vec<Option<u64>>,
    /// A slot of those that each needed expression with a random value reads.
    reads: Vec<usize>,
    /// The values of the variables in one combination.
    variables: Vec<u64>,
    /// The slot, a position in the cycles of the call, of each variable.
    slots: Vec<usize>,
    /// The slots that constraints link.
    linked: DisjointSets,
    groups: Vec<Group>,
    /// Groups of earlier calls, kept to reuse their allocations.
    spare: Vec<Group>,
    /// The group of each set of [`linked`](Self::linked).
    group_of: Vec<usize>,
    order: Vec<usize>,
    /// [`choose_values`]'s flags, one per set of members.
    present: Vec<bool>,
    eligible: Vec<bool>,
}

/// Variables that constraints link.
#[derive(Clone, Debug, Default)]
struct Group {
    /// The slots, in the order of their variables.
    members: Vec<usize>,
    /// The expressions that have to be 1.
    roots: Vec<Expr>,
    /// The expressions to evaluate in each combination, operands first.
    nodes: Vec<Expr>,
    /// The bits of the members together: a combination is their values side by side,
    /// the first member lowest.
    bits: u32,
    /// The combinations that satisfy the constraints.
    permitted: Vec<u64>,
}

/// The finalizer of SplitMix64, which spreads a change of one bit over all.
fn mix(mut word: u64) -> u64 {
    word = (word ^ (word >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    word = (word ^ (word >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    word ^ (word >> 31)
}

/// Draws the variables of `cycles`, where `numbers` has the variable of the model for
/// each, and updates what they keep. `solution` gets a value for every variable: the
/// known ones theirs, those drawn theirs and 0 for the rest. Returns `false` if there
/// is no solution, which still counts as a call for the cycles.
///
/// A cycle whose variable is not random in the call is left as it is (18.8).
///
/// Panics if an enabled constraint is soft or has a distribution (18.5.3, 18.5.13), or
/// reads a random variable without a cycle, or a cycled variable is over 8 bits.
pub(crate) fn draw(
    model: &Model,
    request: Request,
    numbers: &[usize],
    cycles: &mut [Cycle],
    choose: &mut impl Choose,
    scratch: &mut Scratch,
    solution: &mut Vec<u64>,
) -> Result<bool, Failure> {
    let mut satisfiable = prepare(model, request, numbers, scratch)?;
    for group in &mut scratch.groups {
        if LINK_LIMIT.checked_shr(group.bits).unwrap_or(0) == 0 {
            return Err(Failure::TooMany);
        }
        enumerate(
            model,
            group,
            numbers,
            &mut scratch.values,
            &mut scratch.variables,
        );
        satisfiable &= group.permitted.iter().any(|&word| word != 0);
    }
    // Only now that the call is known to run to its end is any cycle changed.
    for group in &scratch.groups {
        let mut hash = mix(u64::from(group.bits));
        for &word in &group.permitted {
            hash = mix(hash ^ word);
        }
        for (position, &slot) in group.members.iter().enumerate() {
            let cycle = &mut cycles[slot];
            let width = model.width(model.variables()[numbers[slot]]).bits();
            let permitted = mix(hash ^ (position as u64) << 8 ^ u64::from(width));
            if cycle.permitted != permitted {
                cycle.permitted = permitted;
                cycle.used = [0; 4];
            }
        }
    }
    solution.clear();
    solution.extend(request.values.iter().map(|&value| match value {
        Value::Known(value) => value,
        Value::Random | Value::Error => 0,
    }));
    if satisfiable {
        for group in &scratch.groups {
            let flags = (&mut scratch.present, &mut scratch.eligible);
            choose_values(model, group, numbers, cycles, flags, choose, solution);
        }
    }
    Ok(satisfiable)
}

/// Fills [`Scratch::groups`]. Returns `false` if a constraint that reads no random
/// variable does not hold.
fn prepare(
    model: &Model,
    request: Request,
    numbers: &[usize],
    scratch: &mut Scratch,
) -> Result<bool, Failure> {
    let enabled = |id| request.enabled[model.block(id).index()];
    assert!(
        model.softs().iter().all(|soft| !enabled(soft.constraint)),
        "a soft constraint on a randc variable"
    );
    assert!(
        model.dists().iter().all(|dist| !enabled(dist.constraint)),
        "a distribution on a randc variable"
    );
    let count = model.nodes().len();
    scratch.slots.clear();
    scratch.slots.resize(model.variables().len(), NONE);
    for (slot, &number) in numbers.iter().enumerate() {
        if request.values[number] != Value::Random {
            continue;
        }
        let width = model.width(model.variables()[number]);
        assert!(width.bits() <= MAX_BITS, "a randc variable of over 8 bits");
        assert!(scratch.slots[number] == NONE, "two cycles of one variable");
        scratch.slots[number] = slot;
    }
    scratch.constraints.clear();
    let constraints = model.constraints().filter(|&(id, _)| enabled(id));
    scratch.constraints.extend(constraints);
    scratch.declared.clear();
    let declared = model.declared().iter();
    let declared = declared.filter(|&&(number, _)| scratch.slots[number] != NONE);
    scratch.declared.extend(declared.map(|&(_, inside)| inside));

    let needed = &mut scratch.needed;
    needed.clear();
    needed.resize(count, false);
    for expr in roots(&scratch.constraints, &scratch.declared) {
        needed[expr.index()] = true;
    }
    // Operands come before the expressions that use them.
    for index in (0..count).rev() {
        if needed[index] {
            for operand in model.node(model.expression(index)).operands() {
                needed[operand.index()] = true;
            }
        }
    }
    scratch.expressions.clear();
    let needed = (0..count).filter(|&index| needed[index]);
    scratch
        .expressions
        .extend(needed.map(|index| model.expression(index)));

    scratch.state.resize(count, Value::Error);
    let within = Within {
        expressions: &scratch.expressions,
        constraints: &scratch.constraints,
        declared: &scratch.declared,
        disables: &[],
    };
    let holds = match settle_within(model, request.values, &within, &mut scratch.state) {
        Ok(open) => open.is_some(),
        Err(Unsettled::Constraint(id)) => return Err(Failure::Invalid(id)),
        Err(Unsettled::Disable(_)) => unreachable!("no `disable soft` is looked at"),
    };

    scratch.reads.clear();
    scratch.reads.resize(count, NONE);
    scratch.values.resize(count, None);
    scratch.linked.reset(numbers.len());
    let (state, reads, linked) = (&scratch.state, &mut scratch.reads, &mut scratch.linked);
    for &expr in &scratch.expressions {
        let index = expr.index();
        scratch.values[index] = match state[index] {
            Value::Known(value) => Some(value),
            Value::Random | Value::Error => None,
        };
        if state[index] != Value::Random {
            continue;
        }
        let node = model.node(expr);
        if let Node::Variable(number) = *node {
            reads[index] = match scratch.slots[number] {
                NONE => UNLISTED,
                slot => slot,
            };
            continue;
        }
        let known = |expr: Expr| match state[expr.index()] {
            Value::Known(value) => Some(value),
            Value::Random | Value::Error => None,
        };
        for operand in node.relevant_operands(known) {
            let other = reads[operand.index()];
            if other == UNLISTED {
                reads[index] = UNLISTED;
            } else if other != NONE && reads[index] == NONE {
                reads[index] = other;
            } else if other != NONE && reads[index] != UNLISTED {
                linked.join(reads[index], other);
            }
        }
    }

    scratch.spare.append(&mut scratch.groups);
    scratch.group_of.clear();
    scratch.group_of.resize(numbers.len(), NONE);
    scratch.order.clear();
    let slots = scratch.slots.iter().copied();
    scratch.order.extend(slots.filter(|&slot| slot != NONE));
    // In the order of their variables, so that the draws do not depend on the order of
    // the cycles.
    scratch.order.sort_unstable_by_key(|&slot| numbers[slot]);
    for &slot in &scratch.order {
        let at = &mut scratch.group_of[linked.find(slot)];
        if *at == NONE {
            *at = scratch.groups.len();
            let mut group = scratch.spare.pop().unwrap_or_default();
            group.members.clear();
            group.roots.clear();
            group.nodes.clear();
            group.bits = 0;
            scratch.groups.push(group);
        }
        let group = &mut scratch.groups[*at];
        group.members.push(slot);
        group.bits += model.width(model.variables()[numbers[slot]]).bits();
    }

    let group_of = &scratch.group_of;
    for expr in roots(&scratch.constraints, &scratch.declared) {
        if state[expr.index()] != Value::Random {
            continue;
        }
        let slot = reads[expr.index()];
        assert!(
            slot != UNLISTED,
            "a constraint on a randc variable reads a rand variable"
        );
        let group = group_of[linked.find(slot)];
        scratch.groups[group].roots.push(expr);
    }
    for &expr in &scratch.expressions {
        if state[expr.index()] == Value::Random && reads[expr.index()] < UNLISTED {
            let group = group_of[linked.find(reads[expr.index()])];
            scratch.groups[group].nodes.push(expr);
        }
    }
    Ok(holds)
}

/// What has to be 1: the constraints, then the declarations.
fn roots<'a>(
    constraints: &'a [(ConstraintId, Expr)],
    declared: &'a [Expr],
) -> impl Iterator<Item = Expr> + 'a {
    let constraints = constraints.iter().map(|&(_, expr)| expr);
    constraints.chain(declared.iter().copied())
}

/// The values of the members of `group` in `combination`, each with its slot.
fn members<'a>(
    model: &'a Model,
    group: &'a Group,
    numbers: &'a [usize],
    combination: u64,
) -> impl Iterator<Item = (usize, u64)> + 'a {
    let mut rest = combination;
    group.members.iter().map(move |&slot| {
        let width = model.width(model.variables()[numbers[slot]]);
        let value = rest & width.max_value();
        rest >>= width.bits();
        (slot, value)
    })
}

/// Fills [`Group::permitted`].
fn enumerate(
    model: &Model,
    group: &mut Group,
    numbers: &[usize],
    values: &mut [Option<u64>],
    variables: &mut Vec<u64>,
) {
    let count = 1u64 << group.bits;
    group.permitted.clear();
    group.permitted.resize(count.div_ceil(64) as usize, 0);
    variables.resize(model.variables().len(), 0);
    for combination in 0..count {
        for (slot, value) in members(model, group, numbers, combination) {
            variables[numbers[slot]] = value;
        }
        for &expr in &group.nodes {
            let operand = |expr: Expr| (model.width(expr), values[expr.index()]);
            values[expr.index()] =
                evaluate(model.node(expr), model.width(expr), variables, operand);
        }
        if group
            .roots
            .iter()
            .all(|root| values[root.index()] == Some(1))
        {
            group.permitted[(combination / 64) as usize] |= 1 << (combination % 64);
        }
    }
}

/// Chooses an eligible combination of `group`, which has a permitted one.
fn choose_values(
    model: &Model,
    group: &Group,
    numbers: &[usize],
    cycles: &mut [Cycle],
    (present, eligible): (&mut Vec<bool>, &mut Vec<bool>),
    choose: &mut impl Choose,
    solution: &mut [u64],
) {
    let permitted = || {
        (0..1u64 << group.bits).filter(|&combination| {
            group.permitted[(combination / 64) as usize] >> (combination % 64) & 1 == 1
        })
    };
    // The members whose value in `combination` is not used yet, a bit for each.
    let unused = |cycles: &[Cycle], combination| {
        members(model, group, numbers, combination)
            .enumerate()
            .filter(|&(_, (slot, value))| !cycles[slot].is_used(value))
            .fold(0, |set, (position, _)| set | 1 << position)
    };
    let sets = 1usize << group.members.len();
    // Whether a permitted combination has this set of unused members, and then whether
    // one has it or more.
    present.clear();
    present.resize(sets, false);
    for combination in permitted() {
        present[unused(cycles, combination)] = true;
    }
    eligible.clear();
    eligible.resize(sets, false);
    for set in (0..sets).rev() {
        let mut above = false;
        for position in 0..group.members.len() {
            let more = set | 1 << position;
            above |= more != set && present[more];
        }
        eligible[set] = present[set] && !above;
        present[set] |= above;
    }
    let among = || permitted().filter(|&each| eligible[unused(cycles, each)]);
    let chosen = choose.below(among().count() as u128);
    let combination = among().nth(chosen as usize).expect("counted");
    let chosen_unused = unused(cycles, combination);
    for (position, (slot, value)) in members(model, group, numbers, combination).enumerate() {
        solution[numbers[slot]] = value;
        let used = &mut cycles[slot].used;
        // A value that was used starts a new cycle.
        if chosen_unused >> position & 1 == 0 {
            *used = [0; 4];
        }
        used[(value / 64) as usize] |= 1 << (value % 64);
    }
}

#[cfg(test)]
mod tests;
