// SPDX-License-Identifier: MIT

//! The models of the parts of a call as one model.

use crate::fields::Fields;
use crate::model::{
    BlockId, ConstraintId, Disable, Distribution, Expr, Model, ModelBuilder, Node, Soft,
    VariableOrdering, Weighted,
};
use crate::request::{Link, ModelId, Part};

/// What joining the parts of a call gives. It depends only on the models and the links
/// of the parts.
#[derive(Clone, Debug)]
pub(crate) struct Joined {
    /// The variables are those of the parts in order, the linked ones left out, the
    /// blocks and constraints those of the parts in order.
    pub(crate) model: Model,
    /// For each variable of each part, in order, its number in [`model`](Self::model).
    /// New numbers come in ascending order.
    pub(crate) variables: Vec<usize>,
    /// [`model`](Self::model) with its variables split, if any can be.
    pub(crate) fields: Option<Fields>,
}

/// Joins the `models` of the `parts`. Panics if a link is not as [`Link`] requires.
pub(crate) fn join<'a>(model_of: impl Fn(ModelId) -> &'a Model, parts: &[Part]) -> Joined {
    let mut builder = ModelBuilder::new();
    let mut variables = Vec::new();
    // Where the variables of each part start in `variables`.
    let mut starts: Vec<usize> = Vec::with_capacity(parts.len());
    for part in parts {
        let model = model_of(part.model);
        check(&model_of, &parts[..starts.len()], model, part.links);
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
    let model = builder.finish();
    let fields = Fields::of(&model);
    Joined {
        model,
        variables,
        fields,
    }
}

/// Panics unless the `links` of a part with `model` after the parts `earlier` are as
/// [`Part::links`] and [`Link`] require.
fn check<'a>(
    model_of: &impl Fn(ModelId) -> &'a Model,
    earlier: &[Part],
    model: &Model,
    links: &[Link],
) {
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
        let target = earlier.get(part).map_or(model, |to| model_of(to.model));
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
    /// Adds the blocks, constraints, distributions, soft constraints, `disable soft`
    /// items, orderings and declared values of `model` after those here.
    /// Variable `n` of it becomes variable `same(n, earlier)` here, which has to have
    /// its width, or else a new one; `earlier` is what the variables before `n` became.
    /// Returns the variable that each became.
    pub(crate) fn append(
        &mut self,
        model: &Model,
        same: impl FnMut(usize, &[usize]) -> Option<usize>,
    ) -> Vec<usize> {
        self.append_with(model, same, |_, _| None)
    }

    /// [`append`](Self::append) to an empty builder, but where `replace` has an
    /// expression for the node at an [`Expr::index`] of `model`, that one is used in
    /// its place. A variable that is replaced must be named by no ordering,
    /// `disable soft` or declared set of values.
    pub(crate) fn append_replacing(
        &mut self,
        model: &Model,
        replace: impl FnMut(&mut ModelBuilder, usize) -> Option<Expr>,
    ) {
        // What became of a replaced variable is not named.
        self.append_with(model, |_, _| None, replace);
    }

    fn append_with(
        &mut self,
        model: &Model,
        mut same: impl FnMut(usize, &[usize]) -> Option<usize>,
        mut replace: impl FnMut(&mut ModelBuilder, usize) -> Option<Expr>,
    ) -> Vec<usize> {
        let first_block = self.model.blocks;
        self.model.blocks += model.blocks;
        let mut variables = Vec::with_capacity(model.variables.len());
        let mut exprs: Vec<Expr> = Vec::with_capacity(model.nodes.len());
        for (node, width) in &model.nodes {
            let expr = if let Some(replaced) = replace(self, exprs.len()) {
                if matches!(node, Node::Variable(_)) {
                    variables.push(usize::MAX);
                }
                replaced
            } else if let Node::Variable(number) = *node {
                let (number, expr) = match same(number, &variables) {
                    Some(there) => (there, self.model.variables[there]),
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
        let declared = model.declared.iter();
        let declared = declared.map(|&(number, inside)| (variables[number], exprs[inside.index()]));
        self.model.declared.extend(declared);
        self.model.declared.sort_by_key(|&(number, _)| number);
        let first_constraint = self.model.constraints.len();
        let at = |expr: Expr| exprs[expr.index()];
        let dists = model.dists.iter().map(|dist| Distribution {
            constraint: ConstraintId(first_constraint + dist.constraint.0),
            guard: dist.guard.map(at),
            expr: at(dist.expr),
            signed: dist.signed,
            items: (dist.items.iter())
                .map(|item| Weighted {
                    bounds: item.bounds.map(|(low, high)| (at(low), at(high))),
                    weight: at(item.weight),
                    per_value: item.per_value,
                })
                .collect(),
        });
        self.model.dists.extend(dists);
        // Later models come after, so their soft constraints have the higher priority
        // and their `disable soft` items discard those of earlier ones.
        let softs = model.softs.iter().map(|soft| Soft {
            constraint: ConstraintId(first_constraint + soft.constraint.0),
            mentions: at(soft.mentions),
        });
        self.model.softs.extend(softs);
        for &(expr, BlockId(block)) in &model.constraints {
            self.constraint(BlockId(first_block + block), exprs[expr.index()]);
        }
        let renumber = |list: &[u32]| {
            list.iter()
                .map(|&v| {
                    u32::try_from(variables[v as usize]).expect("fewer variables than expressions")
                })
                .collect()
        };
        let orderings = model.orderings.iter().map(|ordering| VariableOrdering {
            block: BlockId(first_block + ordering.block.0),
            before: renumber(&ordering.before),
            after: renumber(&ordering.after),
        });
        self.model.orderings.extend(orderings);
        let disables = model.disables.iter().map(|disable| Disable {
            position: first_constraint + disable.position,
            block: BlockId(first_block + disable.block.0),
            guard: disable.guard.map(|guard| exprs[guard.index()]),
            variables: renumber(&disable.variables),
        });
        self.model.disables.extend(disables);
        variables
    }
}

#[cfg(test)]
pub(crate) mod tests;
