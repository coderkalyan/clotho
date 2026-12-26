// SPDX-License-Identifier: MIT

//! Values for `randc` variables (18.4.2), which are solved before the others. A
//! constraint that is soft, has a distribution or reads a random variable without a
//! cycle takes no part (18.5.3, 18.5.11, 18.5.13).
//!
//! A cycle is over the ordinals of the values that the declaration allows, in ascending
//! order: those of [`ModelBuilder::variable_in`](crate::ModelBuilder::variable_in), or
//! all of the width. A variable that no constraint links to another takes its values in
//! an order that the seed of its cycle fixes:
//!
//! - With up to 256 declared values, `used` has a bit for each ordinal, and the next
//!   value is the unused permitted one with the least [`key`].
//! - With more, `used[0]` is a position in [`permute`], a permutation of the ordinals
//!   of the permitted values, keyed by the seed: the permitted values are a list of
//!   ranges and the bits that they have fixed, as `x[15:0] == 4` or `x % 4 == 0` fix,
//!   and no value is enumerated. A constraint that is neither, as `x % 3 == 0`, is
//!   checked value by value, and the permutation passes over the values that fail it.
//!
//! Linked variables are few: a call enumerates every combination of their values. Of
//! the combinations that satisfy the constraints, those are eligible whose set of
//! variables with a value not yet used in their cycle is not contained in the set of
//! another one, and one of them is chosen uniformly: no cycle starts over while a
//! solution does without that.

use std::hash::{DefaultHasher, Hash, Hasher};

use crate::evaluate::evaluate;
use crate::model::{BinaryOperator, ConstraintId, Expr, Model, Node, UnaryOperator};
use crate::narrow::DisjointSets;
use crate::random::{Choose, RandomSource, Uniform};
use crate::request::{Request, Value};
use crate::set::{Range, Set, gaps, overlaps};
use crate::settle::{Within, settle_within};
use crate::solver::SolveError;
use crate::width::Width;

/// The most combinations of values of linked `randc` variables that a call enumerates.
/// Beyond it, a call ends without an answer.
pub(crate) const LINK_LIMIT: u64 = 1 << 16;

/// The most declared values of a variable whose cycle keeps a bit for each.
const BITMAP_LIMIT: u64 = 256;

/// The most values that a call passes over because they fail a constraint.
pub(crate) const WALK_LIMIT: u64 = 1 << 16;

/// What a `randc` variable keeps from one call to the next, all 0 before its first
/// draw.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct CycleState {
    /// Fixes the order of the values of the cycle; drawn when the cycle starts.
    pub seed: u64,
    /// A hash of the values that the constraints permitted in the last call, or 0 for
    /// all that the declaration allows. The cycle starts over when they differ (18.4.2).
    pub permitted: u64,
    /// With up to 256 declared values, a bit for each ordinal taken in the cycle; with
    /// more, `used[0]` is the number of values that the cycle has passed.
    pub used: [u64; 4],
}

/// A `randc` variable of a call.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Cycle {
    /// The number of the part in the call, from 0.
    pub part: usize,
    /// The number of the variable in that part.
    pub variable: usize,
    /// What it keeps between calls.
    pub state: CycleState,
}

impl CycleState {
    /// The ordinal, from 0 to `count - 1`, of the next value of a variable that no
    /// constraint is on, whose declaration allows `count` values: what
    /// [`Solver::cycle`](crate::Solver::cycle) does for it. A cycle that constraints
    /// have restricted starts over.
    ///
    /// Panics unless `count` is from 1 to 2^32.
    pub fn next(&mut self, count: u64, random: &mut impl RandomSource) -> u64 {
        assert!((1..=1 << 32).contains(&count), "no count of values");
        if self.permitted != 0 {
            *self = CycleState::default();
        }
        let mut choose = Uniform::new(random);
        if count <= BITMAP_LIMIT {
            self.take_bit(&full_bitmap(count), &mut choose)
        } else {
            self.take_position(count, &mut choose)
        }
    }

    fn is_used(&self, ordinal: u64) -> bool {
        self.used[(ordinal / 64) as usize] >> (ordinal % 64) & 1 == 1
    }

    fn set_used(&mut self, ordinal: u64) {
        self.used[(ordinal / 64) as usize] |= 1 << (ordinal % 64);
    }

    /// Takes the unused ordinal of `permitted`, which has one, with the least [`key`].
    fn take_bit(&mut self, permitted: &[u64; 4], choose: &mut impl Choose) -> u64 {
        let mut eligible: [u64; 4] = std::array::from_fn(|i| permitted[i] & !self.used[i]);
        if eligible == [0; 4] {
            self.used = [0; 4];
            eligible = *permitted;
        }
        if self.used == [0; 4] {
            self.seed = choose.below(1 << 64);
        }
        let ordinal = (0..BITMAP_LIMIT)
            .filter(|&k| eligible[(k / 64) as usize] >> (k % 64) & 1 == 1)
            .min_by_key(|&k| key(self.seed, k))
            .expect("a permitted value");
        self.set_used(ordinal);
        ordinal
    }

    /// The next of the `count` ordinals of a cycle that keeps a position.
    fn take_position(&mut self, count: u64, choose: &mut impl Choose) -> u64 {
        if self.used[0] >= count {
            self.used[0] = 0;
        }
        if self.used[0] == 0 {
            self.seed = choose.below(1 << 64);
        }
        let ordinal = permute(self.seed, count, self.used[0]);
        self.used[0] += 1;
        ordinal
    }

    /// Starts the cycle over if `permitted` differs from what the last call had.
    fn restrict(&mut self, permitted: u64) {
        if self.permitted != permitted {
            self.permitted = permitted;
            self.used = [0; 4];
        }
    }
}

/// The finalizer of SplitMix64, which spreads a change of one bit over all.
fn mix(mut word: u64) -> u64 {
    word = (word ^ (word >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    word = (word ^ (word >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    word ^ (word >> 31)
}

const GOLDEN: u64 = 0x9E37_79B9_7F4A_7C15;

/// The key of ordinal `k`: the values of a cycle with a bit for each come in ascending
/// order of their keys. Clotho's runtime has the same definition for variables without
/// constraints (`RandcOrder.h`), as of [`permute`].
fn key(seed: u64, k: u64) -> u64 {
    mix(seed.wrapping_add((k + 1).wrapping_mul(GOLDEN)))
}

/// The ordinal at `position` of a permutation of 0 to `count - 1`: four rounds, each a
/// bijection on the bits of `count - 1`, repeated while they give `count` or more.
fn permute(seed: u64, count: u64, position: u64) -> u64 {
    let bits = 64 - (count - 1).leading_zeros();
    let mask = 1u64.checked_shl(bits).map_or(u64::MAX, |one| one - 1);
    let mut x = position;
    loop {
        for round in 0..4u64 {
            let k = mix(seed.wrapping_add((round + 1).wrapping_mul(GOLDEN)));
            x = x.wrapping_add(k) & mask;
            x = x.wrapping_mul((k >> 32) | 1) & mask;
            x ^= x >> bits.div_ceil(2);
        }
        if x < count {
            return x;
        }
    }
}

/// The first `count` bits, up to 256 of them.
fn full_bitmap(count: u64) -> [u64; 4] {
    std::array::from_fn(|i| {
        let above = count.saturating_sub(64 * i as u64);
        1u64.checked_shl(above.min(64) as u32)
            .map_or(u64::MAX, |one| one - 1)
    })
}

/// The number of values in `ranges`, at most 2^32.
fn count(ranges: &[Range]) -> u64 {
    ranges.iter().map(|range| range.high - range.low + 1).sum()
}

/// The value at `ordinal` of those in `ranges`.
fn nth(ranges: &[Range], mut ordinal: u64) -> u64 {
    for range in ranges {
        let last = range.high - range.low;
        if ordinal <= last {
            return range.low + ordinal;
        }
        ordinal -= last + 1;
    }
    unreachable!("an ordinal below the count")
}

/// No slot, for an expression that reads no variable.
const NONE: usize = usize::MAX;

/// The allocations of a call, kept for the next one.
#[derive(Clone, Debug, Default)]
pub(crate) struct Scratch {
    /// The enabled constraints that take part.
    constraints: Vec<(ConstraintId, Expr)>,
    /// Whether each expression reads a random variable that has no cycle.
    other: Vec<bool>,
    /// Whether a constraint reads each expression, and these expressions, ascending.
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
    /// The values that the declaration of the variable of each slot allows.
    domains: Vec<Vec<Range>>,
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
    /// What the cycles keep: after the change of what is permitted, and after the draw.
    restricted: Vec<CycleState>,
    drawn: Vec<CycleState>,
}

/// Variables that constraints link, or one that none links.
#[derive(Clone, Debug, Default)]
struct Group {
    /// The slots, in the order of their variables.
    members: Vec<usize>,
    /// The expressions that have to be 1.
    roots: Vec<Expr>,
    /// The expressions to evaluate in each combination, operands first.
    nodes: Vec<Expr>,
    /// The combinations of ordinals that satisfy the constraints, the first member
    /// counting fastest; the ordinals themselves for one member with a bitmap.
    permitted: Vec<u64>,
    /// For one member with over 256 declared values: the values that the constraints
    /// that are lists of ranges permit, the bits that constraints fix to 0 and to 1,
    /// and the other constraints, which each value has to pass.
    ranges: Vec<Range>,
    zeros: u64,
    ones: u64,
    filters: Vec<Expr>,
    /// Whether the constraints permit all that the declarations allow.
    is_free: bool,
}

/// Draws the variables of `cycles`, where `numbers` has the variable of the model for
/// each, and updates what they keep. `solution` gets a value for every variable: the
/// known ones theirs, those drawn theirs and 0 for the rest. Returns `false` if there
/// is no solution: no cycle advances then, but one starts over if what is permitted
/// changed.
///
/// A cycle whose variable is not random in the call is left as it is (18.8).
///
/// Panics if a cycled variable has over 2^32 declared values or two cycles.
pub(crate) fn draw(
    model: &Model,
    request: Request,
    numbers: &[usize],
    cycles: &mut [Cycle],
    choose: &mut impl Choose,
    scratch: &mut Scratch,
    solution: &mut Vec<u64>,
) -> Result<bool, SolveError> {
    let mut satisfiable = prepare(model, request, numbers, scratch)?;
    scratch.restricted.clear();
    scratch
        .restricted
        .extend(cycles.iter().map(|cycle| cycle.state));
    for group in &mut scratch.groups {
        satisfiable &= permit(
            model,
            group,
            numbers,
            &scratch.domains,
            &scratch.state,
            &mut scratch.values,
            &mut scratch.variables,
            &mut scratch.restricted,
        )?;
    }
    solution.clear();
    solution.extend(request.values.iter().map(|&value| match value {
        Value::Known(value) => value,
        Value::Random | Value::Error => 0,
    }));
    scratch.drawn.clone_from(&scratch.restricted);
    if satisfiable {
        for group in &scratch.groups {
            let domains = &scratch.domains;
            if let [slot] = group.members[..] {
                let state = &mut scratch.drawn[slot];
                let number = numbers[slot];
                let value = if count(&domains[slot]) <= BITMAP_LIMIT {
                    let permitted = std::array::from_fn(|i| *group.permitted.get(i).unwrap_or(&0));
                    nth(&domains[slot], state.take_bit(&permitted, choose))
                } else {
                    let found = walk(
                        model,
                        group,
                        number,
                        state,
                        choose,
                        &mut scratch.values,
                        &mut scratch.variables,
                    )?;
                    let Some(value) = found else {
                        satisfiable = false;
                        break;
                    };
                    value
                };
                solution[number] = value;
            } else {
                let flags = (&mut scratch.present, &mut scratch.eligible);
                let states = &mut scratch.drawn;
                choose_values(group, numbers, domains, states, flags, choose, solution);
            }
        }
    }
    let states = if satisfiable {
        &scratch.drawn
    } else {
        &scratch.restricted
    };
    for (cycle, &state) in cycles.iter_mut().zip(states) {
        cycle.state = state;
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
) -> Result<bool, SolveError> {
    let count_of_nodes = model.nodes().len();
    scratch.slots.clear();
    scratch.slots.resize(model.variables().len(), NONE);
    scratch.domains.resize_with(numbers.len(), Vec::new);
    for (slot, &number) in numbers.iter().enumerate() {
        if request.values[number] != Value::Random {
            continue;
        }
        assert!(scratch.slots[number] == NONE, "two cycles of one variable");
        scratch.slots[number] = slot;
        let domain = &mut scratch.domains[slot];
        domain.clear();
        let declared = model.declared();
        let declared = declared.binary_search_by_key(&number, |&(each, _)| each);
        match declared.ok().map(|at| model.node(model.declared()[at].1)) {
            Some(Node::Inside { ranges, .. }) => domain.extend_from_slice(ranges),
            _ => domain.push(Range {
                low: 0,
                high: model.width(model.variables()[number]).max_value(),
            }),
        }
        let small = domain
            .iter()
            .try_fold(0u64, |sum, range| {
                sum.checked_add(range.high - range.low)?.checked_add(1)
            })
            .is_some_and(|sum| sum <= 1 << 32);
        assert!(small, "a randc variable of over 2^32 values");
    }

    // A constraint that reads another random variable takes no part, whatever its
    // value.
    let other = &mut scratch.other;
    other.clear();
    other.resize(count_of_nodes, false);
    for index in 0..count_of_nodes {
        let node = model.node(model.expression(index));
        other[index] = match *node {
            Node::Variable(number) => {
                request.values[number] == Value::Random && scratch.slots[number] == NONE
            }
            _ => node.operands().any(|operand| other[operand.index()]),
        };
    }
    scratch.constraints.clear();
    let constraints = model.constraints().filter(|&(id, expr)| {
        request.enabled[model.block(id).index()]
            && !model.is_soft(id)
            && model.find_dist(id).is_none()
            && !other[expr.index()]
    });
    scratch.constraints.extend(constraints);

    let needed = &mut scratch.needed;
    needed.clear();
    needed.resize(count_of_nodes, false);
    for &(_, expr) in &scratch.constraints {
        needed[expr.index()] = true;
    }
    // Operands come before the expressions that use them.
    for index in (0..count_of_nodes).rev() {
        if needed[index] {
            for operand in model.node(model.expression(index)).operands() {
                needed[operand.index()] = true;
            }
        }
    }
    scratch.expressions.clear();
    let needed = (0..count_of_nodes).filter(|&index| needed[index]);
    scratch
        .expressions
        .extend(needed.map(|index| model.expression(index)));

    scratch.state.resize(count_of_nodes, Value::Error);
    let within = Within {
        expressions: &scratch.expressions,
        constraints: &scratch.constraints,
        declared: &[],
        disables: &[],
    };
    let open = settle_within(model, request.values, &within, &mut scratch.state);
    let holds = open.map_err(|failed| failed.error(model))?.is_some();

    scratch.reads.clear();
    scratch.reads.resize(count_of_nodes, NONE);
    scratch.values.resize(count_of_nodes, None);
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
            reads[index] = scratch.slots[number];
            continue;
        }
        let known = |expr: Expr| known(state, expr);
        for operand in node.relevant_operands(known) {
            let other = reads[operand.index()];
            if other != NONE && reads[index] == NONE {
                reads[index] = other;
            } else if other != NONE {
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
            scratch.groups.push(group);
        }
        scratch.groups[*at].members.push(slot);
    }

    let group_of = &scratch.group_of;
    for &(_, expr) in &scratch.constraints {
        if state[expr.index()] != Value::Random {
            continue;
        }
        let group = group_of[linked.find(reads[expr.index()])];
        scratch.groups[group].roots.push(expr);
    }
    for &expr in &scratch.expressions {
        if state[expr.index()] == Value::Random && reads[expr.index()] != NONE {
            let group = group_of[linked.find(reads[expr.index()])];
            scratch.groups[group].nodes.push(expr);
        }
    }
    Ok(holds)
}

fn known(state: &[Value], expr: Expr) -> Option<u64> {
    match state[expr.index()] {
        Value::Known(value) => Some(value),
        Value::Random | Value::Error => None,
    }
}

/// Finds what the constraints of `group` permit, and starts the cycles over in `states`
/// for which that changed. Returns `false` if they permit nothing, which for a
/// constraint that is checked value by value is left to [`walk`].
#[allow(clippy::too_many_arguments)]
fn permit(
    model: &Model,
    group: &mut Group,
    numbers: &[usize],
    domains: &[Vec<Range>],
    state: &[Value],
    values: &mut [Option<u64>],
    variables: &mut Vec<u64>,
    states: &mut [CycleState],
) -> Result<bool, SolveError> {
    variables.resize(model.variables().len(), 0);
    if let [slot] = group.members[..]
        && count(&domains[slot]) > BITMAP_LIMIT
    {
        let variable = model.variables()[numbers[slot]];
        group.ranges.clear();
        group.ranges.extend_from_slice(&domains[slot]);
        group.filters.clear();
        (group.zeros, group.ones) = (0, 0);
        let mut pending: Vec<Expr> = group.roots.clone();
        while let Some(expr) = pending.pop() {
            match *model.node(expr) {
                Node::Binary {
                    operator: BinaryOperator::LogicalAnd,
                    left,
                    right,
                } => pending.extend([right, left]),
                _ => {
                    if let Some((mask, value)) = bits_of(model, state, variable, expr) {
                        // Bits that two constraints fix to other values, or a value
                        // that no bits give, leave no value.
                        let one_value = value & !mask != 0;
                        let conflict = (group.ones & mask & !value) | (group.zeros & value);
                        if one_value || conflict != 0 {
                            group.ranges.clear();
                        }
                        group.ones |= value & mask;
                        group.zeros |= mask & !value;
                    } else if let Some(ranges) = ranges_of(model, state, variable, expr) {
                        let both = overlaps(&group.ranges, &ranges);
                        group.ranges.clear();
                        group.ranges.extend_from_slice(&both);
                    } else {
                        group.filters.push(expr);
                    }
                }
            }
        }
        // Ranges that touch are joined, so that one set has one list.
        let max = model.width(variable).max_value();
        let outside: Vec<Range> = gaps(&group.ranges, max).collect();
        group.ranges.clear();
        group.ranges.extend(gaps(&outside, max));
        group.is_free = group.filters.is_empty()
            && group.zeros | group.ones == 0
            && group.ranges == domains[slot];
        let hash = if group.is_free {
            0
        } else {
            let mut hasher = DefaultHasher::new();
            (group.zeros, group.ones).hash(&mut hasher);
            for range in &group.ranges {
                (range.low, range.high).hash(&mut hasher);
            }
            if !group.filters.is_empty() {
                residual(model, state, group, &mut hasher);
            }
            hasher.finish().max(1)
        };
        states[slot].restrict(hash);
        return Ok(permitted_count(model.width(variable), group) != 0);
    }

    let mut combinations: u64 = 1;
    for &slot in &group.members {
        let size = count(&domains[slot]);
        // A bitmap has a bit for each value, and a linked variable needs one.
        combinations = match combinations.checked_mul(size) {
            Some(product) if size <= BITMAP_LIMIT && product <= LINK_LIMIT => product,
            _ => return Err(SolveError::LimitReached),
        };
    }
    enumerate(
        model,
        group,
        numbers,
        domains,
        combinations,
        values,
        variables,
    );
    let found: u64 = group
        .permitted
        .iter()
        .map(|word| u64::from(word.count_ones()))
        .sum();
    group.is_free = found == combinations;
    let mut hash = mix(combinations);
    for &word in &group.permitted {
        hash = mix(hash ^ word);
    }
    for (position, &slot) in group.members.iter().enumerate() {
        let own = mix(hash ^ ((position as u64) << 32) ^ group.members.len() as u64);
        states[slot].restrict(if group.is_free { 0 } else { own.max(1) });
    }
    Ok(found != 0)
}

/// The bits of `variable`, the only random one that `expr` reads, that are 1 in every
/// value for which `expr` is 1, as the mask of the bits it fixes and their values, if
/// `expr` says no more than that: a slice, a mask or a remainder by a power of two
/// equal to a known value. Bits of the value outside the mask mean no value.
fn bits_of(model: &Model, state: &[Value], variable: Expr, expr: Expr) -> Option<(u64, u64)> {
    let slice = |expr: Expr| slice_of(model, state, variable, expr);
    let one_bit = |expr: Expr| {
        let (shift, mask) = slice(expr)?;
        (model.width(expr).bits() == 1 && mask == 1).then_some(shift)
    };
    let (shift, mask, value) = match *model.node(expr) {
        Node::Binary {
            operator: BinaryOperator::Equal,
            left,
            right,
        } => {
            let (part, value) = match (known(state, left), known(state, right)) {
                (None, Some(value)) => (left, value),
                (Some(value), None) => (right, value),
                _ => return None,
            };
            let (shift, mask) = slice(part)?;
            (shift, mask, value)
        }
        Node::Unary {
            operator: UnaryOperator::Not,
            operand,
        } => (one_bit(operand)?, 1, 0),
        _ => (one_bit(expr)?, 1, 1),
    };
    // A value with bits outside the mask stays outside it, past the variable's bits.
    let fits = value & !mask == 0;
    Some(if fits {
        (mask << shift, value << shift)
    } else {
        (0, 1)
    })
}

/// `(shift, mask)` if `expr` is `(variable >> shift) & mask`.
fn slice_of(model: &Model, state: &[Value], variable: Expr, expr: Expr) -> Option<(u32, u64)> {
    let slice = |expr: Expr| slice_of(model, state, variable, expr);
    if expr == variable {
        return Some((0, model.width(variable).max_value()));
    }
    match *model.node(expr) {
        Node::Unary {
            operator: UnaryOperator::Truncate | UnaryOperator::ZeroExtend,
            operand,
        } => {
            let (shift, mask) = slice(operand)?;
            Some((shift, mask & model.width(expr).max_value()))
        }
        Node::Binary {
            operator,
            left,
            right,
        } => {
            let (part, amount) = match (known(state, left), known(state, right)) {
                (None, Some(amount)) => (left, amount),
                (Some(amount), None) if operator == BinaryOperator::And => (right, amount),
                _ => return None,
            };
            let (shift, mask) = slice(part)?;
            match operator {
                BinaryOperator::ShiftRight => {
                    // A shift of all the bits there are leaves none.
                    let by = amount.min(63) as u32;
                    let left_over = mask.checked_shr(by).filter(|_| amount < 64);
                    left_over
                        .filter(|&mask| mask != 0)
                        .map(|mask| (shift + by, mask))
                }
                BinaryOperator::And => Some((shift, mask & amount)),
                BinaryOperator::RemainderUnsigned if amount.is_power_of_two() => {
                    Some((shift, mask & (amount - 1)))
                }
                _ => None,
            }
        }
        _ => None,
    }
}

/// The values of one range with the bits that `group` fixes.
fn with_bits(width: Width, group: &Group, range: Range) -> Set {
    let range = Set::from_ranges(width, [range]);
    range.intersect(&Set::from_bits(width, group.zeros, group.ones))
}

/// The number of values that the ranges and fixed bits of `group` permit.
fn permitted_count(width: Width, group: &Group) -> u64 {
    if group.zeros | group.ones == 0 {
        return count(&group.ranges);
    }
    let each = group.ranges.iter();
    each.map(|&range| with_bits(width, group, range).count() as u64)
        .sum()
}

/// The value at `ordinal` of those.
fn permitted_value(width: Width, group: &Group, mut ordinal: u64) -> u64 {
    if group.zeros | group.ones == 0 {
        return nth(&group.ranges, ordinal);
    }
    for &range in &group.ranges {
        let values = with_bits(width, group, range);
        let here = values.count() as u64;
        if ordinal < here {
            return values.nth(ordinal);
        }
        ordinal -= here;
    }
    unreachable!("an ordinal below the count")
}

/// The values of `variable`, the only random one that `expr` reads, for which `expr` is
/// 1, if `expr` is made of comparisons with known values and `inside`.
fn ranges_of(model: &Model, state: &[Value], variable: Expr, expr: Expr) -> Option<Vec<Range>> {
    let max = model.width(variable).max_value();
    let all = Range { low: 0, high: max };
    let of = |expr: Expr| ranges_of(model, state, variable, expr);
    let between = |low: u64, high: u64| Range { low, high };
    let complement = |ranges: &[Range]| gaps(ranges, max).collect::<Vec<_>>();
    match state[expr.index()] {
        Value::Known(value) => return Some(if value == 1 { vec![all] } else { Vec::new() }),
        Value::Error => return None,
        Value::Random => {}
    }
    Some(match *model.node(expr) {
        Node::Unary {
            operator: UnaryOperator::Not,
            operand,
        } if model.width(expr).bits() == 1 => complement(&of(operand)?),
        Node::Binary {
            operator,
            left,
            right,
        } => match operator {
            BinaryOperator::LogicalAnd => overlaps(&of(left)?, &of(right)?).into_vec(),
            BinaryOperator::LogicalOr => {
                let (one, two) = (complement(&of(left)?), complement(&of(right)?));
                complement(&overlaps(&one, &two))
            }
            BinaryOperator::Equal | BinaryOperator::Less | BinaryOperator::LessSigned => {
                let (bound, is_left) = if left == variable {
                    (known(state, right)?, true)
                } else if right == variable {
                    (known(state, left)?, false)
                } else {
                    return None;
                };
                // The first value with the sign bit.
                let sign = max / 2 + 1;
                // The values below and above the bound, as unsigned numbers from
                // `low` to `high`.
                let below = |low: u64| (bound > low).then(|| between(low, bound - 1));
                let above = |high: u64| (bound < high).then(|| between(bound + 1, high));
                let ranges = match (operator, is_left) {
                    (BinaryOperator::Equal, _) => [Some(between(bound, bound)), None],
                    (BinaryOperator::Less, true) => [below(0), None],
                    (BinaryOperator::Less, false) => [above(max), None],
                    (_, true) if bound >= sign => [below(sign), None],
                    (_, true) => [below(0), Some(between(sign, max))],
                    (_, false) if bound >= sign => [Some(between(0, sign - 1)), above(max)],
                    (_, false) => [above(sign - 1), None],
                };
                ranges.into_iter().flatten().collect()
            }
            _ => return None,
        },
        Node::Select {
            condition,
            then,
            otherwise,
        } => match known(state, condition) {
            Some(1) => of(then)?,
            Some(_) => of(otherwise)?,
            None => {
                let condition = of(condition)?;
                let one = overlaps(&condition, &of(then)?);
                let two = overlaps(&complement(&condition), &of(otherwise)?);
                complement(&overlaps(&complement(&one), &complement(&two)))
            }
        },
        Node::Inside { value, ref ranges } if value == variable => ranges.to_vec(),
        _ => return None,
    })
}

/// Hashes what is left of the filters of `group` once the known values are in.
fn residual(model: &Model, state: &[Value], group: &Group, hasher: &mut DefaultHasher) {
    let zero = model.expression(0);
    let mut hashes = vec![0; group.nodes.last().map_or(0, |last| last.index() + 1)];
    for &expr in &group.nodes {
        let node = model.node(expr);
        let mut own = DefaultHasher::new();
        match node {
            // The variable is the one of the group.
            Node::Variable(_) => 0.hash(&mut own),
            _ => {
                node.map_operands(|_| zero).hash(&mut own);
                for operand in node.operands() {
                    match state[operand.index()] {
                        Value::Known(value) => (1, value).hash(&mut own),
                        Value::Random => (2, hashes[operand.index()]).hash(&mut own),
                        Value::Error => 3.hash(&mut own),
                    }
                }
            }
        }
        hashes[expr.index()] = own.finish();
    }
    for filter in &group.filters {
        hashes[filter.index()].hash(hasher);
    }
}

/// The next value of the one variable of `group`, of over 256 declared values, or
/// `None` if no value passes the constraints. The position of its cycle is one in the
/// permutation of the values that [`Group::ranges`] and the fixed bits permit, of which
/// those that fail a filter are passed over.
fn walk(
    model: &Model,
    group: &Group,
    number: usize,
    state: &mut CycleState,
    choose: &mut impl Choose,
    values: &mut [Option<u64>],
    variables: &mut [u64],
) -> Result<Option<u64>, SolveError> {
    let width = model.width(model.variables()[number]);
    let size = permitted_count(width, group);
    // After twice the values, one whole cycle has passed without success.
    for passed in 0..(2 * size) {
        if passed == WALK_LIMIT {
            return Err(SolveError::LimitReached);
        }
        let value = permitted_value(width, group, state.take_position(size, choose));
        variables[number] = value;
        if !group.filters.is_empty() {
            for &expr in &group.nodes {
                let operand = |expr: Expr| (model.width(expr), values[expr.index()]);
                values[expr.index()] =
                    evaluate(model.node(expr), model.width(expr), variables, operand);
            }
        }
        if group
            .filters
            .iter()
            .all(|filter| values[filter.index()] == Some(1))
        {
            return Ok(Some(value));
        }
    }
    Ok(None)
}

/// The ordinals of the members of `group` in `combination`, each with its slot.
fn members<'a>(
    group: &'a Group,
    domains: &'a [Vec<Range>],
    combination: u64,
) -> impl Iterator<Item = (usize, u64)> + 'a {
    let mut rest = combination;
    group.members.iter().map(move |&slot| {
        let size = count(&domains[slot]);
        let ordinal = rest % size;
        rest /= size;
        (slot, ordinal)
    })
}

/// Fills [`Group::permitted`].
fn enumerate(
    model: &Model,
    group: &mut Group,
    numbers: &[usize],
    domains: &[Vec<Range>],
    combinations: u64,
    values: &mut [Option<u64>],
    variables: &mut [u64],
) {
    group.permitted.clear();
    group
        .permitted
        .resize(combinations.div_ceil(64) as usize, 0);
    for combination in 0..combinations {
        for (slot, ordinal) in members(group, domains, combination) {
            variables[numbers[slot]] = nth(&domains[slot], ordinal);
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

/// Chooses an eligible combination of the linked variables of `group`, which has a
/// permitted one. If the constraints permit all, each takes its own order.
fn choose_values(
    group: &Group,
    numbers: &[usize],
    domains: &[Vec<Range>],
    states: &mut [CycleState],
    (present, eligible): (&mut Vec<bool>, &mut Vec<bool>),
    choose: &mut impl Choose,
    solution: &mut [u64],
) {
    if group.is_free {
        for &slot in &group.members {
            let ordinal = states[slot].take_bit(&full_bitmap(count(&domains[slot])), choose);
            solution[numbers[slot]] = nth(&domains[slot], ordinal);
        }
        return;
    }
    let combinations: u64 = group.members.iter().map(|&s| count(&domains[s])).product();
    let permitted = || {
        (0..combinations).filter(|&combination| {
            group.permitted[(combination / 64) as usize] >> (combination % 64) & 1 == 1
        })
    };
    // The members whose value in `combination` is not used yet, a bit for each.
    let unused = |states: &[CycleState], combination| {
        members(group, domains, combination)
            .enumerate()
            .filter(|&(_, (slot, ordinal))| !states[slot].is_used(ordinal))
            .fold(0, |set, (position, _)| set | 1 << position)
    };
    let sets = 1usize << group.members.len();
    // Whether a permitted combination has this set of unused members, and then whether
    // one has it or more.
    present.clear();
    present.resize(sets, false);
    for combination in permitted() {
        present[unused(states, combination)] = true;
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
    let among = || permitted().filter(|&each| eligible[unused(states, each)]);
    let chosen = choose.below(among().count() as u128);
    let combination = among().nth(chosen as usize).expect("counted");
    let chosen_unused = unused(states, combination);
    for (position, (slot, ordinal)) in members(group, domains, combination).enumerate() {
        solution[numbers[slot]] = nth(&domains[slot], ordinal);
        // A value that was used starts a new cycle.
        if chosen_unused >> position & 1 == 0 {
            states[slot].used = [0; 4];
        }
        states[slot].set_used(ordinal);
    }
}

#[cfg(test)]
mod tests;
