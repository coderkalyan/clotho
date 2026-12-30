// SPDX-License-Identifier: MIT

//! What joining the parts of a call puts for a list: the operators of a model on the
//! outputs of the list's members.

use super::Chosen;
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
        chosen: &mut Chosen,
    ) -> Expr {
        let values: Vec<Expr> = members.iter().map(|outputs| outputs[0]).collect();
        let value = match operation {
            ListOperation::Sum => self.sum(width, &values),
            ListOperation::Product => self.fold(values.clone(), Self::multiply, width, 1),
            ListOperation::And => self.fold(values.clone(), Self::and, width, width.max_value()),
            ListOperation::Or => self.fold(values.clone(), Self::or, width, 0),
            ListOperation::Xor => self.fold(values.clone(), Self::xor, width, 0),
            // Fewer than two members are no constraint, whatever they are (18.5.4).
            ListOperation::Unique => self.unique_of(&[operands, &values].concat(), chosen),
            ListOperation::Contains => {
                let value = operands[0];
                let equal: Vec<Expr> = (values.iter().copied())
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
        let result = match self.model.node(present) {
            Node::Constant(1) => value,
            _ => self.defined_where(&[present], value),
        };
        if let ListOperation::Element = operation
            && !members.is_empty()
        {
            chosen.insert(result, (operands[0], values));
        }
        result
    }

    /// `unique` of `operands`, some of which may be members chosen by position. Such a
    /// member is the variable at that position, so it is compared with another operand
    /// only where the two are not one variable (18.5.4: a variable counts once).
    pub(super) fn unique_of(&mut self, operands: &[Expr], chosen: &Chosen) -> Expr {
        let (indexed, plain): (Vec<Expr>, Vec<Expr>) =
            (operands.iter()).partition(|operand| chosen.contains_key(operand));
        let among_plain = self.unique(&plain);
        if indexed.is_empty() {
            return among_plain;
        }
        let entries: Vec<(Expr, Option<Expr>)> = (indexed.iter().chain(&plain))
            .map(|&value| (value, self.identity(value, chosen)))
            .collect();
        let mut all = vec![among_plain];
        for at in 0..indexed.len() {
            let (value, id) = entries[at];
            for &(other, other_id) in &entries[at + 1..] {
                let mut holds = self.not_equal(value, other);
                if let (Some(id), Some(other_id)) = (id, other_id) {
                    // 0 is no variable, which is not the same as anything.
                    let none = self.constant(Width::new(32).expect("32 is a width"), 0);
                    let variable = self.not_equal(id, none);
                    let equal = self.equal(id, other_id);
                    let same = self.and(variable, equal);
                    holds = self.or(same, holds);
                }
                all.push(holds);
            }
        }
        self.balanced(all, Self::and).expect("there is one")
    }

    /// A number that says which variable `value` is, 0 where it is none, or `None` if it
    /// can never be one.
    fn identity(&mut self, value: Expr, chosen: &Chosen) -> Option<Expr> {
        let width = Width::new(32).expect("32 is a width");
        if let Some((position, values)) = chosen.get(&value) {
            let ids: Vec<Option<Expr>> = (values.iter())
                .map(|&member| self.identity(member, chosen))
                .collect();
            if ids.iter().all(Option::is_none) {
                return None;
            }
            let none = self.constant(width, 0);
            let ids = ids.into_iter().map(|id| id.unwrap_or(none)).collect();
            // The position is as wide as `element` made it.
            let count = values.len() as u64;
            let bits = self.width(*position).bits().max(64 - count.leading_zeros());
            let wide = Width::new(bits.max(1)).expect("at most 64 bits");
            let position = self.zero_extend(*position, wide);
            return self.at(position, ids);
        }
        match *self.model.node(value) {
            Node::Variable(number) => Some(self.constant(width, number as u64 + 1)),
            _ => None,
        }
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
        let mut conditions = vec![within];
        if let Some(chosen) = self.at(position, ok) {
            // A position past the members has none: the limit alone decides it.
            // `chosen` is then another member's, which may be random, and the strict
            // `and` of the conditions would be random with it: a position that state
            // puts past the end would only be excluded, not be an error. The
            // implication is a known 1 there.
            conditions.push(self.implies(within, chosen));
        }
        // One choice between the values and one undefined value for all, so that a
        // member that cannot be selected is only an error where its position is.
        let value = self.at(position, values).unwrap_or(none);
        self.defined_where(&conditions, value)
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
