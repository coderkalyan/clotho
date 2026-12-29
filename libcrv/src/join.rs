// SPDX-License-Identifier: MIT

//! The models of the parts of a call as one model.

use crate::model::{BlockId, DistItem, Expr, Kind, Model, ModelBuilder, Node};
use crate::request::{Link, Part};

/// What joining the parts of a call gives. It depends only on the models and the links
/// of the parts.
pub(crate) struct Joined {
    /// The variables are those of the parts in order, the linked ones left out, the
    /// blocks and constraints those of the parts in order.
    pub(crate) model: Model,
    /// For each variable of each part, in order, its number in [`model`](Self::model).
    /// New numbers come in ascending order.
    pub(crate) variables: Vec<usize>,
}

/// Joins the `models` of the `parts`. Panics if a link is not as [`Link`] requires.
pub(crate) fn join(models: &[Model], parts: &[Part]) -> Joined {
    let mut builder = ModelBuilder::new();
    let mut variables = Vec::new();
    // Where the variables of each part start in `variables`.
    let mut starts: Vec<usize> = Vec::with_capacity(parts.len());
    for part in parts {
        let model = &models[part.model.0];
        check(models, &parts[..starts.len()], model, part.links);
        let appended = builder.append(model, |variable, own| {
            let at = part
                .links
                .binary_search_by_key(&variable, |link| link.variable);
            let link = part.links[at.ok()?];
            Some(match starts.get(link.part) {
                Some(start) => variables[start + link.other],
                None => own[link.other],
            })
        });
        starts.push(variables.len());
        variables.extend(appended);
    }
    // Once, after all parts: a variable that several declare is declared by each. The sort is
    // stable, so the order of one variable's declarations is that of the parts.
    builder.model.declared.sort_by_key(|&(number, _)| number);
    Joined {
        model: builder.finish(),
        variables,
    }
}

/// Panics unless the `links` of a part with `model` after the parts `earlier` are as
/// [`Part::links`] and [`Link`] require.
fn check(models: &[Model], earlier: &[Part], model: &Model, links: &[Link]) {
    let ascending = links
        .windows(2)
        .all(|two| two[0].variable < two[1].variable);
    // The number of the part in the call.
    let number = earlier.len();
    assert!(
        ascending,
        "the links of part {number} are not in ascending order of variable"
    );
    for &Link {
        variable,
        part,
        other,
    } in links
    {
        assert!(
            part < earlier.len() || part == earlier.len() && other < variable,
            "a link of part {number} to part {part}, not to an earlier part or an earlier \
             variable of its own"
        );
        let target = earlier.get(part).map_or(model, |to| &models[to.model.0]);
        let (from, to) = (model.variables(), target.variables());
        assert!(
            variable < from.len() && other < to.len(),
            "a link of part {number} from or to a variable that does not exist"
        );
        let (from, to) = (model.width(from[variable]), target.width(to[other]));
        assert!(
            from == to,
            "a link of part {number} between widths {} and {}",
            from.bits(),
            to.bits()
        );
    }
}

impl ModelBuilder {
    /// Adds the blocks, constraints and declared values of `model` after those here, the
    /// declared values out of order.
    /// Variable `n` of it becomes variable `same(n, earlier)` here, which has to have
    /// its width, or else a new one; `earlier` is what the variables before `n` became.
    /// Returns the variable that each became.
    fn append(
        &mut self,
        model: &Model,
        mut same: impl FnMut(usize, &[usize]) -> Option<usize>,
    ) -> Vec<usize> {
        let first_block = self.model.blocks();
        self.add_blocks(model.blocks());
        let mut variables = Vec::with_capacity(model.variables().len());
        let mut exprs: Vec<Expr> = Vec::with_capacity(model.nodes().len());
        for (node, width) in model.nodes() {
            let expr = if let Node::Variable(number) = *node {
                let (number, expr) = match same(number, &variables) {
                    Some(there) => (there, self.model.variables()[there]),
                    None => {
                        let new = self.variable(*width);
                        (new.index(), new.expr())
                    }
                };
                variables.push(number);
                expr
            } else {
                self.rebuild(&node.map_operands(|expr| exprs[expr.index()]), *width)
            };
            exprs.push(expr);
        }
        let declared = model.declared().iter();
        let declared = declared.map(|&(number, inside)| (variables[number], exprs[inside.index()]));
        self.model.declared.extend(declared);
        let there = |expr: Expr| exprs[expr.index()];
        for (id, expr) in model.constraints() {
            let block = BlockId(first_block + model.block(id).index());
            match (model.kind(id), model.dist(id)) {
                (Kind::Soft { .. }, Some(dist)) => {
                    let items: Vec<DistItem> =
                        dist.items.iter().map(|item| item.map(there)).collect();
                    let guard = dist.guard.map(there);
                    self.soft_dist(block, guard, there(dist.expr), &items)
                }
                (_, Some(dist)) => {
                    let items: Vec<DistItem> =
                        dist.items.iter().map(|item| item.map(there)).collect();
                    self.dist(block, dist.guard.map(there), there(dist.expr), &items)
                }
                (&Kind::Soft { guard, expr }, None) => {
                    self.soft(block, guard.map(there), there(expr))
                }
                (
                    Kind::DisableSoft {
                        guard, variables, ..
                    },
                    None,
                ) => {
                    let variables: Vec<Expr> = variables.iter().map(|&v| there(v)).collect();
                    self.disable_soft(block, guard.map(there), &variables)
                }
                (Kind::Hard, None) => self.constraint(block, there(expr)),
            };
        }
        variables
    }
}

#[cfg(test)]
mod tests;
