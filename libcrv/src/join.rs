// SPDX-License-Identifier: MIT

//! The models of the parts of a call as one model.

use std::collections::{BTreeSet, HashMap};

use smallvec::SmallVec;

use crate::model::{
    BlockId, ConstraintId, DistItem, Distribution, Expr, Model, ModelBuilder, Node, SoftKind,
};
use crate::request::{Link, Part};
use crate::width::Width;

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
impl Joined {
    /// Adds a block, after those of the parts, with a constraint for each of `tried`
    /// that the variables numbered `sizes` do not have these values together.
    pub(crate) fn forbid(&mut self, sizes: &[usize], tried: &[Vec<u64>]) {
        let mut builder = ModelBuilder::over(std::mem::take(&mut self.model));
        let block = builder.block();
        for values in tried {
            let mut same = builder.constant(Width::BOOLEAN, 1);
            for (&size, &value) in sizes.iter().zip(values) {
                let variable = builder.model().variables()[size];
                let value = builder.constant(builder.model().width(variable), value);
                let equal = builder.equal(variable, value);
                same = builder.and(same, equal);
            }
            let other = builder.logical_not(same);
            builder.constraint(block, other);
        }
        self.model = builder.finish();
    }
}

pub(crate) fn join(models: &[Model], parts: &[Part]) -> Joined {
    let mut builder = ModelBuilder::new();
    let mut variables = Vec::new();
    // Where the variables of each part start in `variables`.
    let mut starts: Vec<usize> = Vec::with_capacity(parts.len());
    for part in parts {
        let model = &models[part.model.0];
        check(models, &parts[..starts.len()], model, part.links);
        let appended = builder.append(model, part.priority, |variable, own| {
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
    let enabled: Vec<bool> = parts
        .iter()
        .flat_map(|part| part.enabled)
        .copied()
        .collect();
    builder.apply_disables(&enabled);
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
    /// The priorities of its soft constraints and `disable soft`s follow `priority`.
    /// Variable `n` of it becomes variable `same(n, earlier)` here, which has to have
    /// its width, or else a new one; `earlier` is what the variables before `n` became.
    /// Returns the variable that each became.
    fn append(
        &mut self,
        model: &Model,
        priority: &[u32],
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
            let items = |dist: &Distribution| -> Vec<DistItem> {
                dist.items.iter().map(|item| item.map(there)).collect()
            };
            let Some(soft) = model.soft(id) else {
                match model.dist(id) {
                    Some(dist) => {
                        let guard = dist.guard.map(there);
                        self.dist(block, guard, there(dist.expr), &items(dist))
                    }
                    None => self.constraint(block, there(expr)),
                };
                continue;
            };
            let priority = [priority, &soft.priority].concat();
            match &soft.kind {
                SoftKind::Prefer {
                    guard, condition, ..
                } => {
                    let guard = guard.map(there);
                    match model.dist(id) {
                        Some(dist) => {
                            self.soft_dist(block, guard, there(dist.expr), &items(dist), &priority)
                        }
                        None => self.soft(block, guard, there(*condition), &priority),
                    }
                }
                SoftKind::Disable { guard, operands } => {
                    let operands: Vec<Expr> = operands.iter().map(|&each| there(each)).collect();
                    self.disable(block, guard.map(there), &operands, &priority)
                }
            };
        }
        variables
    }
}

impl ModelBuilder {
    /// Applies each `disable soft` of an enabled block to the soft constraints that
    /// it covers (18.5.13.2): their guard also says that its condition is false, so
    /// that all that follows about guards holds for it too.
    fn apply_disables(&mut self, enabled: &[bool]) {
        let model = &self.model;
        let enabled = |id: ConstraintId| enabled[model.block(id).index()];
        let in_force = || {
            let ids = model.constraints().map(|(id, _)| id);
            ids.filter(|&id| enabled(id))
                .filter_map(|id| Some((id, model.soft(id)?)))
        };
        let mut disables: Vec<(&[u32], Option<Expr>)> = Vec::new();
        // For each variable, the positions in `disables` of those that name it.
        let mut naming: HashMap<Expr, SmallVec<[usize; 2]>> = HashMap::new();
        for (_, soft) in in_force() {
            if let SoftKind::Disable { guard, operands } = &soft.kind {
                for &operand in operands {
                    naming.entry(operand).or_default().push(disables.len());
                }
                disables.push((&soft.priority, *guard));
            }
        }
        if disables.is_empty() {
            return;
        }
        let covered: Vec<(ConstraintId, Vec<Option<Expr>>)> = in_force()
            .filter_map(|(id, soft)| {
                let SoftKind::Prefer { condition, .. } = soft.kind else {
                    return None;
                };
                let mut covering: BTreeSet<usize> = BTreeSet::new();
                model.variables_read(condition, |variable| {
                    let named = naming.get(&variable).into_iter().flatten();
                    covering.extend(named.filter(|&&at| *disables[at].0 > *soft.priority));
                });
                let covering: Vec<Option<Expr>> =
                    covering.iter().map(|&at| disables[at].1).collect();
                (!covering.is_empty()).then_some((id, covering))
            })
            .collect();
        for (id, disables) in covered {
            self.cover(id, disables);
        }
    }
}

#[cfg(test)]
mod tests;
