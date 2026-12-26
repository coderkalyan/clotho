// SPDX-License-Identifier: MIT

//! A solver that keeps what it can against one that keeps nothing, call by call.

use std::collections::BTreeMap;
use std::sync::Mutex;

use crate::budget::with_limits_divided;
use crate::join::tests::with_orderings;
use crate::model::{DistItem, DistRange, Model, ModelBuilder, Per};
use crate::reference::{Problem, SplitMix64, for_seeds, require};
use crate::request::{Link, ModelId, Part, Value};
use crate::solver::{SolveError, Solver};
use crate::width::Width;

/// The values and flags of a call of one model.
#[derive(Clone, PartialEq)]
struct Arguments {
    values: Vec<Value>,
    enabled: Vec<bool>,
}

/// What a call did: its result and the number of random words that it took.
type Outcome = (Result<Option<(Vec<u64>, bool)>, SolveError>, u64);

fn call(solver: &mut Solver, parts: &[Part], seed: u64) -> Outcome {
    let mut generator = SplitMix64(seed);
    let mut words = 0;
    let mut random = || {
        words += 1;
        generator.next()
    };
    let result = solver
        .solve(parts, &mut random)
        .map(|solution| solution.map(|solution| (solution.to_vec(), solution.approximate.any())));
    (result, words)
}

/// Arguments that differ from `base` as the calls of one object do over time: now and
/// then in a known value, which takes one of a few values, and rarely in which
/// variables are random and which blocks are enabled.
fn vary(model: &Model, base: &Arguments, random: &mut SplitMix64) -> Arguments {
    let mut arguments = base.clone();
    let widest = |number: usize| model.width(model.variables()[number]).max_value();
    for (number, value) in arguments.values.iter_mut().enumerate() {
        match value {
            Value::Known(known) if random.next().is_multiple_of(4) => {
                *known = (random.next() % 3).min(widest(number));
            }
            _ if random.next().is_multiple_of(40) => {
                *value = match random.next() % 4 {
                    0 => Value::Error,
                    1 => Value::Known(random.next() & widest(number)),
                    _ => Value::Random,
                };
            }
            _ => {}
        }
    }
    for flag in &mut arguments.enabled {
        if random.next().is_multiple_of(30) {
            *flag = !*flag;
        }
    }
    arguments
}

/// How often each kind of result came out.
#[derive(Debug, Default)]
struct Seen(BTreeMap<&'static str, u32>);

impl Seen {
    fn count(&mut self, outcome: &Outcome) {
        let kind = match &outcome.0 {
            Ok(Some((_, false))) => "solved",
            Ok(Some((_, true))) => "approximate",
            Ok(None) => "no solution",
            Err(SolveError::InvalidConstraint { .. }) => "invalid",
            Err(SolveError::CircularOrder { .. }) => "circular",
            Err(SolveError::InvalidDisable { .. }) => "invalid disable",
            Err(SolveError::LimitReached) => "limit",
        };
        *self.0.entry(kind).or_default() += 1;
    }
}

/// Calls three solvers of the same models alike: one that keeps what it can, one that
/// keeps nothing, and one whose limit makes it drop all it has again and again.
struct Solvers([Solver; 3]);

impl Solvers {
    fn new(models: &[&Model]) -> Solvers {
        let mut solvers = [(); 3].map(|()| Solver::new());
        solvers[1].keep_at_most(0);
        solvers[2].keep_at_most(40);
        for solver in &mut solvers {
            for &model in models {
                solver.add(model.clone());
            }
        }
        Solvers(solvers)
    }

    fn call(&mut self, parts: &[Part], seed: u64, seen: &mut Seen, description: &str) {
        let [kept, nothing, little] = &mut self.0;
        let expected = call(nothing, parts, seed);
        assert_eq!(call(kept, parts, seed), expected, "{description}");
        assert_eq!(call(little, parts, seed), expected, "{description}");
        seen.count(&expected);
    }
}

fn part(model: ModelId, arguments: &Arguments) -> Part<'_> {
    Part {
        model,
        values: &arguments.values,
        enabled: &arguments.enabled,
        links: &[],
    }
}

/// The id of the model that a solver was given first, and of the next.
fn id(solver: &Solvers, number: u32) -> ModelId {
    solver.0[0].model_id(number).expect("a model of the solver")
}

#[test]
fn keeping_changes_no_call() {
    let total = Mutex::new(Seen::default());
    for_seeds(0..200, |number| {
        let mut seen = Seen::default();
        // Half of them with soft constraints and `disable soft`.
        let problem = if number % 2 == 0 {
            Problem::generate(number)
        } else {
            Problem::generate_soft(number)
        };
        let model = with_orderings(&problem.model, number);
        let base = Arguments {
            values: problem.values.clone(),
            enabled: problem.enabled.clone(),
        };
        let mut random = SplitMix64(number);
        let mut solvers = Solvers::new(&[&model]);
        let id = id(&solvers, 0);
        // The same variable of the first of two objects and of the second.
        let links = [Link {
            variable: 0,
            part: 0,
            other: 0,
        }];
        let mut earlier = vec![base.clone()];
        for step in 0..40 {
            // Mostly the arguments of an earlier call, so that there is something to
            // find.
            let mut arguments = || {
                if random.next().is_multiple_of(3) {
                    let varied = vary(&model, &base, &mut random);
                    earlier.push(varied.clone());
                    varied
                } else {
                    earlier[(random.next() % earlier.len() as u64) as usize].clone()
                }
            };
            let (first, second) = (arguments(), arguments());
            let description = format!("step {step} of {}", problem.description);
            let seed = random.next() % 8;
            if step % 4 == 3 {
                let linked = Part {
                    links: &links,
                    ..part(id, &second)
                };
                solvers.call(&[part(id, &first), linked], seed, &mut seen, &description);
            } else {
                solvers.call(&[part(id, &first)], seed, &mut seen, &description);
            }
        }
        let mut total = total.lock().expect("no panic with the lock held");
        for (kind, count) in seen.0 {
            *total.0.entry(kind).or_default() += count;
        }
    });
    let seen = total.into_inner().expect("no panic with the lock held");
    println!("{seen:?}");
    for kind in ["solved", "no solution", "invalid", "circular"] {
        assert!(
            seen.0.get(kind).is_some_and(|&count| count > 200),
            "{seen:?}"
        );
    }
}

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

/// `x * x == product` with `product` given: plain draws find a solution within the
/// limit of work about every other time. Beside it, a chain whose narrowing takes work
/// that depends on `start`, so that the number of tries left depends on it.
fn near_the_limit(weights: bool) -> Model {
    let mut m = ModelBuilder::new();
    let product = m.variable(width(19)).expr();
    let start = m.variable(width(8)).expr();
    let x = m.variable(width(19)).expr();
    let times = m.multiply(x, x);
    let equal = m.equal(times, product);
    require(&mut m, equal);
    if weights {
        // Choosing by weight takes work of its own, which runs out too.
        let [low, high] = [1, 2].map(|value| m.constant(width(19), value));
        let item = DistItem {
            range: DistRange::Values { low, high },
            weight: low,
            per: Per::Range,
        };
        let default = DistItem {
            range: DistRange::Default,
            weight: high,
            per: Per::Range,
        };
        let block = m.block();
        m.dist(block, None, x, &[item, default]);
    }
    let mut last = start;
    let one = m.constant(width(8), 1);
    for _ in 0..16 {
        let next = m.variable(width(8)).expr();
        let sum = m.add(last, one);
        let equal = m.equal(next, sum);
        require(&mut m, equal);
        last = next;
    }
    m.finish()
}

/// `a == b * b` with `a` before `b`: the search for completions runs out of work, so
/// that the ordering is given up.
fn ordered_squares() -> Model {
    let mut m = ModelBuilder::new();
    let a = m.variable(width(32));
    let b = m.variable(width(32));
    let square = m.multiply(b.expr(), b.expr());
    let equal = m.equal(square, a.expr());
    let block = m.block();
    m.constraint(block, equal);
    m.solve_before(block, &[a], &[b]);
    m.finish()
}

/// Two factors that multiply to a product of two primes: neither draws nor searches
/// find them, so a call ends at the limit of work.
fn factors() -> Model {
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| {
        let factor = m.variable(width(32)).expr();
        m.zero_extend(factor, width(64))
    });
    let product = m.multiply(x, y);
    let target = m.constant(width(64), 1_073_741_789 * 1_073_741_827);
    let equal = m.equal(product, target);
    require(&mut m, equal);
    m.finish()
}

/// A call that gives up does so at the same try with what is kept.
#[test]
fn keeping_changes_no_call_at_the_limit_of_work() {
    // A tenth of the limits: what a call does where it reaches them does not depend
    // on how large they are.
    let total = Mutex::new(Seen::default());
    // In four parts on their own cores, each with its own solvers.
    for_seeds(0..4, |part_number| {
        with_limits_divided(10, || {
            let near = near_the_limit(false);
            let squares = ordered_squares();
            let near_weighted = near_the_limit(true);
            let factors = factors();
            let mut solvers = Solvers::new(&[&near, &squares, &near_weighted, &factors]);
            let mut seen = Seen::default();
            let count = near.variables().len();
            let enabled = vec![true; near.blocks()];
            let mut random = SplitMix64(part_number + 1);
            for step in 30 * part_number..30 * (part_number + 1) {
                let mut values = vec![Value::Random; count];
                values[0] = Value::Known([1, 12_345, 40_001][step as usize % 3]);
                values[1] = Value::Known(random.next() % 2);
                let part = Part {
                    model: id(&solvers, 0),
                    values: &values,
                    enabled: &enabled,
                    links: &[],
                };
                solvers.call(&[part], random.next() % 64, &mut seen, "near the limit");
                if step % 4 == 1 {
                    let enabled = vec![true; near_weighted.blocks()];
                    let part = Part {
                        model: id(&solvers, 2),
                        values: &values,
                        enabled: &enabled,
                        links: &[],
                    };
                    solvers.call(&[part], random.next() % 64, &mut seen, "weighted");
                }
                if step % 4 == 0 {
                    let part = Part {
                        model: id(&solvers, 1),
                        values: &[Value::Random; 2],
                        enabled: &[true],
                        links: &[],
                    };
                    solvers.call(&[part], random.next() % 8, &mut seen, "squares");
                }
                if step % 20 == 0 {
                    let part = Part {
                        model: id(&solvers, 3),
                        values: &[Value::Random; 2],
                        enabled: &[true],
                        links: &[],
                    };
                    solvers.call(&[part], random.next() % 8, &mut seen, "factors");
                }
            }
            let mut total = total.lock().expect("no panic with the lock held");
            for (kind, count) in &seen.0 {
                *total.0.entry(kind).or_default() += count;
            }
        });
    });
    let seen = total.into_inner().expect("no panic with the lock held");
    println!("{seen:?}");
    for kind in ["solved", "approximate", "limit"] {
        assert!(seen.0.get(kind).is_some_and(|&count| count > 5), "{seen:?}");
    }
}

/// `x dist {[0:3] := a, [4:high] :/ b, default :/ c}` under `guard`, and `x < y`, so
/// that weights, a bound and a condition are all read from the call.
fn weighted() -> Model {
    let mut m = ModelBuilder::new();
    let byte = width(8);
    let [a, b, c, high] = [(); 4].map(|()| m.variable(byte).expr());
    let guard = m.variable(Width::BOOLEAN).expr();
    let x = m.variable(byte).expr();
    let y = m.variable(byte).expr();
    let below = m.less(x, y);
    require(&mut m, below);
    let [zero, three, four] = [0, 3, 4].map(|value| m.constant(byte, value));
    let values = |low, high| DistRange::Values { low, high };
    let item = |range, weight, per| DistItem { range, weight, per };
    let items = [
        item(values(zero, three), a, Per::Value),
        item(values(four, high), b, Per::Range),
        item(DistRange::Default, c, Per::Range),
    ];
    let block = m.block();
    m.dist(block, Some(guard), x, &items);
    m.finish()
}

#[test]
fn keeping_changes_no_call_with_weights_that_change() {
    let model = weighted();
    let mut solvers = Solvers::new(&[&model]);
    let mut seen = Seen::default();
    let mut random = SplitMix64(2);
    let enabled = vec![true; model.blocks()];
    let mut values = vec![Value::Random; 7];
    let pool = [0, 1, 2, 200];
    values[..5].fill(Value::Known(1));
    for _ in 0..3000 {
        // One of the values that the call reads changes now and then.
        if random.next().is_multiple_of(2) {
            let at = (random.next() % 5) as usize;
            let range = if at == 4 { 2 } else { 4 };
            values[at] = Value::Known(pool[(random.next() % range) as usize]);
        }
        let part = Part {
            model: id(&solvers, 0),
            values: &values,
            enabled: &enabled,
            links: &[],
        };
        solvers.call(&[part], random.next() % 16, &mut seen, "weights");
    }
    println!("{seen:?}");
    assert!(
        seen.0.get("solved").is_some_and(|&count| count > 1000),
        "{seen:?}"
    );
}

/// `x <= y`, each with a distribution whose weight changes: linked, with a table.
fn linked() -> Model {
    let mut m = ModelBuilder::new();
    let byte = width(8);
    let [a, b] = [(); 2].map(|()| m.variable(byte).expr());
    let [x, y] = [(); 2].map(|()| m.variable(width(3)).expr());
    let below = m.less_equal(x, y);
    require(&mut m, below);
    let [zero, one, seven] = [0, 1, 7].map(|value| m.constant(width(3), value));
    for (expr, weight) in [(x, a), (y, b)] {
        let item = |low, high, weight| DistItem {
            range: DistRange::Values { low, high },
            weight,
            per: Per::Range,
        };
        let items = [item(zero, zero, weight), item(one, seven, a)];
        let block = m.block();
        m.dist(block, None, expr, &items);
    }
    m.finish()
}

#[test]
fn keeping_changes_no_call_with_linked_distributions() {
    let model = linked();
    let mut solvers = Solvers::new(&[&model]);
    let mut seen = Seen::default();
    let mut random = SplitMix64(3);
    let enabled = vec![true; model.blocks()];
    for _ in 0..600 {
        let weight = |word: u64| Value::Known([0, 1, 5][(word % 3) as usize]);
        let values = [
            weight(random.next() >> 8),
            weight(random.next() >> 8),
            Value::Random,
            Value::Random,
        ];
        let part = Part {
            model: id(&solvers, 0),
            values: &values,
            enabled: &enabled,
            links: &[],
        };
        solvers.call(&[part], random.next() % 16, &mut seen, "linked");
    }
    println!("{seen:?}");
    for kind in ["solved", "approximate"] {
        assert!(
            seen.0.get(kind).is_some_and(|&count| count > 50),
            "{seen:?}"
        );
    }
}

/// `x < limit` and a second constraint that does not read `limit`.
fn bounded() -> Model {
    let mut m = ModelBuilder::new();
    let limit = m.variable(width(32)).expr();
    let x = m.variable(width(32)).expr();
    let y = m.variable(width(8)).expr();
    let below = m.less(x, limit);
    require(&mut m, below);
    let hundred = m.constant(width(8), 100);
    let small = m.less(y, hundred);
    require(&mut m, small);
    m.finish()
}

#[test]
fn a_value_is_kept_when_it_comes_again() {
    let mut solver = Solver::new();
    let id = solver.add(bounded());
    let mut size_after = |limit: u64| {
        let part = Part {
            model: id,
            values: &[Value::Known(limit), Value::Random, Value::Random],
            enabled: &[true, true],
            links: &[],
        };
        call(&mut solver, &[part], limit).0.expect("solved");
        solver.kept_size()
    };
    // What the last call prepared is held, and counts, until the value comes again and
    // it is kept.
    let first = size_after(1000);
    assert_eq!(size_after(1000), first);
    assert_eq!(size_after(1000), first);
    // A value that is new in every call is not kept: only what the last one prepared is
    // held, and the keys that are remembered, of which there are only so many.
    let held = size_after(2000);
    assert!(held > first && held - first < first, "{first} {held}");
    let remembered = held..held + 150;
    for limit in 2001..12_000 {
        let size = size_after(limit);
        assert!(remembered.contains(&size), "{size} {remembered:?}");
    }
    assert!(remembered.contains(&size_after(1000)));
    // Only the component that reads the value is made again for another one.
    let third = (size_after(3), size_after(3)).1;
    assert!(third - size_after(1000) < held - first + 2, "{third}");
}

#[test]
fn what_is_kept_stays_within_the_limit() {
    let mut solver = Solver::new();
    let id = solver.add(bounded());
    solver.keep_at_most(100);
    let mut largest = 0;
    for call_number in 0..4000u64 {
        // Each value twice, so that each is kept.
        let part = Part {
            model: id,
            values: &[
                Value::Known(1000 + call_number / 2),
                Value::Random,
                Value::Random,
            ],
            enabled: &[true, true],
            links: &[],
        };
        call(&mut solver, &[part], call_number).0.expect("solved");
        largest = largest.max(solver.kept_size());
        assert_eq!(solver.kept_size(), solver.recounted_size());
    }
    assert!((100..150).contains(&largest), "{largest}");
}

/// More layouts than are kept of one model, in turn: what a new one replaces no longer
/// counts.
#[test]
fn replaced_layouts_leave_the_count() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let limit = m.variable(width(8)).expr();
    let below = m.less(x, limit);
    for _ in 0..4 {
        let block = m.block();
        m.constraint(block, below);
    }
    let mut solver = Solver::new();
    let id = solver.add(m.finish());
    let mut largest = 0;
    for number in 0..1000u64 {
        let enabled: [bool; 4] = std::array::from_fn(|bit| ((number % 9) >> bit) & 1 == 0);
        // New values, a value twice and values in turn.
        let limit = 1 + [number % 200, number / 2 % 200, number % 3][(number % 7 % 3) as usize];
        let part = Part {
            model: id,
            values: &[Value::Random, Value::Known(limit)],
            enabled: &enabled,
            links: &[],
        };
        call(&mut solver, &[part], number).0.expect("solved");
        assert_eq!(solver.kept_size(), solver.recounted_size(), "call {number}");
        largest = largest.max(solver.kept_size());
    }
    assert!(largest < 2000, "{largest}");
}

/// The step after a value of a distribution is kept the first time a call takes the
/// value: `y % 4 dist {0 := 1, [1:3] :/ 2}` and `x < y`, so that further steps follow
/// the value.
#[test]
fn keeping_the_step_after_a_value_changes_no_call() {
    let mut m = ModelBuilder::new();
    let byte = width(8);
    let [x, y] = [(); 2].map(|()| m.variable(byte).expr());
    let below = m.less(x, y);
    require(&mut m, below);
    let [zero, one, two, three, four] = [0, 1, 2, 3, 4].map(|value| m.constant(byte, value));
    let remainder = m.remainder_unsigned(y, four);
    let item = |low, high, weight, per| DistItem {
        range: DistRange::Values { low, high },
        weight,
        per,
    };
    let items = [
        item(zero, zero, one, Per::Value),
        item(one, three, two, Per::Range),
    ];
    let block = m.block();
    m.dist(block, None, remainder, &items);
    let model = m.finish();
    let mut solvers = Solvers::new(&[&model]);
    let mut seen = Seen::default();
    let enabled = vec![true; model.blocks()];
    let values = [Value::Random; 2];
    for seed in 0..500 {
        let part = Part {
            model: id(&solvers, 0),
            values: &values,
            enabled: &enabled,
            links: &[],
        };
        solvers.call(&[part], seed, &mut seen, "a value");
    }
    assert_eq!(seen.0.get("solved"), Some(&500), "{seen:?}");
}
