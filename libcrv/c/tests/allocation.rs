// SPDX-License-Identifier: MIT

//! What a solver allocates and holds. It is here rather than in `crv`, which has no
//! unsafe code, as counting takes a global allocator.

use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering};

use crv::{Model, ModelBuilder, Part, Solver, Value, Width};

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

/// Ten random variables below a given limit.
fn below_a_limit() -> Model {
    let width = Width::new(32).expect("a width");
    let mut m = ModelBuilder::new();
    let limit = m.variable(width).expr();
    let block = m.block();
    for _ in 0..10 {
        let next = m.variable(width).expr();
        let below = m.less(next, limit);
        m.constraint(block, below);
    }
    m.finish().expect("a model")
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

/// One test, so that no other one allocates while it counts.
#[test]
fn a_hit_allocates_nothing_and_what_is_kept_is_bounded() {
    let mut solver = Solver::new();
    let id = solver.add(below_a_limit());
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
}
