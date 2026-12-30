// SPDX-License-Identifier: MIT

//! What joining the parts of a call puts for a list: the operators of a model on the
//! outputs of the list's members.

use crate::model::{Expr, ListOperation, ModelBuilder, Node};
use crate::width::Width;

impl ModelBuilder {
    /// What a list of `operation` with these operands is, `members` having the outputs
    /// of each of its members.
    pub(super) fn expand(
        &mut self,
        operation: ListOperation,
        width: Width,
        present: Expr,
        operands: &[Expr],
        members: &[Vec<Expr>],
    ) -> Expr {
        let values: Vec<Expr> = members.iter().map(|outputs| outputs[0]).collect();
        let value = match operation {
            ListOperation::Sum => self.sum(width, &values),
            ListOperation::Product => self.fold(values, Self::multiply, width, 1),
            ListOperation::And => self.fold(values, Self::and, width, width.max_value()),
            ListOperation::Or => self.fold(values, Self::or, width, 0),
            ListOperation::Xor => self.fold(values, Self::xor, width, 0),
            ListOperation::Unique => {
                let all = [operands, &values].concat();
                let mut unique = self.unique(&all);
                // Fewer than two members are no constraint (18.5.4), and are read
                // all the same.
                if let Node::Constant(_) = self.model.node(unique) {
                    for member in all {
                        let read = self.equal(member, member);
                        unique = self.and(unique, read);
                    }
                }
                unique
            }
            ListOperation::Contains => {
                let value = operands[0];
                let equal: Vec<Expr> = (values.into_iter())
                    .map(|member| self.equal(value, member))
                    .collect();
                // The set of those comparisons (11.4.13), built as a balanced tree. Without
                // members it is false, and the value is read all the same.
                let either = |builder: &mut Self, left, right| {
                    let any = builder.any_of([left, right]);
                    any.expect("there are two members")
                };
                match self.balanced(equal, either) {
                    Some(any) => any,
                    None => self.inside(value, &[]),
                }
            }
            ListOperation::Element => self.element(width, operands[0], members),
        };
        if let Node::Constant(1) = self.model.node(present) {
            return value;
        }
        self.only_where(present, value)
    }

    /// The member at `position` as [`ModelBuilder::list`] says for `Element`.
    fn element(&mut self, width: Width, position: Expr, members: &[Vec<Expr>]) -> Expr {
        let count = members.len() as u64;
        // As wide as the position and the number of members.
        let bits = self.width(position).bits().max(64 - count.leading_zeros());
        let wide = Width::new(bits.max(1)).expect("at most 64 bits");
        let position = self.zero_extend(position, wide);
        let limit = self.constant(wide, count);
        let mut selectable = self.less(position, limit);
        let ok: Vec<Expr> = members.iter().map(|outputs| outputs[1]).collect();
        // A member that may not be selected is not read, so that an error in its value
        // is none.
        let none = self.constant(width, 0);
        let values: Vec<Expr> = (members.iter())
            .map(|outputs| match self.model.node(outputs[1]) {
                Node::Constant(1) => outputs[0],
                _ => self.select(outputs[1], outputs[0], none),
            })
            .collect();
        let one = |ok: &Expr| matches!(self.model.node(*ok), Node::Constant(1));
        if !ok.iter().all(one) {
            let chosen = self.at(position, ok).expect("there are members");
            // A position past the members is that whatever the flags are.
            selectable = self.logical_and(selectable, chosen);
        }
        // One choice between the values and one undefined value for all, so that a
        // member that may not be selected is only an error where its position is.
        let value = self.at(position, values).unwrap_or(none);
        // Undefined by an index that reads the position and the flags: where either is
        // random, what rules a member out excludes values of them, also if every value
        // does, and is no error of the call (18.5.12).
        let read = self.equal(position, position);
        let read = self.or(read, selectable);
        let undefined = self.table(read, width, &[0]);
        self.select(selectable, value, undefined)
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

    /// `value` where the Boolean `defined` is 1, and else undefined.
    fn only_where(&mut self, defined: Expr, value: Expr) -> Expr {
        let width = self.width(value);
        let not = self.not(defined);
        let undefined = self.table(not, width, &[0]);
        self.select(defined, value, undefined)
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
