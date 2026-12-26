// SPDX-License-Identifier: MIT

//! What a solver allocates and holds. It is here rather than in `crv`, which has no
//! unsafe code, as counting takes a global allocator.

use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering};

use crv::{Link, Model, ModelBuilder, Part, Solver, Value, Width};

static ALLOCATIONS: AtomicUsize = AtomicUsize::new(0);
static HELD: AtomicUsize = AtomicUsize::new(0);
static MOST_HELD: AtomicUsize = AtomicUsize::new(0);

struct Counting;

// SAFETY: every method passes its arguments to `System` as they are.
unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        ALLOCATIONS.fetch_add(1, Ordering::Relaxed);
        let held = HELD.fetch_add(layout.size(), Ordering::Relaxed) + layout.size();
        MOST_HELD.fetch_max(held, Ordering::Relaxed);
        // SAFETY: the caller's guarantee.
        unsafe { System.alloc(layout) }
    }

    unsafe fn dealloc(&self, pointer: *mut u8, layout: Layout) {
        HELD.fetch_sub(layout.size(), Ordering::Relaxed);
        // SAFETY: the caller's guarantee.
        unsafe { System.dealloc(pointer, layout) }
    }
}

#[global_allocator]
static ALLOCATOR: Counting = Counting;

/// `count` random variables below a given limit, each a component of its own.
fn below_a_limit(count: usize) -> Model {
    let width = Width::new(32).expect("a width");
    let mut m = ModelBuilder::new();
    let limit = m.variable(width).expr();
    let block = m.block();
    for _ in 0..count {
        let next = m.variable(width).expr();
        let below = m.less(next, limit);
        m.constraint(block, below);
    }
    m.finish()
}

fn solve(solver: &mut Solver, parts: &[Part], random: &mut u64) {
    let mut next = || {
        *random ^= *random << 13;
        *random ^= *random >> 7;
        *random ^= *random << 17;
        *random
    };
    solver.solve(parts, &mut next).expect("no error");
}

/// A constant state and one that takes two values in turn, for many more components
/// than one table of remembered keys could tell apart.
fn a_hit_of_many_components_allocates_nothing() {
    for values_in_turn in [1, 2] {
        let mut solver = Solver::new();
        let id = solver.add(below_a_limit(1000));
        let mut values = vec![Value::Random; 1001];
        let mut random = 1;
        let mut call = |number: u64| {
            values[0] = Value::Known(1000 + 1000 * (number % values_in_turn));
            let part = Part {
                model: id,
                values: &values,
                enabled: &[true],
                links: &[],
            };
            solve(&mut solver, &[part], &mut random);
        };
        (0..2 * values_in_turn).for_each(&mut call);
        let before = ALLOCATIONS.load(Ordering::Relaxed);
        (0..20).for_each(&mut call);
        let made = ALLOCATIONS.load(Ordering::Relaxed) - before;
        assert_eq!(made, 0, "{values_in_turn} values");
    }
}

/// The most that is held beyond what is held now while `calls` runs.
fn most_held(calls: impl FnOnce()) -> usize {
    let start = HELD.load(Ordering::Relaxed);
    MOST_HELD.store(start, Ordering::Relaxed);
    calls();
    MOST_HELD.load(Ordering::Relaxed) - start
}

/// A join copies the lists of its models, as the ranges of an `inside`: with other
/// links in each call, so that each call makes one.
fn joins_stay_within_the_bound() {
    let width = Width::new(32).expect("a width");
    let mut m = ModelBuilder::new();
    let variables: Vec<_> = (0..24).map(|_| m.variable(width).expr()).collect();
    let ranges: Vec<_> = (0..4000).map(|at| 10 * at..=10 * at + 1).collect();
    let inside = m.inside(variables[0], &ranges);
    let block = m.block();
    m.constraint(block, inside);
    let mut solver = Solver::new();
    let id = solver.add(m.finish());
    let values = [Value::Random; 24];
    let mut random = 1;
    let most = most_held(|| {
        for number in 0..1500usize {
            let links = [(0, number % 24), (1, number / 24 % 24), (2, number / 576)];
            let links = links.map(|(variable, other)| Link {
                variable,
                part: 0,
                other,
            });
            let part = |links| Part {
                model: id,
                values: &values,
                enabled: &[false],
                links,
            };
            solve(&mut solver, &[part(&[]), part(&links)], &mut random);
        }
    });
    assert!(most < 80 << 20, "{most} bytes for joins");
}

/// Every component holds what the last call that it did not keep prepared: many models
/// with a chain and 8 sets of enabled blocks each, and a new value in every call.
fn what_is_not_kept_stays_within_the_bound() {
    let width = Width::new(32).expect("a width");
    let mut m = ModelBuilder::new();
    let step = m.variable(width).expr();
    let mut last = m.variable(width).expr();
    for _ in 0..40 {
        let next = m.variable(width).expr();
        let sum = m.add(last, step);
        let equal = m.equal(next, sum);
        let block = m.block();
        m.constraint(block, equal);
        last = next;
    }
    let chain = m.finish();
    let mut solver = Solver::new();
    let ids: Vec<_> = (0..1000).map(|_| solver.add(chain.clone())).collect();
    let mut values = vec![Value::Random; 42];
    let mut enabled = [true; 40];
    let mut random = 1;
    let most = most_held(|| {
        for number in 0..8000usize {
            values[0] = Value::Known(number as u64);
            for (bit, flag) in enabled.iter_mut().take(3).enumerate() {
                *flag = ((number / 1000) >> bit) & 1 == 0;
            }
            let part = Part {
                model: ids[number % 1000],
                values: &values,
                enabled: &enabled,
                links: &[],
            };
            solve(&mut solver, &[part], &mut random);
        }
    });
    assert!(most < 80 << 20, "{most} bytes for what is not kept");
}

/// One test, so that no other one allocates while it counts.
#[test]
fn a_hit_allocates_nothing_and_what_is_kept_is_bounded() {
    let mut solver = Solver::new();
    let id = solver.add(below_a_limit(10));
    let mut values = vec![Value::Random; 11];
    let mut random = 1;
    let mut call = |solver: &mut Solver, limit: u64, random: &mut u64| {
        values[0] = Value::Known(limit);
        let part = Part {
            model: id,
            values: &values,
            enabled: &[true],
            links: &[],
        };
        solve(solver, &[part], random);
    };
    for limit in [1000, 2000, 1000, 2000, 1000] {
        call(&mut solver, limit, &mut random);
    }
    let before = ALLOCATIONS.load(Ordering::Relaxed);
    for number in 0..100 {
        call(&mut solver, 1000 + 1000 * (number % 2), &mut random);
    }
    assert_eq!(ALLOCATIONS.load(Ordering::Relaxed), before);

    // Each value twice, so that each is kept, many more than the bound has room for.
    let start = HELD.load(Ordering::Relaxed);
    MOST_HELD.store(start, Ordering::Relaxed);
    for number in 0..200_000 {
        call(&mut solver, 10_000 + number / 2, &mut random);
    }
    let most = MOST_HELD.load(Ordering::Relaxed) - start;
    println!("at most {} MB held", most >> 20);
    assert!(most < 100 << 20, "{most} bytes");

    a_hit_of_many_components_allocates_nothing();
    joins_stay_within_the_bound();
    what_is_not_kept_stays_within_the_bound();
}
