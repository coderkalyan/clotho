// SPDX-License-Identifier: MIT

//! The fallback where the exact draws run out of work, against the enumeration of
//! [`reference`](crate::reference).

use std::collections::BTreeMap;

use super::*;
use crate::budget::{DRAW_LIMIT, GUIDED_LIMIT, SEARCH_RUN, units_spent, with_limits_divided};
use crate::model::{Model, ModelBuilder};
use crate::plan::Plan;
use crate::prepare::{Layout, prepare};
use crate::random::Uniform;
use crate::reference::{Answer, One, Problem, SplitMix64, answer, require, settle};
use crate::request::{Part, Request, Value};
use crate::width::Width;
use crate::{PartConstraint, SolveError, Solver};

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

fn seeded(seed: u64) -> impl FnMut() -> u64 {
    let mut generator = SplitMix64(seed);
    move || generator.next()
}

/// A model narrowed with every variable random and every block in force, which is one
/// group.
struct OneGroup {
    model: Model,
    sets: Sets,
}

impl OneGroup {
    fn new(model: Model) -> OneGroup {
        let values = vec![Value::Random; model.variables().len()];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let Ok(Some((values, open))) = settle(&model, request) else {
            panic!("something is left to solve");
        };
        let narrowed = Narrowed::new(&model, &values, &open.constraints, &mut Budget::default());
        let state = narrowed.expect("narrowing proves nothing");
        let constraints: Vec<_> = model.constraints().collect();
        let expressions: Vec<Expr> = (0..model.nodes().len())
            .map(|index| model.expression(index))
            .collect();
        let mut scratch = Scratch::new(&model);
        let sets = Sets::of(&model, state, &constraints, &expressions, &mut scratch);
        assert_eq!(sets.groups.len(), 1, "one group");
        OneGroup { model, sets }
    }

    fn stuck<'a>(&'a self, scratch: &'a mut Scratch) -> Stuck<'a> {
        Stuck::new(
            &self.model,
            &self.sets,
            self.sets.groups[0].variables[0],
            scratch,
            false,
        )
    }

    /// The total variation distance from all solutions equally likely of guided draws
    /// that take one of up to `results` results.
    fn distance(&self, results: usize) -> f64 {
        let values = vec![Value::Random; self.model.variables().len()];
        let enabled = vec![true; self.model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let Answer::Solutions(solutions) = answer(&self.model, request) else {
            panic!("a valid problem");
        };
        let mut scratch = Scratch::new(&self.model);
        let mut stuck = self.stuck(&mut scratch);
        let mut stream = SplitMix64(1);
        let mut choose = Uniform::new(&mut stream);
        let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
        let draws = 100 * solutions.len() as u32;
        let mut solution = vec![0; values.len()];
        for _ in 0..draws {
            let mut budget = Budget::default();
            let found = guided::draw(&mut stuck, results, &mut budget, &mut choose, &mut solution);
            assert!(found, "a descent ends");
            *counts.entry(solution.clone()).or_default() += 1;
        }
        assert!(counts.keys().all(|values| solutions.contains(values)));
        let share = 1.0 / solutions.len() as f64;
        solutions
            .iter()
            .map(|values| {
                let count = counts.get(values).copied().unwrap_or(0);
                (f64::from(count) / f64::from(draws) - share).abs()
            })
            .sum::<f64>()
            / 2.0
    }
}

/// `a < b < c` at 3 bits: a descent alone takes `b` first and then `a` and `c` among
/// what is left, which makes solutions with few values left for them more likely.
/// Taking one of 16 by the products of the numbers of options undoes most of that.
#[test]
fn one_of_sixteen_results_by_weight_is_near_uniform() {
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..3).map(|_| m.variable(width(3)).expr()).collect();
    for pair in [[x[0], x[1]], [x[1], x[2]]] {
        let less = m.less(pair[0], pair[1]);
        require(&mut m, less);
    }
    let problem = OneGroup::new(m.finish());
    let (one, sixteen) = (problem.distance(1), problem.distance(16));
    println!("a < b < c: {one} with 1 result, {sixteen} with 16");
    assert!(one > 0.1, "{one}");
    assert!(sixteen < 0.06, "{sixteen}");
}

/// `(x * y) & 7 == 4` at 4 bits: how often a value of `y` is a dead end depends on
/// `x`, so backing up from one instead of starting again would favor the values of `x`
/// that have few solutions.
#[test]
fn a_dead_end_starts_the_draw_again() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(4)).expr());
    let product = m.multiply(x, y);
    let seven = m.constant(width(4), 7);
    let low = m.and(product, seven);
    let four = m.constant(width(4), 4);
    let equal = m.equal(low, four);
    require(&mut m, equal);
    let problem = OneGroup::new(m.finish());
    let (one, sixteen) = (problem.distance(1), problem.distance(16));
    println!("(x * y) & 7 == 4: {one} with 1 result, {sixteen} with 16");
    assert!(one > 0.15, "{one}");
    assert!(sixteen < 0.07, "{sixteen}");
}

/// `a < b < a + 5` at 32 bits, which tries hit once in 2^30 and no split helps with,
/// as every box near the diagonal is as sparse: a guided draw gives `a` a value that
/// leaves four of `b`.
fn band(m: &mut ModelBuilder) -> [Expr; 2] {
    let [a, b] = [(); 2].map(|()| m.variable(width(32)).expr());
    let less = m.less(a, b);
    let five = m.constant(width(32), 5);
    let end = m.add(a, five);
    let near = m.less(b, end);
    let both = m.logical_and(less, near);
    require(m, both);
    [a, b]
}

/// The values of one call, which has to succeed, and the constraints it names.
fn drawn(solver: &mut One, random: &mut impl FnMut() -> u64) -> (Vec<u64>, Option<Vec<usize>>) {
    let variables = solver.model().variables().len();
    let blocks = solver.model().blocks();
    let values = vec![Value::Random; variables];
    let enabled = vec![true; blocks];
    let request = Request {
        values: &values,
        enabled: &enabled,
    };
    let solution = solver.solve(request, random).expect("a solution");
    let solution = solution.expect("there are solutions");
    let constraints = solution
        .approximate
        .map(|list| list.iter().map(|each| each.constraint.index()).collect());
    let values = solution.values.to_vec();
    assert!(solver.model().accepts(&values), "{values:?}");
    (values, constraints)
}

#[test]
fn a_call_that_falls_back_is_near_uniform_and_names_the_constraint() {
    let mut m = ModelBuilder::new();
    band(&mut m);
    let mut solver = One::new(m.finish());
    let mut random = seeded(1);
    let mut counts = [0u32; 4];
    for _ in 0..200 {
        let (values, constraints) = drawn(&mut solver, &mut random);
        assert_eq!(constraints, Some(vec![0]));
        counts[values[1].wrapping_sub(values[0]) as u32 as usize - 1] += 1;
    }
    // 50 each with a standard deviation of about 6.
    assert!(
        counts.iter().all(|&count| (25..=75).contains(&count)),
        "{counts:?}"
    );
}

#[test]
fn the_same_words_give_the_same_values_from_any_solver() {
    let mut m = ModelBuilder::new();
    band(&mut m);
    let model = m.finish();
    let mut other = ModelBuilder::new();
    let x = other.variable(width(8)).expr();
    let y = other.variable(width(8)).expr();
    let less = other.less(x, y);
    require(&mut other, less);
    let other = other.finish();

    let mut first = Solver::new();
    let ids = [first.add(model.clone()), first.add(other.clone())];
    let mut second = Solver::new();
    let swapped = [second.add(other), second.add(model)];
    let call = |solver: &mut Solver, id, random: &mut dyn FnMut() -> u64| {
        let part = Part {
            model: id,
            values: &[Value::Random; 2],
            enabled: &[true],
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        };
        let solution = solver.solve(&[part], &mut || random()).expect("a solution");
        solution.expect("there are solutions").values.to_vec()
    };
    let (mut one, mut two) = (seeded(3), seeded(3));
    // The other model in between, which changes nothing of the first.
    call(&mut second, swapped[0], &mut seeded(9));
    for _ in 0..5 {
        let drawn = call(&mut first, ids[0], &mut one);
        assert_eq!(call(&mut second, swapped[1], &mut two), drawn);
    }
}

/// `x != 0 && (x & (x - 1)) == 0` at 32 bits with few units for everything but the
/// final search: one value in 2^27 is a solution, which only backing up finds.
#[test]
fn the_final_search_finds_what_guided_draws_miss() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(32)).expr();
    let zero = m.constant(width(32), 0);
    let one = m.constant(width(32), 1);
    let below = m.subtract(x, one);
    let and = m.and(x, below);
    let power = m.equal(and, zero);
    require(&mut m, power);
    let set = m.not_equal(x, zero);
    require(&mut m, set);
    let problem = OneGroup::new(m.finish());
    let mut scratch = Scratch::new(&problem.model);
    let mut stuck = problem.stuck(&mut scratch);
    let mut stream = SplitMix64(1);
    let mut choose = Uniform::new(&mut stream);
    let mut solution = vec![0];
    let mut budget = Budget::new(GUIDED_LIMIT);
    let found = guided::draw(&mut stuck, 16, &mut budget, &mut choose, &mut solution);
    assert!(!found, "guided draws find {solution:?}");
    let mut values = std::collections::BTreeSet::new();
    for _ in 0..20 {
        assert_eq!(
            search::search(&mut stuck, None, &mut choose, &mut solution),
            Some(true)
        );
        assert!(problem.model.accepts(&solution), "{solution:?}");
        values.insert(solution[0]);
    }
    assert!(values.len() > 1, "{values:?}");
}

/// `x * y % 100 == 14` at 16 bits: the search decides `x` first, and a multiple of 4
/// has no `y`, which narrowing does not see before `y` has a value. Going through
/// every `y` takes some millions of units, a solution from another `x` far fewer.
#[test]
fn the_final_search_leaves_a_value_that_leads_nowhere() {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(width(16)).expr());
    let product = m.multiply(x, y);
    let hundred = m.constant(width(16), 100);
    let rest = m.remainder_unsigned(product, hundred);
    let fourteen = m.constant(width(16), 14);
    let equal = m.equal(rest, fourteen);
    require(&mut m, equal);
    let problem = OneGroup::new(m.finish());
    let mut scratch = Scratch::new(&problem.model);
    let mut stuck = problem.stuck(&mut scratch);
    let mut solution = vec![0; 2];
    for seed in 0..20 {
        let mut stream = SplitMix64(seed);
        let mut choose = Uniform::new(&mut stream);
        let spent = units_spent(|| {
            assert_eq!(
                search::search(&mut stuck, None, &mut choose, &mut solution),
                Some(true)
            );
        });
        assert!(problem.model.accepts(&solution), "{solution:?}");
        assert!(spent < 1_000_000, "seed {seed}: {spent} units");
    }
}

/// `x * x == 3` has no solution, as no square is 3 modulo 4, which neither narrowing
/// nor splitting proves at this width. The final search goes through everything.
#[test]
fn the_final_search_proves_that_there_is_no_solution() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(12)).expr();
    let square = m.multiply(x, x);
    let three = m.constant(width(12), 3);
    let equal = m.equal(square, three);
    require(&mut m, equal);
    let mut solver = One::new(m.finish());
    let request = Request {
        values: &[Value::Random],
        enabled: &[true],
    };
    let result = solver.solve(request, &mut seeded(1));
    assert!(matches!(result, Ok(None)), "{result:?}");
}

/// The constraints of an approximate result are named by part and number, and only
/// those of the groups that the fallback drew.
#[test]
fn an_approximate_result_names_the_constraints_by_part() {
    let mut m = ModelBuilder::new();
    let z = m.variable(width(4)).expr();
    let nine = m.constant(width(4), 9);
    let below = m.less(z, nine);
    require(&mut m, below);
    let easy = m.finish();
    let mut m = ModelBuilder::new();
    band(&mut m);
    let hard = m.finish();

    let mut solver = Solver::new();
    let ids = [solver.add(easy), solver.add(hard)];
    let parts = [
        Part {
            model: ids[0],
            values: &[Value::Random],
            enabled: &[true],
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        },
        Part {
            model: ids[1],
            values: &[Value::Random; 2],
            enabled: &[true],
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        },
    ];
    let solution = solver.solve(&parts, &mut seeded(1)).expect("a solution");
    let expected = PartConstraint {
        part: 1,
        constraint: ConstraintId(0),
    };
    let approximate = solution.expect("there are solutions").approximate;
    assert_eq!(approximate, Some(&[expected][..]));
}

/// The list leads with the constraint that the tries of the plan miss: `z == a + c`
/// is computed by them and never missed, although independent values almost never
/// satisfy it.
#[test]
fn a_computed_equality_does_not_lead_the_list() {
    let mut m = ModelBuilder::new();
    let [a, _] = band(&mut m);
    let c = m.variable(width(32)).expr();
    let z = m.variable(width(32)).expr();
    let sum = m.add(a, c);
    let equal = m.equal(z, sum);
    require(&mut m, equal);
    let mut solver = One::new(m.finish());
    let mut random = seeded(1);
    let (_, constraints) = drawn(&mut solver, &mut random);
    assert_eq!(constraints, Some(vec![0, 1]));
}

/// `((a ^ b) & 7) == 5`, which fails 7 tries of 8 and is checked before `b - a < 8`,
/// which fails nearly all: the second is named first. With a flag the group is split,
/// and a box can decide the flag.
#[test]
fn a_try_counts_against_every_constraint_it_fails() {
    for flag in [false, true] {
        let mut m = ModelBuilder::new();
        let [a, b] = [(); 2].map(|()| m.variable(width(32)).expr());
        let differ = m.xor(a, b);
        let seven = m.constant(width(32), 7);
        let low = m.and(differ, seven);
        let five = m.constant(width(32), 5);
        let equal = m.equal(low, five);
        require(&mut m, equal);
        let apart = m.subtract(b, a);
        let eight = m.constant(width(32), 8);
        let near = m.less(apart, eight);
        require(&mut m, near);
        let mut expected = vec![1, 0];
        if flag {
            let set = m.variable(width(1)).expr();
            let thousand = m.constant(width(32), 1000);
            let under = m.less(a, thousand);
            let implied = m.implies(set, under);
            require(&mut m, implied);
            expected.push(2);
        }
        let mut solver = One::new(m.finish());
        let (_, constraints) = drawn(&mut solver, &mut seeded(1));
        assert_eq!(constraints, Some(expected), "with a flag: {flag}");
    }
}

/// `z == x + x` with `z < 16`: the tries compute `z`, mostly outside what `z < 16`
/// leaves of it, and miss at the equality that computes it.
#[test]
fn a_computed_value_outside_its_set_is_a_miss_of_its_equality() {
    let mut m = ModelBuilder::new();
    let [x, z] = [(); 2].map(|()| m.variable(width(32)).expr());
    let double = m.add(x, x);
    let equal = m.equal(z, double);
    require(&mut m, equal);
    let sixteen = m.constant(width(32), 16);
    let small = m.less(z, sixteen);
    require(&mut m, small);
    let problem = OneGroup::new(m.finish());
    let plan = Plan::new(&problem.model, &problem.sets.state, &problem.sets.groups[0]);
    let plan = GroupPlan::Plain(plan.expect("there are values"));
    let mut stream = SplitMix64(1);
    let mut choose = Uniform::new(&mut stream);
    let mut buffer = vec![None; problem.model.nodes().len()];
    let mut scratch = Scratch::new(&problem.model);
    let mut stuck = problem.stuck(&mut scratch);
    let constraints = stuck.by_misses(&plan, &mut buffer, &mut choose, &mut [0, 0]);
    let constraints = constraints.expect("no try hits");
    let numbers: Vec<usize> = constraints.iter().map(|id| id.index()).collect();
    assert_eq!(numbers, [0, 1]);
}

/// Three groups of one component, the middle one hard: the others have the limit of
/// exact draws, so they neither fall back nor are named, and stay uniform.
#[test]
fn groups_beside_a_group_that_falls_back_are_drawn_exactly() {
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(width(2)).expr());
    let first = m.less(a, b);
    require(&mut m, first);
    let [c, d] = band(&mut m);
    let [e, f] = [(); 2].map(|()| m.variable(width(2)).expr());
    let last = m.less(e, f);
    require(&mut m, last);
    // Always true, which narrowing finds: one component of three groups.
    for (low, other) in [(a, c), (e, d)] {
        let three = m.constant(width(2), 3);
        let small = m.less_equal(low, three);
        let none = m.constant(width(32), 0);
        let zero = m.equal(other, none);
        let link = m.logical_or(small, zero);
        require(&mut m, link);
    }
    let model = m.finish();
    // Also with limits so small that the small groups get little from them.
    for divisor in [1, 100] {
        with_limits_divided(divisor, || {
            let mut solver = One::new(model.clone());
            let mut random = seeded(1);
            let mut counts: BTreeMap<[u64; 2], [u32; 2]> = BTreeMap::new();
            for _ in 0..600 {
                let (values, constraints) = drawn(&mut solver, &mut random);
                // The band first, then the two links, which read it and are never missed.
                assert_eq!(constraints, Some(vec![1, 3, 4]), "limits / {divisor}");
                counts.entry([values[0], values[1]]).or_default()[0] += 1;
                counts.entry([values[4], values[5]]).or_default()[1] += 1;
            }
            // 100 each with a standard deviation of about 9.
            assert_eq!(counts.len(), 6);
            let near = |count: &u32| (60..=140).contains(count);
            assert!(counts.values().flatten().all(near), "{counts:?}");
        });
    }
}

/// Hard pairs `a < b < a + 5`, each a group of its own, joined into one component by
/// constraints that always hold, or each a component: beyond preparing, which splits
/// each component with its own limit, a call spends the limits once and work in
/// proportion to the pairs, and gives each a value.
#[test]
fn the_work_of_a_call_with_many_hard_groups_is_bounded() {
    for linked in [true, false] {
        let count = 300;
        let mut m = ModelBuilder::new();
        let mut last = None;
        for _ in 0..count {
            let [a, b] = band(&mut m);
            if let Some(before) = last.filter(|_| linked) {
                let none = m.constant(width(32), 0);
                let always = m.less_equal(none, before);
                let zero = m.equal(a, none);
                let link = m.logical_or(always, zero);
                require(&mut m, link);
            }
            last = Some(b);
        }
        let model = m.finish();
        let values = vec![Value::Random; model.variables().len()];
        let enabled = vec![true; model.blocks()];
        let request = Request {
            values: &values,
            enabled: &enabled,
        };
        let preparing = units_spent(|| {
            for component in &Layout::new(&model, request).components {
                prepare(
                    &model,
                    request,
                    component,
                    &Default::default(),
                    &[],
                    &mut Default::default(),
                );
            }
        });
        let mut solver = One::new(model);
        let mut random = seeded(1);
        let spent = units_spent(|| {
            let (_, constraints) = drawn(&mut solver, &mut random);
            assert!(constraints.expect("the tries miss").len() >= count);
        }) - preparing;
        // Far above what the groups take by their sizes, far below a limit for each.
        let limits = DRAW_LIMIT + GUIDED_LIMIT;
        let most = 2 * limits + 3000 * count as u64;
        assert!(spent < most, "linked {linked}: {spent} units");
        assert!(most < count as u64 * DRAW_LIMIT / 10);
    }
}

/// `x[i] <= x.sum()` with a term `a`, which a hard pair reads, at limits of nothing: a
/// call has work that makes progress run to its end and gives values, with a warning.
#[test]
fn a_large_hard_group_gets_values_at_any_limits() {
    let count: u64 = 200;
    let mut m = ModelBuilder::new();
    let [a, _] = band(&mut m);
    let x: Vec<Expr> = (0..count).map(|_| m.variable(width(8)).expr()).collect();
    let wide: Vec<Expr> = x.iter().map(|&e| m.zero_extend(e, width(32))).collect();
    let all: Vec<Expr> = wide.iter().copied().chain([a]).collect();
    let sum = m.sum(width(32), &all);
    for &e in &wide {
        let below = m.less_equal(e, sum);
        require(&mut m, below);
    }
    let mut solver = One::new(m.finish());
    let spent = units_spent(|| {
        with_limits_divided(DRAW_LIMIT, || {
            let (_, constraints) = drawn(&mut solver, &mut seeded(1));
            assert!(constraints.is_some(), "approximate");
        });
    });
    // Far beyond what the limits would pay, and in proportion to the elements squared.
    assert!(
        spent > 10 * GUIDED_LIMIT && spent < 500 * count * count,
        "{spent} units"
    );
}

/// On `x[i] <= x.sum()`, which has no dead ends: the first attempt of a guided draw
/// runs to its end with nothing to spend, and the first way down of the final search
/// to its own although it takes more than a run has: one random word for each halving,
/// and no start over.
#[test]
fn an_attempt_and_a_first_way_down_are_not_cut() {
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..100).map(|_| m.variable(width(8)).expr()).collect();
    let wide: Vec<Expr> = x.iter().map(|&e| m.zero_extend(e, width(32))).collect();
    let sum = m.sum(width(32), &wide);
    for &e in &wide {
        let below = m.less_equal(e, sum);
        require(&mut m, below);
    }
    let problem = OneGroup::new(m.finish());
    let mut scratch = Scratch::new(&problem.model);
    let mut stuck = problem.stuck(&mut scratch);
    let mut stream = SplitMix64(1);
    let mut choose = Uniform::new(&mut stream);
    let mut solution = vec![0; x.len()];
    let mut budget = Budget::new(0);
    assert!(guided::draw(
        &mut stuck,
        16,
        &mut budget,
        &mut choose,
        &mut solution
    ));
    assert!(problem.model.accepts(&solution), "{solution:?}");
    solution.fill(0);
    let mut words = 0;
    let mut counted = || {
        words += 1;
        stream.next()
    };
    let mut choose = Uniform::new(&mut counted);
    let spent = units_spent(|| {
        assert_eq!(
            search::search(&mut stuck, None, &mut choose, &mut solution),
            Some(true)
        );
    });
    assert!(problem.model.accepts(&solution), "{solution:?}");
    assert!(spent > SEARCH_RUN, "{spent} units");
    // A value of 8 bits takes at most 8 halvings.
    assert!(words <= 8 * x.len(), "{words} words");
}

/// `unique` of 100 values from 0 to 112, every eighth pair in order: the final search
/// meets its first dead end early and goes on to get deeper, backing up a little, for
/// many times what a run has. One that is cut while it gets deeper does much of it again.
#[test]
fn a_final_search_that_gets_deeper_is_not_cut() {
    let mut m = ModelBuilder::new();
    let x: Vec<Expr> = (0..100).map(|_| m.variable(width(7)).expr()).collect();
    for &value in &x {
        let listed = m.inside(value, std::slice::from_ref(&(0..=112)));
        require(&mut m, listed);
    }
    let unique = m.unique(&x);
    require(&mut m, unique);
    for pair in x.windows(2).step_by(8) {
        let ordered = m.less(pair[0], pair[1]);
        require(&mut m, ordered);
    }
    let problem = OneGroup::new(m.finish());
    let mut scratch = Scratch::new(&problem.model);
    let mut stuck = problem.stuck(&mut scratch);
    let mut solution = vec![0; x.len()];
    for seed in 1..4 {
        let mut stream = SplitMix64(seed);
        let mut choose = Uniform::new(&mut stream);
        let spent = units_spent(|| {
            assert_eq!(
                search::search(&mut stuck, None, &mut choose, &mut solution),
                Some(true)
            );
        });
        assert!(problem.model.accepts(&solution), "{solution:?}");
        let expected = 10 * SEARCH_RUN..4_000_000;
        assert!(expected.contains(&spent), "seed {seed}: {spent} units");
    }
}

/// Where the exact tries have used up their work and one of the further tries hits,
/// that is the result, as exact as any: with limits that leave one try, a call never
/// comes to a guided draw.
#[test]
fn a_hit_among_the_counted_tries_is_an_exact_result() {
    let mut m = ModelBuilder::new();
    let [a, b] = [(); 2].map(|()| m.variable(width(2)).expr());
    let less = m.less(a, b);
    require(&mut m, less);
    let model = m.finish();
    with_limits_divided(DRAW_LIMIT, || {
        let mut solver = One::new(model.clone());
        let mut random = seeded(1);
        let mut counts: BTreeMap<Vec<u64>, u32> = BTreeMap::new();
        for _ in 0..600 {
            let (values, constraints) = drawn(&mut solver, &mut random);
            assert_eq!(constraints, None);
            *counts.entry(values).or_default() += 1;
        }
        assert_eq!(counts.len(), 6);
        assert!(
            counts.values().all(|&count| (60..=140).contains(&count)),
            "{counts:?}"
        );
    });
}

/// With limits so small that draws often fall back, on random problems: every value
/// is legal and "no solution" is only said where there is none.
#[test]
fn random_problems_at_small_limits_give_solutions_of_the_reference() {
    let mut approximate = 0;
    for divisor in [300, 3000, 30_000] {
        with_limits_divided(divisor, || {
            for number in 0..500 {
                let problem = Problem::generate(number);
                let description = &problem.description;
                let expected = answer(&problem.model, problem.request());
                let mut solver = One::new(problem.model.clone());
                for seed in 0..3 {
                    let mut random = seeded(seed);
                    let result = solver.solve(problem.request(), &mut random);
                    match (result, &expected) {
                        (Err(SolveError::InvalidConstraint { .. }), Answer::Invalid(_)) => {}
                        (Ok(None), Answer::Solutions(solutions)) => {
                            assert!(solutions.is_empty(), "there are solutions\n{description}");
                        }
                        (Ok(Some(solution)), Answer::Solutions(solutions)) => {
                            approximate += u32::from(solution.approximate.is_some());
                            let values = solution.values.to_vec();
                            assert!(solutions.contains(&values), "{values:?}\n{description}");
                        }
                        (result, _) => panic!("{result:?} where {expected:?}\n{description}"),
                    }
                }
            }
        });
    }
    println!("{approximate} approximate results");
    assert!(approximate > 0);
}
