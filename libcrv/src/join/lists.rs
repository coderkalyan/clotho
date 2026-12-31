// SPDX-License-Identifier: MIT

//! What joining the parts of a call puts for a list: the operators of a model on the
//! outputs of the list's members.

use crate::model::{Expr, ListOperation, ModelBuilder};
use crate::request::Value;
use crate::width::Width;

impl ModelBuilder {
    /// What a list of `operation` with these operands is where it is there, `members`
    /// having the outputs of each of its members. `states` has the value of each
    /// expression here that `Contains` takes as known, and may be shorter or empty.
    pub(super) fn expand(
        &mut self,
        operation: ListOperation,
        width: Width,
        operands: &[Expr],
        members: &[Vec<Expr>],
        states: &[Value],
    ) -> Expr {
        let values: Vec<Expr> = members.iter().map(|outputs| outputs[0]).collect();
        match operation {
            ListOperation::Sum => self.sum(width, &values),
            ListOperation::Product => self.fold(values, Self::multiply, width, 1),
            ListOperation::And => self.fold(values, Self::and, width, width.max_value()),
            ListOperation::Or => self.fold(values, Self::or, width, 0),
            ListOperation::Xor => self.fold(values, Self::xor, width, 0),
            // Fewer than two members are no constraint, whatever they are (18.5.4).
            ListOperation::Unique => self.unique(&[operands, &values].concat()),
            ListOperation::Contains => {
                let value = operands[0];
                // The members with a known value are one set, which narrows the value
                // as a list of constants does, and the others are compared one by one.
                // An error is not known, so its comparison stays: every member is read
                // (18.3).
                let mut set = Vec::new();
                let mut equal = Vec::new();
                for member in values {
                    match states.get(member.index()) {
                        Some(&Value::Known(known)) => set.push(known..=known),
                        _ => equal.push(self.equal(value, member)),
                    }
                }
                // Without members the set is empty, and reads the value all the same.
                if !set.is_empty() || equal.is_empty() {
                    equal.push(self.inside(value, &set));
                }
                // The set of those (11.4.13), built as a balanced tree.
                let either = |builder: &mut Self, left, right| {
                    let any = builder.any_of([left, right]);
                    any.expect("there are two members")
                };
                self.balanced(equal, either).expect("at least one")
            }
            ListOperation::Element => self.element(width, operands[0], &values),
        }
    }

    /// The items combined by `combine` in pairs, pairs of pairs and so on, or
    /// `None` without items.
    fn balanced(
        &mut self,
        mut items: Vec<Expr>,
        combine: fn(&mut Self, Expr, Expr) -> Expr,
    ) -> Option<Expr> {
        while items.len() > 1 {
            items = items
                .chunks(2)
                .map(|pair| match *pair {
                    [left, right] => combine(self, left, right),
                    _ => pair[0],
                })
                .collect();
        }
        items.pop()
    }

    /// [`balanced`](Self::balanced), with `identity` of `width` bits without items.
    fn fold(
        &mut self,
        items: Vec<Expr>,
        combine: fn(&mut Self, Expr, Expr) -> Expr,
        width: Width,
        identity: u64,
    ) -> Expr {
        match self.balanced(items, combine) {
            Some(value) => value,
            None => self.constant(width, identity),
        }
    }
}

#[cfg(test)]
mod tests;
