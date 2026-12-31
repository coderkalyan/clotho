// SPDX-License-Identifier: MIT

//! What joining the parts of a call puts for a list: the operators of a model on the
//! outputs of the list's members.

use crate::model::{Expr, ListOperation, ModelBuilder, Node};
use crate::request::Value;
use crate::width::Width;

impl ModelBuilder {
    /// What a list of `operation` with these operands is, `members` having the outputs
    /// of each of its members. `states` has the value of each expression here that
    /// `Contains` takes as known, and may be shorter or empty.
    pub(super) fn expand(
        &mut self,
        operation: ListOperation,
        width: Width,
        present: Expr,
        operands: &[Expr],
        members: &[Vec<Expr>],
        states: &[Value],
    ) -> Expr {
        let values: Vec<Expr> = members.iter().map(|outputs| outputs[0]).collect();
        let value = match operation {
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
            ListOperation::Element => self.element(width, operands[0], members),
        };
        if let Node::Constant(1) = self.model.node(present) {
            return value;
        }
        self.present_where(&[present], value)
    }

    /// The member at `position` as [`ModelBuilder::list`] says for `Element`.
    fn element(&mut self, width: Width, position: Expr, members: &[Vec<Expr>]) -> Expr {
        let count = members.len() as u64;
        // As wide as the position and the number of members.
        let bits = self.width(position).bits().max(64 - count.leading_zeros());
        let wide = Width::new(bits.max(1)).expect("at most 64 bits");
        let position = self.zero_extend(position, wide);
        let limit = self.constant(wide, count);
        let within = self.less(position, limit);
        // A member that cannot be selected is not read, so that the error of its value is
        // none.
        let ok: Vec<Expr> = (members.iter())
            .map(|outputs| self.has_value(outputs[0]))
            .collect();
        let none = self.constant(width, 0);
        let values: Vec<Expr> = (members.iter().zip(&ok))
            .map(|(outputs, &ok)| self.select(ok, outputs[0], none))
            .collect();
        let mut selectable = Vec::new();
        if let Some(chosen) = self.at(position, ok) {
            // A position past the members has none: the limit alone decides it.
            // `chosen` is then another member's, which may be random, and the strict
            // `and` of the conditions would be random with it: a position that state
            // puts past the end would only be excluded, not be an error. The
            // implication is a known 1 there.
            selectable.push(self.implies(within, chosen));
        }
        // One choice between the values and one undefined value for all, so that a
        // member that cannot be selected is only an error where its position is.
        let value = self.at(position, values).unwrap_or(none);
        let value = self.defined_where(&selectable, value);
        self.present_where(&[within], value)
    }

    /// The item at `position`, which the caller bounds, by the bits of the position from
    /// the lowest. `None` without items.
    fn at(&mut self, position: Expr, mut items: Vec<Expr>) -> Option<Expr> {
        let width = self.width(position);
        let mut bit = 0;
        while items.len() > 1 {
            let amount = self.constant(width, bit);
            let shifted = self.shift_right(position, amount);
            let set = self.truncate(shifted, Width::BOOLEAN);
            items = items
                .chunks(2)
                .map(|pair| match *pair {
                    [low, high] => self.select(set, high, low),
                    _ => pair[0],
                })
                .collect();
            bit += 1;
        }
        items.pop()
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
