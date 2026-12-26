// SPDX-License-Identifier: MIT

//! What a caller says about a model in one call.
//!
//! A language decides per call which variables are random (18.8, 18.11) and which
//! constraints are in force (18.9), so neither is part of the [`Model`](crate::Model).

/// What a call says about one variable.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Value {
    /// The solver chooses it.
    Random,
    /// It has this value in this call, which has to fit the width of the variable.
    Known(u64),
    /// Evaluating it failed: a null handle, an index out of range, an x or z bit
    /// (18.3, 18.5.12).
    Error,
}

/// One call's values for a model.
///
/// Solving panics if a slice has the wrong length or a known value does not fit its
/// width.
#[derive(Clone, Copy, Debug)]
pub struct Request<'a> {
    /// One per variable, in the order the variables were made.
    pub values: &'a [Value],
    /// One per constraint, in the order of [`ConstraintId::index`](crate::ConstraintId::index):
    /// whether it is in force (18.9).
    pub enabled: &'a [bool],
}
