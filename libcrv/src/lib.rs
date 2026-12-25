// SPDX-License-Identifier: MIT

//! Random values that satisfy constraints, with the distribution IEEE 1800-2023
//! clause 18 requires.
//!
//! A problem is a [`Model`]: variables and Boolean constraints over them, made with
//! a [`ModelBuilder`].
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
//! m.constraint(c1);
//! let c2 = m.less_equal(len, max_len);
//! m.constraint(c2);
//!
//! let model = m.finish()?;
//! assert!(model.accepts(&[/* len */ 3, /* kind */ 0, /* max_len */ 10]));
//! assert!(!model.accepts(&[5, 0, 10]));
//! # Ok::<(), crv::ModelError>(())
//! ```

mod evaluate;
mod model;
#[cfg_attr(not(test), expect(dead_code, reason = "used by drawing"))]
mod narrow;
#[cfg(test)]
mod reference;
mod request;
#[cfg_attr(not(test), expect(dead_code, reason = "used by drawing"))]
mod rules;
#[cfg_attr(not(test), expect(dead_code, reason = "used by drawing"))]
mod set;
#[cfg_attr(not(test), expect(dead_code, reason = "used by drawing"))]
mod settle;
mod width;

pub use model::{ConstraintId, Expr, Model, ModelBuilder, ModelError, OperandError, Variable};
pub use request::{Request, Value};
pub use width::Width;
