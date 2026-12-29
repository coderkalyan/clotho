// SPDX-License-Identifier: MIT

//! What a caller says about models in one call.
//!
//! A language decides per call which variables are random (18.8, 18.11), which
//! constraints are in force (18.9) and which models are solved together (18.7), so
//! none of this is part of a [`Model`](crate::Model).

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

/// A model that a [`Solver`](crate::Solver) has been given.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct ModelId(pub(crate) usize);

impl ModelId {
    /// The number of the model, from 0 in the order the solver was given them.
    /// [`Solver::model_id`](crate::Solver::model_id) is the inverse.
    pub fn index(self) -> usize {
        self.0
    }
}

/// One of the models that a call solves together, with the call's values for it.
///
/// Solving panics if a slice has the wrong length, a known value does not fit its
/// width, or a link is not as [`Link`] requires. The value of a linked variable is
/// ignored.
#[derive(Clone, Copy, Debug)]
pub struct Part<'a> {
    /// The model, of the solver that is called.
    pub model: ModelId,
    /// One per variable, in the order the variables were made.
    pub values: &'a [Value],
    /// One per block, in the order of [`BlockId::index`](crate::BlockId::index):
    /// whether its constraints are in force (18.9).
    pub enabled: &'a [bool],
    /// The variables that are the same as variables of earlier parts, or as earlier
    /// variables of this one, at most one link for each, in ascending order of
    /// [`Link::variable`].
    pub links: &'a [Link],
}

/// Makes a variable of a part the same as one before it in the call: of an earlier
/// part, as an inline constraint refers to a variable of the object (18.7), or of the
/// same part, as two handles can turn out to refer to one object (18.5.8). Both have
/// the same width.
///
/// The two are one variable: the constraints and the declared values of both apply to
/// it, its value in the call is that of the one before, and what the values say about
/// the linked one is ignored.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Link {
    /// The number of the variable in the part that has the link.
    pub variable: usize,
    /// The number of the part in the call, from 0: an earlier one, or that of the link
    /// itself, with `other` below `variable`.
    pub part: usize,
    /// The number of the variable in that part.
    pub other: usize,
}

/// One call's values for one model.
#[derive(Clone, Copy, Debug)]
pub(crate) struct Request<'a> {
    /// As [`Part::values`].
    pub values: &'a [Value],
    /// As [`Part::enabled`].
    pub enabled: &'a [bool],
}

impl Request<'_> {
    /// Writes into `solution` the value of each known variable, and 0 for the others.
    pub(crate) fn write_known(&self, solution: &mut Vec<u64>) {
        solution.clear();
        solution.extend(self.values.iter().map(|&value| match value {
            Value::Known(value) => value,
            // Drawing writes the random ones.
            Value::Random | Value::Error => 0,
        }));
    }
}
