// SPDX-License-Identifier: MIT

//! Random values that satisfy constraints, with the distribution IEEE 1800-2023
//! clause 18 requires.
//!
//! A problem is a [`Model`]: variables and Boolean constraints over them, in blocks,
//! made with a [`ModelBuilder`]. [`Model::to_bytes`] stores one for another program to read.
//!
//! ```
//! use crv::{ModelBuilder, Width};
//!
//! // rand bit [7:0] len;  rand bit [1:0] kind;  bit [7:0] max_len;
//! // constraint c { kind == 0 -> len < 4;  len <= max_len; }
//! let byte = Width::new(8).unwrap();
//! let mut m = ModelBuilder::new();
//! let len = m.variable(byte).expr();
//! let kind = m.variable(Width::new(2).unwrap()).expr();
//! let max_len = m.variable(byte).expr();
//!
//! let zero = m.constant(Width::new(2).unwrap(), 0);
//! let four = m.constant(byte, 4);
//! let is_zero = m.equal(kind, zero);
//! let short = m.less(len, four);
//! let c1 = m.implies(is_zero, short);
//! let c = m.block();
//! m.constraint(c, c1);
//! let c2 = m.less_equal(len, max_len);
//! m.constraint(c, c2);
//!
//! let model = m.finish();
//! assert!(model.accepts(&[/* len */ 3, /* kind */ 0, /* max_len */ 10]));
//! assert!(!model.accepts(&[5, 0, 10]));
//! ```
//!
//! A [`Solver`] owns models and draws the values of one call, all solutions equally
//! likely. Where that takes more than a fixed amount of work, it gives a solution
//! that is legal but only roughly as likely as the others, or less than that, and
//! says so. Here `len` and `kind` are random and `max_len` is given:
//!
//! ```
//! # use crv::{ModelBuilder, Width};
//! use crv::{Part, Solver, Value};
//!
//! # let byte = Width::new(8).unwrap();
//! # let mut m = ModelBuilder::new();
//! # let len = m.variable(byte).expr();
//! # let kind = m.variable(Width::new(2).unwrap()).expr();
//! # let max_len = m.variable(byte).expr();
//! # let zero = m.constant(Width::new(2).unwrap(), 0);
//! # let four = m.constant(byte, 4);
//! # let is_zero = m.equal(kind, zero);
//! # let short = m.less(len, four);
//! # let c1 = m.implies(is_zero, short);
//! # let c = m.block();
//! # m.constraint(c, c1);
//! # let c2 = m.less_equal(len, max_len);
//! # m.constraint(c, c2);
//! # let model = m.finish();
//! // The model of the first example.
//! let mut solver = Solver::new();
//! let id = solver.add(model);
//!
//! // SplitMix64; any source of uniform 64-bit words does.
//! let mut state = 1u64;
//! let mut random = move || {
//!     state = state.wrapping_add(0x9e37_79b9_7f4a_7c15);
//!     let mixed = (state ^ (state >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
//!     let mixed = (mixed ^ (mixed >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
//!     mixed ^ (mixed >> 31)
//! };
//!
//! let part = Part {
//!     model: id,
//!     values: &[Value::Random, Value::Random, Value::Known(10)],
//!     enabled: &[true],
//!     links: &[],
//!     priority: &[],
//!     member: None,
//!     borrowed: &[],
//! };
//! let solution = solver.solve(&[part], &mut random)?.expect("there are solutions");
//! // `Some` if the solver ran out of the work of exact draws.
//! assert_eq!(solution.approximate, None);
//! let values = solution.values.to_vec();
//! assert_eq!(values[2], 10);
//! assert!(solver.model(id).accepts(&values));
//! # Ok::<(), Box<dyn std::error::Error>>(())
//! ```
//!
//! A call can solve several models together, a [`Part`] for each, in which a variable
//! can be one of an earlier part or an earlier one of its own ([`Link`]): the constraints of `randomize() with`
//! are a model of their own.
//!
//! What a constraint does with all elements of an array, however many the call has, is a
//! [list](ModelBuilder::list) of its model. A part for each element, of a model whose
//! [output](ModelBuilder::output) is what the element contributes, is a
//! [member](Part::member) of the list, and joining the parts replaces the list by the
//! operators above on those outputs.

mod budget;
mod bytes;
mod call;
mod dist;
mod evaluate;
mod fallback;
mod join;
mod kept;
mod model;
mod narrow;
mod order;
mod plan;
mod prepare;
mod random;
#[cfg(test)]
mod reference;
mod request;
mod rules;
mod set;
mod settle;
mod soft;
mod solver;
mod steps;
mod width;

pub use call::{Call, CallPart};
pub use model::{
    BlockId, ConstraintId, DistItem, Expr, List, ListOperation, Model, ModelBuilder, Variable,
};
pub use random::RandomSource;
pub use request::{Borrowed, Cause, Link, Member, ModelId, Part, Value};
pub use soft::SoftOutcome;
pub use solver::{PartConstraint, Reached, SoftResult, Solution, SolveError, Solver};
pub use width::Width;
