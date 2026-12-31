// SPDX-License-Identifier: MIT

//! The models of the parts of a call as one model.

use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};

use smallvec::SmallVec;

use crate::model::{
    BlockId, ConstraintId, DistItem, Distribution, Expr, ListOperation, Model, ModelBuilder, Node,
    Ordering, SoftKind,
};
use crate::request::{Borrowed, Link, Part, Value};
use crate::settle::evaluate_states;
use crate::width::Width;

/// What joining the parts of a call gives. It depends on the models, the links and the
/// borrowed lists of the parts, and on the known values of the members of `Contains`
/// lists.
pub(crate) struct Joined {
    /// The variables are those of the parts in order, the linked ones left out, the
    /// blocks and constraints those of the parts in order. It has no lists.
    pub(crate) model: Model,
    /// For each variable of each part, in order, its number in [`model`](Self::model).
    /// New numbers come in ascending order.
    pub(crate) variables: Vec<usize>,
}

/// Joins the `models` of the `parts`. Panics if a link is not as [`Link`] requires, a
/// member not as [`Part::member`] does or a borrowed list not as [`Borrowed`] does.
///
/// The members of a `Contains` list that have known values in the call are one set in
/// [`Joined::model`], which reads none of their variables. Not where a part has a
/// `disable soft`, which asks what each soft constraint reads.
pub(crate) fn join(models: &[Model], parts: &[Part]) -> Joined {
    let mut builder = ModelBuilder::new();
    let mut variables = Vec::new();
    // Where the variables of each part start in `variables`.
    let mut starts: Vec<usize> = Vec::with_capacity(parts.len());
    // The members of each list, by the part and the number of the list, in the order of
    // their parts. Only looked up, so nothing depends on hash order.
    let mut members: HashMap<(usize, usize), Vec<usize>> = HashMap::new();
    for (number, part) in parts.iter().enumerate() {
        let model = &models[part.model.0];
        check(models, &parts[..number], model, part.links);
        if let Some((owner, list)) = check_member(models, &parts[..number], part) {
            let group = models[parts[owner].model.0].list_members(list);
            members.entry((owner, group)).or_default().push(number);
        }
    }
    // For each borrowing list, by its part and the number of its set of members, the
    // list that it borrows from, by the same.
    // Ordered, so that the order of the parts does not depend on a hash.
    let mut borrowed: BTreeMap<(usize, usize), (usize, usize)> = BTreeMap::new();
    // The set borrowed from, the model that borrows and its set of members, where the
    // members are checked to fit.
    let mut fitted = HashSet::new();
    for (number, part) in parts.iter().enumerate() {
        for &each in part.borrowed {
            let from = check_borrowed(models, parts, number, each);
            let model = &models[part.model.0];
            let group = model.list_members(each.list);
            assert!(
                !borrowed.contains_key(&from),
                "part {number} borrows from a list that borrows"
            );
            assert!(
                borrowed.insert((number, group), from).is_none(),
                "part {number} borrows twice for one set of members"
            );
            assert!(
                !members.contains_key(&(number, group)),
                "part {number} borrows for a list that has members of its own"
            );
            if fitted.insert((from, part.model, group)) {
                for &member in members.get(&from).into_iter().flatten() {
                    let taken = &models[parts[member].model.0];
                    check_fits(model, group, taken, member);
                }
            }
        }
    }
    // What each expression of each part is in the joined model.
    let mut exprs: Vec<Vec<Expr>> = vec![Vec::new(); parts.len()];
    // A list is made from its members' outputs, so these come first ([`order`]). The
    // variables are made before, to keep the numbers in the order of the parts.
    // A call without lists makes its variables in the loop below, between its
    // expressions. Making them first, as here, would reorder the nodes of its model,
    // which can change the values that a seed gives.
    let listed = !members.is_empty();
    let sets = !parts.iter().any(|part| models[part.model.0].disables());
    // The sets of members that lists borrow, and what a list on one gives where it is
    // there, by operation, width and operands. Every list with the same gives that, so
    // that its members are combined once however many parts borrow them.
    let lent: HashSet<(usize, usize)> = borrowed.values().copied().collect();
    let mut combined: HashMap<Combination, Expr> = HashMap::new();
    // The value in this call of each variable, and of each expression made so far.
    let (mut given, mut states) = (Vec::new(), Vec::new());
    if listed {
        for part in parts {
            let model = &models[part.model.0];
            starts.push(variables.len());
            for (variable, &expr) in model.variables().iter().enumerate() {
                let number = match linked(part, variable) {
                    Some((other, at)) => match starts.get(other) {
                        Some(&start) => variables[start + at],
                        None => unreachable!("a link is to an earlier variable"),
                    },
                    None => {
                        given.push(part.values[variable]);
                        builder.variable(model.width(expr)).index()
                    }
                };
                variables.push(number);
            }
        }
        for number in order(parts, &members, &borrowed) {
            let part = &parts[number];
            let model = &models[part.model.0];
            let own = &variables[starts[number]..];

            let contains = |list| matches!(model.list(list).0, ListOperation::Contains);
            if sets && (0..model.lists()).any(contains) {
                let made = states.len()..builder.model.nodes().len();
                states.resize(made.end, Value::Random);
                let made = made.map(|index| builder.model.expression(index));
                evaluate_states(&builder.model, &given, made, &mut states);
            }
            let same = |variable: usize, _: &[usize]| Some(own[variable]);
            let value = |builder: &mut ModelBuilder,
                         list: usize,
                         operation: ListOperation,
                         width: Width,
                         operands: &[Expr]| {
                let set = (number, model.list_members(list));
                let set = borrowed.get(&set).copied().unwrap_or(set);
                let key = (lent.contains(&set))
                    .then(|| (set, operation, width, SmallVec::from_slice(operands)));
                if let Some(&value) = key.as_ref().and_then(|key| combined.get(key)) {
                    return value;
                }
                let outputs: Vec<Vec<Expr>> = (members.get(&set).into_iter().flatten())
                    .map(|&member| {
                        let outputs = models[parts[member].model.0].outputs().iter();
                        outputs
                            .map(|output| exprs[member][output.index()])
                            .collect()
                    })
                    .collect();
                let value = builder.expand(operation, width, operands, &outputs, &states);
                if let Some(key) = key {
                    combined.insert(key, value);
                }
                value
            };
            exprs[number] = builder.append(model, same, value);
        }
    }
    for (number, part) in parts.iter().enumerate() {
        let model = &models[part.model.0];
        if !listed {
            starts.push(variables.len());
            let same = |variable: usize, own: &[usize]| {
                let (other, at) = linked(part, variable)?;
                Some(match starts[..number].get(other) {
                    Some(start) => variables[start + at],
                    None => own[at],
                })
            };
            // Without members, a list has none.
            let value = |builder: &mut ModelBuilder, _, operation, width, operands: &[Expr]| {
                builder.expand(operation, width, operands, &[], &[])
            };
            exprs[number] = builder.append(model, same, value);
            let made = model.variables().iter().map(|expr| {
                let expr = exprs[number][expr.index()];
                let Node::Variable(made) = *builder.model.node(expr) else {
                    unreachable!("a variable");
                };
                made
            });
            variables.extend(made);
        }
        let own = &variables[starts[number]..];
        builder.append_constraints(model, part.priority, own, &exprs[number]);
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

/// The set of members of a list, by its part and number, with the operation, width and
/// operands of the list.
type Combination = ((usize, usize), ListOperation, Width, SmallVec<[Expr; 1]>);

/// The part and variable that variable `variable` of `part` is linked to, if it is.
fn linked(part: &Part, variable: usize) -> Option<(usize, usize)> {
    let at = part
        .links
        .binary_search_by_key(&variable, |link| link.variable);
    let link = part.links[at.ok()?];
    Some((link.part, link.other))
}

/// The list that `part`, after the parts `earlier`, is a member of. Panics unless it is
/// as [`Part::member`] and [`ModelBuilder::list`] require.
fn check_member(models: &[Model], earlier: &[Part], part: &Part) -> Option<(usize, usize)> {
    let member = part.member?;
    let number = earlier.len();
    let owner = earlier.get(member.part).map(|owner| &models[owner.model.0]);
    let owner = owner.unwrap_or_else(|| {
        panic!(
            "part {number} is a member of a list of part {}, not of an earlier one",
            member.part
        )
    });
    assert!(
        member.list < owner.lists(),
        "part {number} is a member of list {}, which part {} does not have",
        member.list,
        member.part
    );
    let model = &models[part.model.0];
    check_fits(owner, owner.list_members(member.list), model, number);
    Some((member.part, member.list))
}

/// The part and set of members that `borrowed`, a list of part `number`, takes.
/// Panics unless the two lists are there and the other part is an earlier one.
fn check_borrowed(
    models: &[Model],
    parts: &[Part],
    number: usize,
    borrowed: Borrowed,
) -> (usize, usize) {
    let Borrowed { list, part, other } = borrowed;
    let lists = models[parts[number].model.0].lists();
    assert!(
        list < lists,
        "part {number} borrows for list {list}, which it does not have"
    );
    assert!(
        part < number,
        "part {number} borrows from part {part}, not from an earlier one"
    );
    let owner = &models[parts[part].model.0];
    assert!(
        other < owner.lists(),
        "part {number} borrows from list {other}, which part {part} does not have"
    );
    (part, owner.list_members(other))
}

/// Panics unless each list of `owner` on the members `group` takes a part with
/// `model`, which is part `number` of the call.
fn check_fits(owner: &Model, group: usize, model: &Model, number: usize) {
    let outputs: Vec<Width> = (model.outputs().iter())
        .map(|&output| model.width(output))
        .collect();
    // Every list on those members has to take them.
    for list in (0..owner.lists()).filter(|&list| owner.list_members(list) == group) {
        let (operation, width, operands) = owner.list(list);
        let value = match operation {
            ListOperation::Unique => operands.first().map(|&operand| owner.width(operand)),
            ListOperation::Contains => Some(owner.width(operands[0])),
            _ => Some(width),
        };
        let value = value.or(outputs.first().copied());
        let wanted = [value];
        assert!(
            outputs.iter().map(|&width| Some(width)).eq(wanted),
            "part {number} has not the outputs of a member of a list of {operation:?}"
        );
        // `unique` counts a variable once, and knows one only as a variable.
        assert!(
            operation != ListOperation::Unique
                || matches!(model.node(model.outputs()[0]), Node::Variable(_)),
            "part {number} is a member of a list of Unique, and its output is no variable"
        );
    }
}

/// The numbers of the parts in the order in which to make their expressions: each after
/// the members of its lists, those it borrows too, and otherwise from the last to the
/// first, a member being a later part than its list's. `members` and `borrowed` are as
/// [`join`] has them. Panics where a part would wait for itself: it is a member,
/// directly or through other members, of a list that it borrows.
fn order(
    parts: &[Part],
    members: &HashMap<(usize, usize), Vec<usize>>,
    borrowed: &BTreeMap<(usize, usize), (usize, usize)>,
) -> Vec<usize> {
    // What each node comes after. The first nodes are the parts, and then there is one
    // for each borrowed set of members, so that its borrowers wait for those members
    // and not for all that the part with the list waits for.
    let mut after: Vec<SmallVec<[usize; 2]>> = vec![SmallVec::new(); parts.len()];
    for (number, part) in parts.iter().enumerate() {
        if let Some(member) = part.member {
            after[member.part].push(number);
        }
    }
    let mut sets: BTreeMap<(usize, usize), usize> = BTreeMap::new();
    for (&(borrower, _), &from) in borrowed {
        let set = *sets.entry(from).or_insert_with(|| {
            let members = members.get(&from).into_iter().flatten();
            after.push(members.copied().collect());
            after.len() - 1
        });
        after[borrower].push(set);
    }
    for of in &mut after {
        of.sort_unstable();
    }
    let mut order = Vec::with_capacity(parts.len());
    let mut made = vec![false; after.len()];
    // Whether what a node comes after has been put on the stack.
    let mut open = vec![false; after.len()];
    let mut stack = Vec::new();
    for last in (0..parts.len()).rev() {
        stack.push(last);
        while let Some(&number) = stack.last() {
            let before = stack.len();
            if !made[number] {
                let waited = after[number].iter().copied();
                stack.extend(waited.filter(|&other| !made[other]));
            }
            if stack.len() == before {
                if !made[number] {
                    made[number] = true;
                    if number < parts.len() {
                        order.push(number);
                    }
                }
                stack.pop();
            } else {
                assert!(
                    !open[number],
                    "a borrow has a part wait for itself: it is a member, directly or through \
                     other members, of a list that it borrows"
                );
                open[number] = true;
            }
        }
    }
    order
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
    /// Adds the expressions of `model` after those here. Variable `n` of it becomes
    /// variable `same(n, earlier)` here, which has to have its width, or else a new one;
    /// `earlier` is what the variables before `n` became. `combine` gives what its list
    /// with that number, operation, width and operands is where it is there. Returns
    /// what each expression became.
    fn append(
        &mut self,
        model: &Model,
        mut same: impl FnMut(usize, &[usize]) -> Option<usize>,
        mut combine: impl FnMut(&mut Self, usize, ListOperation, Width, &[Expr]) -> Expr,
    ) -> Vec<Expr> {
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
            } else if let Node::List {
                operation,
                number,
                ref operands,
            } = *node
            {
                let operands: Vec<Expr> =
                    operands.iter().map(|&each| exprs[each.index()]).collect();
                let (present, operands) = (operands[0], &operands[1..]);
                let value = combine(self, number as usize, operation, *width, operands);
                if let Node::Constant(1) = self.model.node(present) {
                    value
                } else {
                    self.present_where(&[present], value)
                }
            } else if let Node::Sum(ref operands) = *node {
                // The sum of a list's members is part of a sum that the list is in,
                // which the solver draws operand by operand. A caller flattens the sums
                // that it writes itself; the members are known only here.
                let mut all = Vec::with_capacity(operands.len());
                for &operand in operands {
                    let there = exprs[operand.index()];
                    match (model.node(operand), self.model.node(there)) {
                        (
                            Node::List {
                                operation: ListOperation::Sum,
                                ..
                            },
                            Node::Sum(members),
                        ) => all.extend_from_slice(members),
                        _ => all.push(there),
                    }
                }
                self.sum(*width, &all)
            } else {
                self.rebuild(&node.map_operands(|expr| exprs[expr.index()]), *width)
            };
            exprs.push(expr);
        }
        exprs
    }

    /// Adds the blocks, constraints, orderings and declared values of `model`, whose
    /// variables are `variables` here and whose expressions are `exprs`, the declared
    /// values out of order. The priorities of its soft constraints and `disable soft`s follow
    /// `priority`.
    fn append_constraints(
        &mut self,
        model: &Model,
        priority: &[u32],
        variables: &[usize],
        exprs: &[Expr],
    ) {
        let first_block = self.model.blocks();
        self.add_blocks(model.blocks());
        let declared = model.declared().iter();
        let declared = declared.map(|&(number, inside)| (variables[number], exprs[inside.index()]));
        self.model.declared.extend(declared);
        for ordering in model.orderings() {
            let here = |list: &[usize]| list.iter().map(|&v| variables[v]).collect();
            let added = self.order(Ordering {
                block: BlockId(first_block + ordering.block.index()),
                before: here(&ordering.before),
                after: here(&ordering.after),
            });
            assert!(added, "the blocks and variables of the part are added");
        }
        let there = |expr: Expr| exprs[expr.index()];
        for (id, expr) in model.constraints() {
            let block = BlockId(first_block + model.block(id).index());
            let items = |dist: &Distribution| -> Vec<DistItem> {
                dist.items.iter().map(|item| item.map(there)).collect()
            };
            let Some(soft) = model.soft(id) else {
                match model.dist(id) {
                    Some(dist) => {
                        let guard = dist.guard.map(|guard| guard.map(there));
                        self.dist_within(block, guard, there(dist.expr), &items(dist))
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
                    let guard = guard.map(|guard| guard.map(there));
                    match model.dist(id) {
                        Some(dist) => {
                            let expr = there(dist.expr);
                            self.soft_dist_within(block, guard, expr, &items(dist), &priority)
                        }
                        None => self.soft_within(block, guard, there(*condition), &priority),
                    }
                }
                SoftKind::Disable { guard, operands } => {
                    let operands: Vec<Expr> = operands.iter().map(|&each| there(each)).collect();
                    let guard = guard.map(|guard| guard.map(there));
                    self.disable(block, guard, &operands, &priority)
                }
            };
        }
    }
}

impl ModelBuilder {
    /// Applies each `disable soft` of an enabled block to the soft constraints that
    /// it covers (18.5.13.2, docs/lrm/998.md): their guard also says that its
    /// condition is false, so that all that follows about guards holds for it too.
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
                disables.push((&soft.priority, guard.map(|guard| guard.live)));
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

mod lists;
#[cfg(test)]
mod tests;
