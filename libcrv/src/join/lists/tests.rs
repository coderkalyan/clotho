// SPDX-License-Identifier: MIT

//! Calls with lists, against an enumeration that says itself what each operation on a
//! list gives, without joining.

use std::collections::BTreeSet;

use crate::budget::units_spent;
use crate::model::{Expr, ListOperation, Model, ModelBuilder, Node};
use crate::reference::{SplitMix64, evaluate_all_with, for_seeds, state_value_with};
use crate::request::{Borrowed, Cause, Link, Member, ModelId, Part, Value};
use crate::solver::{SolveError, Solver};
use crate::width::Width;

/// One part of a call, with its own model.
#[derive(Clone)]
struct Spec {
    model: Model,
    values: Vec<Value>,
    enabled: Vec<bool>,
    links: Vec<Link>,
    member: Option<Member>,
    borrowed: Vec<Borrowed>,
}

/// A call, and the numbers of its variables once linked ones are one.
struct Call {
    specs: Vec<Spec>,
    /// For each variable of each part, its number among the call's variables.
    numbers: Vec<Vec<usize>>,
    /// The value of each of the call's variables, that of the first that has it.
    values: Vec<Value>,
    widths: Vec<Width>,
}

/// What a call has to give.
#[derive(Debug, PartialEq, Eq)]
enum Expected {
    Invalid(usize, usize),
    /// The values of the call's variables in each solution.
    Solutions(BTreeSet<Vec<u64>>),
}

impl Call {
    fn new(specs: Vec<Spec>) -> Call {
        let mut numbers: Vec<Vec<usize>> = Vec::new();
        let mut values = Vec::new();
        let mut widths = Vec::new();
        for spec in &specs {
            let mut own = Vec::new();
            for (variable, &expr) in spec.model.variables().iter().enumerate() {
                let link = spec.links.iter().find(|link| link.variable == variable);
                own.push(match link {
                    Some(link) => *numbers
                        .get(link.part)
                        .unwrap_or(&own)
                        .get(link.other)
                        .unwrap(),
                    None => {
                        values.push(spec.values[variable]);
                        widths.push(spec.model.width(expr));
                        values.len() - 1
                    }
                });
            }
            numbers.push(own);
        }
        Call {
            specs,
            numbers,
            values,
            widths,
        }
    }

    /// The parts that are members of list `list` of part `part`.
    fn members(&self, part: usize, list: usize) -> impl Iterator<Item = usize> {
        let spec = &self.specs[part];
        let group = spec.model.list_members(list);
        let borrowed = (spec.borrowed.iter()).find(|b| spec.model.list_members(b.list) == group);
        let (owner, group) = borrowed.map_or((part, group), |b| {
            (b.part, self.specs[b.part].model.list_members(b.other))
        });
        let model = &self.specs[owner].model;
        (0..self.specs.len()).filter(move |&at| {
            let member = self.specs[at].member;
            member.is_some_and(|m| m.part == owner && model.list_members(m.list) == group)
        })
    }

    /// The parts, each after the members of its lists.
    fn order(&self) -> Vec<usize> {
        fn visit(call: &Call, part: usize, order: &mut Vec<usize>) {
            if order.contains(&part) {
                return;
            }
            for list in 0..call.specs[part].model.lists() {
                for member in call.members(part, list) {
                    visit(call, member, order);
                }
            }
            order.push(part);
        }
        let mut order = Vec::new();
        for part in 0..self.specs.len() {
            visit(self, part, &mut order);
        }
        order
    }

    fn operation(&self, part: usize, list: usize) -> (ListOperation, Width) {
        let (operation, width, _) = self.specs[part].model.list(list);
        (operation, width)
    }

    /// What says which variable an output or operand is, if it is one.
    fn identity(&self, part: usize, expr: Expr) -> Option<usize> {
        match self.specs[part].model.node(expr) {
            Node::Variable(number) => Some(self.numbers[part][*number]),
            _ => None,
        }
    }

    /// What every expression of every part is for one value of each variable of the
    /// call.
    fn evaluate(&self, states: &[Vec<Value>], assignment: &[u64]) -> Vec<Vec<Option<u64>>> {
        let mut results = vec![Vec::new(); self.specs.len()];
        for part in self.order() {
            let spec = &self.specs[part];
            let values: Vec<u64> = self.numbers[part].iter().map(|&n| assignment[n]).collect();
            results[part] = evaluate_all_with(&spec.model, &values, |list, operands| {
                let (operation, width) = self.operation(part, list);
                if operands[0] != Some(1) {
                    return None;
                }
                let members: Vec<Vec<Option<u64>>> = (self.members(part, list))
                    .map(|member| {
                        let outputs = self.specs[member].model.outputs();
                        outputs.iter().map(|o| results[member][o.index()]).collect()
                    })
                    .collect();
                let firsts = || members.iter().map(|outputs| outputs[0]);
                let all = || firsts().collect::<Option<Vec<u64>>>();
                let mask = width.max_value();
                match operation {
                    ListOperation::Sum => {
                        Some(all()?.iter().fold(0u64, |a, &b| a.wrapping_add(b)) & mask)
                    }
                    ListOperation::Product => {
                        Some(all()?.iter().fold(1u64, |a, &b| a.wrapping_mul(b)) & mask)
                    }
                    ListOperation::And => Some(all()?.iter().fold(mask, |a, &b| a & b)),
                    ListOperation::Or => Some(all()?.iter().fold(0, |a, &b| a | b)),
                    ListOperation::Xor => Some(all()?.iter().fold(0, |a, &b| a ^ b)),
                    ListOperation::Contains => {
                        let value = operands[1]?;
                        Some(u64::from(all()?.contains(&value)))
                    }
                    ListOperation::Unique => {
                        let mut entries: Vec<(Option<usize>, Option<u64>)> = Vec::new();
                        let identities = self.group(part, list);
                        for (&identity, value) in identities
                            .iter()
                            .zip((operands[1..].iter().copied()).chain(firsts()))
                        {
                            entries.push((identity, value));
                        }
                        // A variable reached twice counts once.
                        let mut seen = BTreeSet::new();
                        entries.retain(|&(id, _)| id.is_none_or(|id| seen.insert(id)));
                        // Fewer than two members are no constraint, and are not read.
                        if entries.len() < 2 {
                            return Some(1);
                        }
                        let values: Vec<u64> =
                            entries.iter().map(|e| e.1).collect::<Option<_>>()?;
                        let distinct: BTreeSet<u64> = values.iter().copied().collect();
                        Some(u64::from(distinct.len() == values.len()))
                    }
                    ListOperation::Element => {
                        let position = usize::try_from(operands[1]?).unwrap();
                        let member = members.get(position)?;
                        // One whose value is an error of the call cannot be selected.
                        let at = self.members(part, list).nth(position).expect("a member");
                        let output = self.specs[at].model.outputs()[0];
                        if matches!(states[at][output.index()], Value::Error(_)) {
                            return None;
                        }
                        member[0]
                    }
                }
            });
        }
        results
    }

    /// The variable that each operand and then each member of the list is, if it is one.
    fn group(&self, part: usize, list: usize) -> Vec<Option<usize>> {
        let (_, _, fixed) = self.specs[part].model.list(list);
        let operands = fixed.iter().map(|&expr| self.identity(part, expr));
        let members = self.members(part, list).map(|member| {
            let output = self.specs[member].model.outputs()[0];
            self.identity(member, output)
        });
        operands.chain(members).collect()
    }

    /// What every expression of every part is before the random variables have values.
    fn states(&self) -> Vec<Vec<Value>> {
        let mut states: Vec<Vec<Value>> = vec![Vec::new(); self.specs.len()];
        for part in self.order() {
            let model = &self.specs[part].model;
            let values: Vec<Value> = self.numbers[part].iter().map(|&n| self.values[n]).collect();
            let list = |list: usize, operands: &[Value]| {
                let (operation, width) = self.operation(part, list);
                let members: Vec<Vec<Value>> = (self.members(part, list))
                    .map(|member| {
                        let outputs = self.specs[member].model.outputs();
                        outputs.iter().map(|o| states[member][o.index()]).collect()
                    })
                    .collect();
                let error = Value::Error(Cause::Invalid);
                let is_error = |value: &Value| matches!(value, Value::Error(_));
                // Every one of them is read.
                let strict = |read: &[Value]| {
                    if read.iter().any(is_error) {
                        Some(error)
                    } else if read.contains(&Value::Random) {
                        Some(Value::Random)
                    } else {
                        None
                    }
                };
                let present = operands[0];
                if is_error(&present) || present == Value::Known(0) {
                    return error;
                }
                let firsts: Vec<Value> = members.iter().map(|outputs| outputs[0]).collect();
                let value = match operation {
                    ListOperation::Element => match operands[1] {
                        Value::Error(_) => error,
                        Value::Known(position) => match members.get(position as usize) {
                            None => error,
                            // Its error is the call's: the position is state.
                            Some(member) => member[0],
                        },
                        // A member whose value is an error cannot be selected.
                        Value::Random => Value::Random,
                    },
                    // Fewer than two members are no constraint, and are not read.
                    ListOperation::Unique
                        if {
                            let group = self.group(part, list);
                            let mut seen = BTreeSet::new();
                            let repeated = (group.iter().flatten())
                                .filter(|&&id| !seen.insert(id))
                                .count();
                            group.len() - repeated < 2
                        } =>
                    {
                        Value::Known(1)
                    }
                    _ => {
                        let read = [&operands[1..], &firsts].concat();
                        strict(&read).unwrap_or_else(|| {
                            let known = |value: &Value| match value {
                                Value::Known(value) => *value,
                                _ => unreachable!("all are known"),
                            };
                            let values = firsts.iter().map(known);
                            let mask = width.max_value();
                            Value::Known(match operation {
                                ListOperation::Sum => {
                                    values.fold(0u64, |a, b| a.wrapping_add(b)) & mask
                                }
                                ListOperation::Product => {
                                    values.fold(1u64, |a, b| a.wrapping_mul(b)) & mask
                                }
                                ListOperation::And => values.fold(mask, |a, b| a & b),
                                ListOperation::Or => values.fold(0, |a, b| a | b),
                                ListOperation::Xor => values.fold(0, |a, b| a ^ b),
                                ListOperation::Contains => {
                                    u64::from(values.into_iter().any(|v| v == known(&operands[1])))
                                }
                                // Only whether there is an error matters here: a
                                // solution is checked against the values themselves.
                                ListOperation::Unique => 1,
                                ListOperation::Element => unreachable!("matched above"),
                            })
                        })
                    }
                };
                match (present, value) {
                    (Value::Random, value) if !is_error(&value) => Value::Random,
                    (_, value) => value,
                }
            };
            states[part] = (0..model.nodes().len())
                .map(|at| state_value_with(model, &values, &list, model.expression(at)))
                .collect();
        }
        states
    }

    fn expected(&self) -> Expected {
        let states = self.states();
        let in_force: Vec<(usize, usize, Expr)> = (self.specs.iter().enumerate())
            .flat_map(|(part, spec)| {
                let constraints = spec.model.constraints();
                constraints
                    .filter(|&(id, _)| spec.enabled[spec.model.block(id).index()])
                    .map(move |(id, expr)| (part, id.index(), expr))
            })
            .collect();
        if let Some(&(part, constraint, _)) = (in_force.iter())
            .find(|&&(part, _, expr)| matches!(states[part][expr.index()], Value::Error(_)))
        {
            return Expected::Invalid(part, constraint);
        }
        let random: Vec<usize> = (0..self.values.len())
            .filter(|&at| self.values[at] == Value::Random)
            .collect();
        let bits: u32 = random.iter().map(|&at| self.widths[at].bits()).sum();
        assert!(bits <= 16, "{bits} random bits are too many");
        let solutions = (0..1u64 << bits)
            .filter_map(|mut code| {
                let mut assignment: Vec<u64> = (self.values.iter())
                    .map(|value| match value {
                        Value::Known(value) => *value,
                        _ => 0,
                    })
                    .collect();
                for &at in &random {
                    assignment[at] = code & self.widths[at].max_value();
                    code >>= self.widths[at].bits();
                }
                let results = self.evaluate(&states, &assignment);
                let holds = in_force
                    .iter()
                    .all(|&(part, _, expr)| results[part][expr.index()] == Some(1));
                holds.then_some(assignment)
            })
            .collect();
        Expected::Solutions(solutions)
    }

    fn solver(&self) -> (Solver, Vec<ModelId>) {
        let mut solver = Solver::new();
        let ids = self
            .specs
            .iter()
            .map(|spec| solver.add(spec.model.clone()))
            .collect();
        (solver, ids)
    }

    fn parts<'a>(&'a self, ids: &[ModelId]) -> Vec<Part<'a>> {
        (self.specs.iter().zip(ids))
            .map(|(spec, &model)| Part {
                model,
                values: &spec.values,
                enabled: &spec.enabled,
                links: &spec.links,
                priority: &[],
                member: spec.member,
                borrowed: &spec.borrowed,
            })
            .collect()
    }

    /// Solves the call `draws` times at most and checks each result, and that every
    /// solution comes. Returns what was expected.
    fn check(&self, seed: u64, description: &str) -> Expected {
        let expected = self.expected();
        let (mut solver, ids) = self.solver();
        let parts = self.parts(&ids);
        let mut generator = SplitMix64(seed);
        let mut random = move || generator.next();
        let mut seen = BTreeSet::new();
        let mut exact = true;
        let draws = match &expected {
            Expected::Solutions(all) => 30 * all.len().max(1),
            Expected::Invalid(..) => 1,
        };
        for _ in 0..draws {
            match (solver.solve(&parts, &mut random), &expected) {
                (
                    Err(SolveError::InvalidConstraint { part, constraint }),
                    &Expected::Invalid(expected_part, expected_constraint),
                ) => {
                    let found = (part, constraint.index());
                    let wanted = (expected_part, expected_constraint);
                    assert_eq!(found, wanted, "{description}");
                }
                (Ok(None), Expected::Solutions(all)) => {
                    assert!(all.is_empty(), "no solution found: {description} {all:?}");
                }
                (Ok(Some(solution)), Expected::Solutions(all)) => {
                    exact &= solution.approximate.is_none();
                    let mut assignment = vec![0; self.values.len()];
                    let mut values = solution.values.iter();
                    for numbers in &self.numbers {
                        for &number in numbers {
                            assignment[number] = *values.next().expect("a value per variable");
                        }
                    }
                    assert!(
                        all.contains(&assignment),
                        "{assignment:?} is no solution: {description} {all:?}"
                    );
                    seen.insert(assignment);
                }
                (found, expected) => {
                    panic!("{found:?} where {expected:?} is expected: {description}")
                }
            }
        }
        if let Expected::Solutions(all) = &expected
            && exact
        {
            assert_eq!(&seen, all, "solutions that never come: {description}");
        }
        expected
    }
}

/// Makes random calls with lists.
struct Generator {
    random: SplitMix64,
    specs: Vec<Spec>,
    /// The random bits spent.
    bits: u32,
    /// The lists with members of their own whose members are all there, which later
    /// parts can borrow from.
    closed: Vec<Source>,
}

/// A list to borrow from.
#[derive(Clone, Copy)]
struct Source {
    part: usize,
    list: usize,
    /// Its members' outputs are variables, as `unique` takes them.
    variables: bool,
}

/// A variable of an earlier part that a later one can link to.
#[derive(Clone, Copy)]
struct Target {
    part: usize,
    variable: usize,
    width: Width,
}

impl Generator {
    fn below(&mut self, count: u64) -> u64 {
        self.random.below(count)
    }

    /// A value for a variable of `width`, mostly random.
    fn value(&mut self, width: Width) -> Value {
        match self.below(40) {
            0 => Value::Error(Cause::Invalid),
            1..=8 => Value::Known(self.below(width.max_value() + 1)),
            _ if self.bits + width.bits() > 12 => Value::Known(self.below(width.max_value() + 1)),
            _ => {
                self.bits += width.bits();
                Value::Random
            }
        }
    }

    /// The part with one list of `operation` over values of `width`, and its members.
    fn list(
        &mut self,
        depth: u32,
        owner: &mut ModelBuilder,
        shared: &mut Shared,
        width: Width,
    ) -> Expr {
        let operation = ListOperation::ALL[self.below(ListOperation::ALL.len() as u64) as usize];
        let boolean = Width::BOOLEAN;
        let present = match self.below(5) {
            0 => shared.variable(self, owner, boolean),
            _ => owner.constant(boolean, 1),
        };
        let operands: Vec<Expr> = match operation {
            ListOperation::Unique => (0..self.below(3))
                .map(|_| shared.variable(self, owner, width))
                .collect(),
            ListOperation::Contains => vec![shared.variable(self, owner, width)],
            ListOperation::Element => {
                let width = Width::new(1 + self.below(3) as u32).unwrap();
                vec![shared.variable(self, owner, width)]
            }
            _ => Vec::new(),
        };
        let result = match operation {
            ListOperation::Unique | ListOperation::Contains => boolean,
            _ => width,
        };
        let list = owner.list(operation, result, present, &operands);
        let unique = operation == ListOperation::Unique;
        if !self.borrow(shared, list.index(), unique) {
            let member = Member {
                part: shared.part,
                list: list.index(),
            };
            for _ in 0..self.below(4) {
                self.member(depth, member, operation, width);
            }
            self.close(shared.part, list.index(), unique);
        }
        if self.below(4) != 0 {
            return list.expr();
        }
        // Another list over the same members, with a result of the same width.
        use ListOperation::*;
        let other = match operation {
            Element => Element,
            Unique if self.below(2) == 0 => Unique,
            Unique | Contains => Contains,
            _ => [Sum, Product, And, Or, Xor, Element][self.below(6) as usize],
        };
        let operands: Vec<Expr> = match other {
            Contains => vec![shared.variable(self, owner, width)],
            Element => {
                let width = Width::new(1 + self.below(3) as u32).unwrap();
                vec![shared.variable(self, owner, width)]
            }
            _ => Vec::new(),
        };
        let second = owner.list_over(list, other, result, present, &operands);
        // What borrows can name either list of the members, and so can what borrows
        // from them.
        match shared.borrowed.iter_mut().find(|b| b.list == list.index()) {
            Some(borrowed) if self.below(2) == 0 => borrowed.list = second.index(),
            Some(_) => {}
            None => self.close(shared.part, second.index(), other == ListOperation::Unique),
        }
        owner.xor(list.expr(), second.expr())
    }

    /// A sum of members, of the part that `shared` is of.
    fn sum(&mut self, builder: &mut ModelBuilder, shared: &mut Shared, width: Width) -> Expr {
        let present = builder.constant(Width::BOOLEAN, 1);
        let list = builder.list(ListOperation::Sum, width, present, &[]);
        if !self.borrow(shared, list.index(), false) {
            let member = Member {
                part: shared.part,
                list: list.index(),
            };
            for _ in 0..self.below(3) {
                self.member(0, member, ListOperation::Sum, width);
            }
            self.close(shared.part, list.index(), false);
        }
        list.expr()
    }

    fn close(&mut self, part: usize, list: usize, variables: bool) {
        self.closed.push(Source {
            part,
            list,
            variables,
        });
    }

    /// Sometimes has list `list` of the part borrow from a closed one, one of
    /// variables if `unique`.
    fn borrow(&mut self, shared: &mut Shared, list: usize, unique: bool) -> bool {
        let sources: Vec<Source> = (self.closed.iter())
            .filter(|source| source.part < shared.part && (source.variables || !unique))
            .copied()
            .collect();
        if sources.is_empty() || self.below(3) != 0 {
            return false;
        }
        let source = sources[self.below(sources.len() as u64) as usize];
        shared.borrowed.push(Borrowed {
            list,
            part: source.part,
            other: source.list,
        });
        true
    }

    /// A member of a list: a part whose output is one of its variables, or made of
    /// two, which can be a variable of an earlier part.
    fn member(&mut self, depth: u32, member: Member, operation: ListOperation, width: Width) {
        let number = self.specs.len();
        self.specs.push(Spec {
            model: Model::default(),
            values: Vec::new(),
            enabled: Vec::new(),
            links: Vec::new(),
            member: Some(member),
            borrowed: Vec::new(),
        });
        let mut builder = ModelBuilder::new();
        let mut shared = Shared::new(number);
        // Not in `unique`, whose members are variables: a list of one member is that
        // member, and would count as it.
        let nested = depth > 0 && operation != ListOperation::Unique && self.below(8) == 0;
        let mut value = if nested {
            // A list in a list, as of rows.
            self.sum(&mut builder, &mut shared, width)
        } else {
            shared.variable(self, &mut builder, width)
        };
        if !matches!(operation, ListOperation::Unique) && self.below(5) == 0 {
            let other = shared.variable(self, &mut builder, width);
            value = builder.add(value, other);
        }
        builder.output(value);
        self.specs[number].model = builder.finish();
        self.specs[number].values = shared.values;
        self.specs[number].links = shared.links;
        self.specs[number].borrowed = shared.borrowed;
    }
}

/// The variables and lists of the part that is being made.
struct Shared {
    part: usize,
    values: Vec<Value>,
    links: Vec<Link>,
    borrowed: Vec<Borrowed>,
}

impl Shared {
    fn new(part: usize) -> Shared {
        Shared {
            part,
            values: Vec::new(),
            links: Vec::new(),
            borrowed: Vec::new(),
        }
    }

    /// A variable of `width`: a new one, or in one of three one of an earlier part.
    fn variable(
        &mut self,
        generator: &mut Generator,
        builder: &mut ModelBuilder,
        width: Width,
    ) -> Expr {
        let targets: Vec<Target> = (generator.specs.iter().enumerate())
            .take(self.part)
            .flat_map(|(part, spec)| {
                (spec.model.variables().iter().enumerate()).map(move |(variable, &expr)| Target {
                    part,
                    variable,
                    width: spec.model.width(expr),
                })
            })
            .filter(|target| target.width == width)
            .collect();
        let variable = builder.variable(width);
        if !targets.is_empty() && generator.below(3) == 0 {
            let target = targets[generator.below(targets.len() as u64) as usize];
            self.links.push(Link {
                variable: variable.index(),
                part: target.part,
                other: target.variable,
            });
            self.values.push(Value::Error(Cause::Invalid));
        } else {
            let value = generator.value(width);
            self.values.push(value);
        }
        variable.expr()
    }
}

/// A random call: one or two parts with constraints over lists, as the class's part
/// and that of an iteration of a loop, and the members.
fn generate(seed: u64) -> (Call, String) {
    let mut generator = Generator {
        random: SplitMix64(seed),
        specs: Vec::new(),
        bits: 0,
        closed: Vec::new(),
    };
    let width = Width::new(1 + generator.below(2) as u32).unwrap();
    for _ in 0..1 + generator.below(4) / 3 {
        let number = generator.specs.len();
        generator.specs.push(Spec {
            model: Model::default(),
            values: Vec::new(),
            enabled: Vec::new(),
            links: Vec::new(),
            member: None,
            borrowed: Vec::new(),
        });
        let mut builder = ModelBuilder::new();
        let mut shared = Shared::new(number);
        for _ in 0..1 + generator.below(2) {
            let list = generator.list(1, &mut builder, &mut shared, width);
            let mut constraint = if builder.width(list) == Width::BOOLEAN && generator.below(4) != 0
            {
                match generator.below(3) {
                    0 => builder.not(list),
                    _ => list,
                }
            } else {
                let of = builder.width(list);
                let other = shared.variable(&mut generator, &mut builder, of);
                match generator.below(3) {
                    0 => builder.less_equal(list, other),
                    _ => builder.equal(list, other),
                }
            };
            if generator.below(5) == 0 {
                let guard = shared.variable(&mut generator, &mut builder, Width::BOOLEAN);
                constraint = builder.implies(guard, constraint);
            }
            let block = builder.block();
            builder.constraint(block, constraint);
        }
        let model = builder.finish();
        let spec = &mut generator.specs[number];
        spec.enabled = (0..model.blocks()).map(|_| true).collect();
        spec.model = model;
        spec.values = shared.values;
        spec.links = shared.links;
        spec.borrowed = shared.borrowed;
    }
    for spec in &mut generator.specs {
        if spec.enabled.len() != spec.model.blocks() {
            spec.enabled = vec![true; spec.model.blocks()];
        }
    }
    let mut description = format!("problem {seed}");
    for (part, spec) in generator.specs.iter().enumerate() {
        description += &format!(
            "\n part {part} borrows {:?} {:?}\n  nodes {:?}\n  constraints {:?} outputs {:?}\n  values {:?} links {:?}",
            spec.borrowed,
            spec.member,
            spec.model.nodes(),
            spec.model.constraints().collect::<Vec<_>>(),
            spec.model.outputs(),
            spec.values,
            spec.links,
        );
    }
    (Call::new(generator.specs), description)
}

#[test]
fn random_lists_have_the_solutions_that_their_operations_say() {
    use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};
    let [invalid, none, some] = [(); 3].map(|()| AtomicUsize::new(0));
    for_seeds(0..4000, |seed| {
        let (call, description) = generate(seed);
        let count = match call.check(seed, &description) {
            Expected::Invalid(..) => &invalid,
            Expected::Solutions(all) if all.is_empty() => &none,
            Expected::Solutions(_) => &some,
        };
        count.fetch_add(1, Relaxed);
    });
    // Each outcome is common enough to have been tested.
    for count in [invalid, none, some] {
        assert!(count.load(Relaxed) > 200, "{count:?}");
    }
}

/// A part with the variables that are random, a Boolean list over operands, and
/// members that each are one variable.
fn owner(random: usize, width: Width, make: impl Fn(&mut ModelBuilder, &[Expr]) -> Expr) -> Spec {
    let mut builder = ModelBuilder::new();
    let variables: Vec<Expr> = (0..random)
        .map(|_| builder.variable(width).expr())
        .collect();
    let constraint = make(&mut builder, &variables);
    let block = builder.block();
    builder.constraint(block, constraint);
    Spec {
        model: builder.finish(),
        values: vec![Value::Random; random],
        enabled: vec![true],
        links: Vec::new(),
        member: None,
        borrowed: Vec::new(),
    }
}

fn element(member: Member, width: Width, same_as: Option<(usize, usize)>) -> Spec {
    let mut builder = ModelBuilder::new();
    let variable = builder.variable(width).expr();
    builder.output(variable);
    Spec {
        model: builder.finish(),
        values: vec![Value::Random],
        enabled: Vec::new(),
        links: (same_as.into_iter())
            .map(|(part, other)| Link {
                variable: 0,
                part,
                other,
            })
            .collect(),
        member: Some(member),
        borrowed: Vec::new(),
    }
}

/// The number of solutions of the call, checked.
fn solutions(specs: Vec<Spec>) -> usize {
    let call = Call::new(specs);
    match call.check(1, "a call") {
        Expected::Solutions(all) => all.len(),
        other => panic!("{other:?}"),
    }
}

/// `unique {a, a[0]}` with `a` of two elements: `a[0]` is reached from the list's own
/// part and from a member, or from two members, and counts once (18.5.4).
#[test]
fn a_variable_that_unique_reaches_twice_counts_once() {
    let width = Width::new(2).unwrap();
    let list = |b: &mut ModelBuilder, operands: &[Expr]| {
        let present = b.constant(Width::BOOLEAN, 1);
        b.list(ListOperation::Unique, Width::BOOLEAN, present, operands)
            .expr()
    };
    let member = Member { part: 0, list: 0 };
    // The operand is `a[0]`, and so is the first member: `a[0] != a[1]`.
    let specs = vec![
        owner(1, width, list),
        element(member, width, Some((0, 0))),
        element(member, width, None),
    ];
    assert_eq!(solutions(specs), 12);
    // Two members are one variable.
    let specs = vec![
        owner(0, width, list),
        element(member, width, None),
        element(member, width, None),
        element(member, width, Some((1, 0))),
    ];
    assert_eq!(solutions(specs), 12);
    // `unique {a[0:2], a[1:3]}`: four variables, all different.
    let specs = vec![
        owner(0, width, list),
        element(member, width, None),
        element(member, width, None),
        element(member, width, None),
        element(member, width, Some((2, 0))),
        element(member, width, Some((3, 0))),
        element(member, width, None),
    ];
    assert_eq!(solutions(specs), 24);
    // Two parts with a list each, as two iterations of a loop, over `x` and one
    // element: `x != a[0]` and `x != a[1]`.
    let mut second = owner(1, width, list);
    second.links.push(Link {
        variable: 0,
        part: 0,
        other: 0,
    });
    let specs = vec![
        owner(1, width, list),
        second,
        element(member, width, None),
        element(Member { part: 1, list: 0 }, width, None),
    ];
    assert_eq!(solutions(specs), 4 * 3 * 3);
}

#[test]
fn an_empty_list_is_the_identity_of_its_operation() {
    let width = Width::new(4).unwrap();
    let mut builder = ModelBuilder::new();
    let present = builder.constant(Width::BOOLEAN, 1);
    let values: Vec<Expr> = (0..6).map(|_| builder.variable(width).expr()).collect();
    let flags: Vec<Expr> = (0..2)
        .map(|_| builder.variable(Width::BOOLEAN).expr())
        .collect();
    use ListOperation::*;
    for (&value, operation) in values.iter().zip([Sum, Product, And, Or, Xor]) {
        let list = builder.list(operation, width, present, &[]).expr();
        let equal = builder.equal(value, list);
        let block = builder.block();
        builder.constraint(block, equal);
    }
    let unique = builder.list(Unique, Width::BOOLEAN, present, &[]).expr();
    let contains = builder
        .list(Contains, Width::BOOLEAN, present, &[values[5]])
        .expr();
    for (&flag, list) in flags.iter().zip([unique, contains]) {
        let equal = builder.equal(flag, list);
        let block = builder.block();
        builder.constraint(block, equal);
    }
    let model = builder.finish();
    let mut values = [0, 1, 15, 0, 0, 7, 1, 0];
    assert!(model.accepts(&values));
    values[1] = 0;
    assert!(!model.accepts(&values));
}

#[test]
fn a_position_past_the_members_is_no_solution() {
    let width = Width::new(2).unwrap();
    let position = Width::new(3).unwrap();
    for count in 0..4 {
        let mut builder = ModelBuilder::new();
        let index = builder.variable(position).expr();
        let flag = builder.variable(Width::BOOLEAN).expr();
        let present = builder.constant(Width::BOOLEAN, 1);
        let chosen = builder
            .list(ListOperation::Element, width, present, &[index])
            .expr();
        let three = builder.constant(width, 3);
        let is_three = builder.equal(chosen, three);
        // As `b -> a[i] == 3`: any position where the flag is 0.
        let guarded = builder.implies(flag, is_three);
        let block = builder.block();
        builder.constraint(block, guarded);
        let owner = Spec {
            model: builder.finish(),
            values: vec![Value::Random; 2],
            enabled: vec![true],
            links: Vec::new(),
            member: None,
            borrowed: Vec::new(),
        };
        let mut specs = vec![owner];
        for _ in 0..count {
            let mut builder = ModelBuilder::new();
            let variable = builder.variable(width).expr();
            builder.output(variable);
            specs.push(Spec {
                model: builder.finish(),
                values: vec![Value::Random],
                enabled: Vec::new(),
                links: Vec::new(),
                member: Some(Member { part: 0, list: 0 }),
                borrowed: Vec::new(),
            });
        }
        let elements = 1usize << (2 * count);
        // The flag 0 with any position, or 1 with a position of a member that is 3.
        let expected = 8 * elements + count * elements / 4;
        assert_eq!(solutions(specs), expected, "{count} members");
    }
}

/// A member whose value is an error of the call cannot be selected, and is no error
/// where the position is random; where state gives its position it is.
#[test]
fn a_member_with_an_error_cannot_be_selected() {
    let width = Width::new(2).unwrap();
    let specs = |position: Value| {
        let mut builder = ModelBuilder::new();
        let index = builder.variable(width).expr();
        let present = builder.constant(Width::BOOLEAN, 1);
        let chosen = builder
            .list(ListOperation::Element, width, present, &[index])
            .expr();
        let one = builder.constant(width, 1);
        let is_one = builder.equal(chosen, one);
        let block = builder.block();
        builder.constraint(block, is_one);
        let owner = Spec {
            model: builder.finish(),
            values: vec![position],
            enabled: vec![true],
            links: Vec::new(),
            member: None,
            borrowed: Vec::new(),
        };
        let mut failed = element(Member { part: 0, list: 0 }, width, None);
        failed.values = vec![Value::Error(Cause::Invalid)];
        vec![
            owner,
            element(Member { part: 0, list: 0 }, width, None),
            failed,
        ]
    };
    assert_eq!(solutions(specs(Value::Random)), 1);
    // No member has a value: no solution, and no invalid constraint.
    let mut none = specs(Value::Random);
    none[1] = none[2].clone();
    assert_eq!(solutions(none), 0);
    let call = Call::new(specs(Value::Known(1)));
    assert!(matches!(call.expected(), Expected::Invalid(..)));
    call.check(1, "a state position at an error");
}

/// The conditions of `defined_where` combine strictly: a condition that random values
/// make, beside one that state makes 0, only excludes values.
#[test]
fn conditions_of_a_defined_value_combine_strictly() {
    let mut builder = ModelBuilder::new();
    let random = builder.variable(Width::BOOLEAN).expr();
    let state = builder.variable(Width::BOOLEAN).expr();
    let one = builder.constant(Width::BOOLEAN, 1);
    let value = builder.defined_where(&[random, state], one);
    let block = builder.block();
    builder.constraint(block, value);
    let spec = Spec {
        model: builder.finish(),
        values: vec![Value::Random, Value::Known(0)],
        enabled: vec![true],
        links: Vec::new(),
        member: None,
        borrowed: Vec::new(),
    };
    assert_eq!(solutions(vec![spec]), 0);
}

/// The members of a sum that is an operand of a sum are operands of that one, beside the
/// others: `d.sum() + x`.
#[test]
fn a_sum_of_members_is_part_of_the_sum_around_it() {
    let width = Width::new(2).unwrap();
    let owner = owner(1, width, |builder, variables| {
        let present = builder.constant(Width::BOOLEAN, 1);
        let list = builder.list(ListOperation::Sum, width, present, &[]).expr();
        let one = builder.constant(width, 1);
        let total = builder.sum(width, &[list, variables[0], one]);
        let wanted = builder.constant(width, 2);
        builder.equal(total, wanted)
    });
    let member = Member { part: 0, list: 0 };
    let elements = [element(member, width, None), element(member, width, None)];
    assert_eq!(solutions([vec![owner], elements.to_vec()].concat()), 16);
}

/// Which variables a walk reaches into the members of a list.
#[test]
fn reach_walks_into_the_members() {
    let width = Width::new(2).unwrap();
    let specs = vec![
        owner(1, width, |b, x| {
            let present = b.constant(Width::BOOLEAN, 1);
            let list = b.list(ListOperation::Sum, width, present, &[]).expr();
            b.equal(list, x[0])
        }),
        element(Member { part: 0, list: 0 }, width, None),
        element(Member { part: 0, list: 0 }, width, None),
    ];
    let call = Call::new(specs);
    let (mut solver, ids) = call.solver();
    let mut found = Vec::new();
    solver.reach(&call.parts(&ids), false, |at| {
        found.push((at.part, at.block, at.variable_part, at.variable));
    });
    found.sort_unstable();
    assert_eq!(found, [(0, 0, 0, 0), (0, 0, 1, 0), (0, 0, 2, 0)]);
}

/// Each variable whose error fails a call is one that a walk reaches while it is
/// random.
#[test]
fn reach_reports_every_variable_whose_error_fails_a_call_with_lists() {
    use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};
    let failing = AtomicUsize::new(0);
    for_seeds(0..1500, |seed| {
        let (call, description) = generate(seed);
        for at in 0..call.values.len() {
            // The call with variable `at` as `value`, wherever it stands.
            let with = |value| {
                let mut specs = call.specs.clone();
                for (spec, numbers) in specs.iter_mut().zip(&call.numbers) {
                    for (own, &number) in spec.values.iter_mut().zip(numbers) {
                        *own = match number == at {
                            true => value,
                            false => call.values[number],
                        };
                    }
                }
                specs
            };
            // Calls in which the error of this variable is what fails them.
            let invalid =
                |value| matches!(Call::new(with(value)).expected(), Expected::Invalid(..));
            if !invalid(Value::Error(Cause::Invalid)) || invalid(Value::Random) {
                continue;
            }
            failing.fetch_add(1, Relaxed);
            let mut specs = with(Value::Random);
            specs.iter_mut().for_each(|spec| spec.links.clear());
            let apart = Call {
                specs,
                numbers: call.numbers.clone(),
                values: call.values.clone(),
                widths: call.widths.clone(),
            };
            let (mut solver, ids) = apart.solver();
            let mut reached = false;
            solver.reach(&apart.parts(&ids), false, |found| {
                reached |= call.numbers[found.variable_part][found.variable] == at;
            });
            assert!(reached, "variable {at}: {description}");
        }
    });
    assert!(failing.load(Relaxed) > 100);
}

#[test]
fn a_model_with_lists_and_outputs_is_stored_as_bytes() {
    for seed in 0..200 {
        let (call, description) = generate(seed);
        for spec in &call.specs {
            let bytes = spec.model.to_bytes();
            let read = Model::from_bytes(&bytes);
            assert_eq!(read.nodes(), spec.model.nodes(), "{description}");
            assert_eq!(read.outputs(), spec.model.outputs(), "{description}");
            assert_eq!(read.to_bytes(), bytes, "{description}");
        }
    }
}

#[test]
fn a_part_that_is_no_member_is_refused() {
    let width = Width::new(2).unwrap();
    let list = owner(0, width, |b, _| {
        let present = b.constant(Width::BOOLEAN, 1);
        b.list(ListOperation::Unique, Width::BOOLEAN, present, &[])
            .expr()
    });
    let refused = |member: Spec| {
        let specs = [list.clone(), member];
        let mut solver = Solver::new();
        let parts: Vec<Part> = (specs.iter())
            .map(|spec| Part {
                model: solver.add(spec.model.clone()),
                values: &spec.values,
                enabled: &spec.enabled,
                links: &spec.links,
                priority: &[],
                member: spec.member,
                borrowed: &spec.borrowed,
            })
            .collect();
        let mut random = || 0;
        std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
            solver.solve(&parts, &mut random).map(|_| ())
        }))
        .is_err()
    };
    assert!(!refused(element(Member { part: 0, list: 0 }, width, None)));
    assert!(refused(element(Member { part: 1, list: 0 }, width, None)));
    assert!(refused(element(Member { part: 0, list: 1 }, width, None)));
    let mut silent = element(Member { part: 0, list: 0 }, width, None);
    silent.model = ModelBuilder::new().finish();
    silent.values.clear();
    assert!(refused(silent));
    // Its output is no variable, so `unique` could not count it once.
    let mut computed = ModelBuilder::new();
    let variable = computed.variable(width).expr();
    let double = computed.add(variable, variable);
    computed.output(double);
    let mut member = element(Member { part: 0, list: 0 }, width, None);
    member.model = computed.finish();
    assert!(refused(member));
}

/// `x inside {s}` with `x` the first variable of the owner and `s` its `members`.
fn contains(random: usize, width: Width) -> Spec {
    owner(random, width, |b, x| {
        let present = b.constant(Width::BOOLEAN, 1);
        b.list(ListOperation::Contains, Width::BOOLEAN, present, &x[..1])
            .expr()
    })
}

/// Members with known values are one set, which a solve draws from exactly, as it
/// does from a list of constants.
#[test]
fn members_with_known_values_are_drawn_from_exactly() {
    let width = Width::new(32).unwrap();
    let known: Vec<u64> = (0..300).map(|at| at * 0x00c0_ffed + 5).collect();
    let mut specs = vec![contains(1, width)];
    for &value in &known {
        let mut member = element(Member { part: 0, list: 0 }, width, None);
        member.values = vec![Value::Known(value)];
        specs.push(member);
    }
    let call = Call::new(specs);
    let (mut solver, ids) = call.solver();
    let mut generator = SplitMix64(7);
    let mut random = move || generator.next();
    for _ in 0..50 {
        let solution = solver.solve(&call.parts(&ids), &mut random).unwrap();
        let solution = solution.expect("solutions");
        assert!(solution.approximate.is_none());
        assert!(known.contains(&solution.values[0]), "{:?}", solution.values);
    }
}

/// `soft x inside {s}` with `s` state: `disable soft s` covers it, since the
/// constraint reads `s`, whose value is not to take its place before that is asked.
#[test]
fn disable_soft_sees_a_member_with_a_known_value() {
    let width = Width::new(2).unwrap();
    let mut builder = ModelBuilder::new();
    let x = builder.variable(width);
    let s = builder.variable(width);
    let present = builder.constant(Width::BOOLEAN, 1);
    let inside = builder.list(
        ListOperation::Contains,
        Width::BOOLEAN,
        present,
        &[x.expr()],
    );
    let block = builder.block();
    builder.soft(block, &[], inside.expr(), &[0]);
    builder.disable_soft(block, &[], &[s], &[1]);
    let owner = Spec {
        model: builder.finish(),
        values: vec![Value::Random, Value::Known(2)],
        enabled: vec![true],
        links: Vec::new(),
        member: None,
        borrowed: Vec::new(),
    };
    let member = element(Member { part: 0, list: 0 }, width, Some((0, 1)));
    let call = Call::new(vec![owner, member]);
    let (mut solver, ids) = call.solver();
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    let mut seen = BTreeSet::new();
    for _ in 0..80 {
        let solution = solver.solve(&call.parts(&ids), &mut random).unwrap();
        seen.insert(solution.expect("solutions").values[0]);
    }
    assert_eq!(seen.into_iter().collect::<Vec<_>>(), [0, 1, 2, 3]);
}

/// A part with a random `x`, a state `s` that is the second variable of part 0, and
/// `x inside {s}` over the members of list 0 of part 0, `soft` if asked and then
/// disabled for `s` if asked.
fn borrower(width: Width, soft: bool, disable: bool) -> Spec {
    let mut builder = ModelBuilder::new();
    let x = builder.variable(width);
    let s = builder.variable(width);
    let present = builder.constant(Width::BOOLEAN, 1);
    let inside = builder.list(
        ListOperation::Contains,
        Width::BOOLEAN,
        present,
        &[x.expr()],
    );
    let block = builder.block();
    if soft {
        builder.soft(block, &[], inside.expr(), &[0]);
    } else {
        builder.constraint(block, inside.expr());
    }
    if disable {
        builder.disable_soft(block, &[], &[s], &[1]);
    }
    Spec {
        model: builder.finish(),
        values: vec![Value::Random, Value::Error(Cause::Invalid)],
        enabled: vec![true],
        links: vec![Link {
            variable: 1,
            part: 0,
            other: 1,
        }],
        member: None,
        borrowed: vec![Borrowed {
            list: 0,
            part: 0,
            other: 0,
        }],
    }
}

/// Part 0 with `x inside {s}` over its own member `s`, which is state.
fn lender(width: Width) -> [Spec; 2] {
    let mut owner = contains(2, width);
    owner.values[1] = Value::Known(2);
    let member = element(Member { part: 0, list: 0 }, width, Some((0, 1)));
    [owner, member]
}

/// Without members, a list is the identity of its operation in its own width, also where
/// it borrows: no member fixes that width.
#[test]
fn borrowed_lists_of_an_empty_set_keep_their_widths() {
    let part = |width: u32| {
        let width = Width::new(width).unwrap();
        owner(1, width, |builder, variables| {
            let present = builder.constant(Width::BOOLEAN, 1);
            let all = builder.list(ListOperation::And, width, present, &[]);
            builder.equal(variables[0], all.expr())
        })
    };
    let borrowing = |width| Spec {
        borrowed: vec![Borrowed {
            list: 0,
            part: 0,
            other: 0,
        }],
        ..part(width)
    };
    // A member of a list of its own, which leaves the others empty: `join` shares only in a
    // call that has members.
    let width = Width::new(2).unwrap();
    let other = owner(0, width, |builder, _| {
        let present = builder.constant(Width::BOOLEAN, 1);
        let all = builder.list(ListOperation::Unique, Width::BOOLEAN, present, &[]);
        all.expr()
    });
    let member = element(Member { part: 3, list: 0 }, width, None);
    let specs = vec![part(2), borrowing(2), borrowing(3), other, member];
    assert_eq!(solutions(specs), 4);
}

/// What a part reads through a borrowed list is what `disable soft` and a walk see it
/// read.
#[test]
fn a_part_reads_the_members_that_it_borrows() {
    let width = Width::new(2).unwrap();
    let call = |soft, disable| {
        let [owner, member] = lender(width);
        let call = Call::new(vec![owner, member, borrower(width, soft, disable)]);
        let (mut solver, ids) = call.solver();
        let mut generator = SplitMix64(3);
        let mut random = move || generator.next();
        let mut seen = BTreeSet::new();
        for _ in 0..80 {
            let solution = solver.solve(&call.parts(&ids), &mut random).unwrap();
            seen.insert(solution.expect("solutions").values[3]);
        }
        seen.into_iter().collect::<Vec<_>>()
    };
    assert_eq!(call(false, false), [2]);
    assert_eq!(call(true, false), [2]);
    assert_eq!(call(true, true), [0, 1, 2, 3]);

    // A random `s`, which the walk from the borrower's constraint reaches as its own.
    let [mut owner, member] = lender(width);
    owner.values[1] = Value::Random;
    let mut walked = borrower(width, false, false);
    walked.links.clear();
    let call = Call::new(vec![owner, member, walked]);
    let (mut solver, ids) = call.solver();
    let mut parts = call.parts(&ids);
    parts[1].links = &[];
    let mut found = Vec::new();
    solver.reach(&parts, false, |at| {
        if at.part == 2 {
            found.push((at.variable_part, at.variable));
        }
    });
    found.sort_unstable();
    assert_eq!(found, [(1, 0), (2, 0)]);
}

#[test]
#[should_panic(expected = "has a part wait for itself")]
fn borrowing_from_an_owner_is_refused() {
    let width = Width::new(2).unwrap();
    let [owner, _] = lender(width);
    // A member of list 0 of part 0 whose own list borrows from that list.
    let mut member = borrower(width, false, false);
    member.member = Some(Member { part: 0, list: 0 });
    let mut builder = ModelBuilder::new();
    let x = builder.variable(width);
    let s = builder.variable(width);
    let present = builder.constant(Width::BOOLEAN, 1);
    let inside = builder.list(
        ListOperation::Contains,
        Width::BOOLEAN,
        present,
        &[x.expr()],
    );
    let block = builder.block();
    builder.constraint(block, inside.expr());
    builder.output(s.expr());
    member.model = builder.finish();
    let call = Call::new(vec![owner, member]);
    let (mut solver, ids) = call.solver();
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    let _ = solver.solve(&call.parts(&ids), &mut random);
}

/// Part 0 with `x inside {s}` and `s == x inside {s}` over two sets of members, and a
/// member of the first that borrows the second: it waits for that set's members, not
/// for part 0, which waits for it.
#[test]
fn a_member_borrows_another_list_of_its_owner() {
    let width = Width::new(2).unwrap();
    let mut builder = ModelBuilder::new();
    let x = builder.variable(width).expr();
    let present = builder.constant(Width::BOOLEAN, 1);
    let first = builder.list(ListOperation::Contains, Width::BOOLEAN, present, &[x]);
    let second = builder.list(ListOperation::Sum, width, present, &[]);
    let block = builder.block();
    builder.constraint(block, first.expr());
    let sum = builder.equal(second.expr(), x);
    builder.constraint(block, sum);
    let owner = Spec {
        model: builder.finish(),
        values: vec![Value::Random],
        enabled: vec![true],
        links: Vec::new(),
        member: None,
        borrowed: Vec::new(),
    };
    let mut builder = ModelBuilder::new();
    let present = builder.constant(Width::BOOLEAN, 1);
    let sum = builder.list(ListOperation::Sum, width, present, &[]);
    builder.output(sum.expr());
    let borrowing = Spec {
        model: builder.finish(),
        values: Vec::new(),
        enabled: Vec::new(),
        links: Vec::new(),
        member: Some(Member {
            part: 0,
            list: first.index(),
        }),
        borrowed: vec![Borrowed {
            list: 0,
            part: 0,
            other: second.index(),
        }],
    };
    let of_second = Member {
        part: 0,
        list: second.index(),
    };
    let mut member = element(of_second, width, None);
    member.values = vec![Value::Known(2)];
    assert_eq!(solutions(vec![owner, borrowing, member]), 1);
}

/// Part 0 as [`lender`] makes it, its member, and a [`borrower`] changed by `change`,
/// which is to be refused.
fn refused(change: impl FnOnce(&mut Spec)) {
    let width = Width::new(2).unwrap();
    let [owner, member] = lender(width);
    let mut borrowing = borrower(width, false, false);
    change(&mut borrowing);
    let call = Call::new(vec![owner, member]);
    let (mut solver, mut ids) = call.solver();
    ids.push(solver.add(borrowing.model.clone()));
    let mut parts = call.parts(&ids);
    parts.push(Part {
        model: ids[2],
        values: &borrowing.values,
        enabled: &borrowing.enabled,
        links: &borrowing.links,
        priority: &[],
        member: None,
        borrowed: &borrowing.borrowed,
    });
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    let _ = solver.solve(&parts, &mut random);
}

#[test]
#[should_panic(expected = "not from an earlier one")]
fn borrowing_from_the_part_itself_is_refused() {
    refused(|spec| spec.borrowed[0].part = 2);
}

#[test]
#[should_panic(expected = "not from an earlier one")]
fn borrowing_from_a_later_part_is_refused() {
    refused(|spec| spec.borrowed[0].part = 3);
}

#[test]
#[should_panic(expected = "which it does not have")]
fn borrowing_for_no_list_is_refused() {
    refused(|spec| spec.borrowed[0].list = 1);
}

#[test]
#[should_panic(expected = "which part 0 does not have")]
fn borrowing_from_no_list_is_refused() {
    refused(|spec| spec.borrowed[0].other = 1);
}

#[test]
#[should_panic(expected = "has not the outputs of a member")]
fn borrowing_members_of_another_width_is_refused() {
    refused(|spec| {
        let width = Width::new(3).unwrap();
        let mut builder = ModelBuilder::new();
        let x = builder.variable(width).expr();
        let s = builder.variable(Width::new(2).unwrap());
        let present = builder.constant(Width::BOOLEAN, 1);
        let inside = builder.list(ListOperation::Contains, Width::BOOLEAN, present, &[x]);
        let block = builder.block();
        builder.constraint(block, inside.expr());
        let _ = s;
        spec.model = builder.finish();
    });
}

/// `unique` counts a variable once and knows one only as a variable, so it takes no
/// borrowed member whose output is an expression.
#[test]
#[should_panic(expected = "its output is no variable")]
fn borrowing_an_expression_for_unique_is_refused() {
    let width = Width::new(2).unwrap();
    let make = |operation| {
        owner(0, width, move |b, _| {
            let present = b.constant(Width::BOOLEAN, 1);
            let result = match operation {
                ListOperation::Unique => Width::BOOLEAN,
                _ => Width::new(2).unwrap(),
            };
            let list = b.list(operation, result, present, &[]).expr();
            b.equal(list, list)
        })
    };
    let mut builder = ModelBuilder::new();
    let v = builder.variable(width).expr();
    let sum = builder.add(v, v);
    builder.output(sum);
    let member = Spec {
        model: builder.finish(),
        values: vec![Value::Random],
        enabled: Vec::new(),
        links: Vec::new(),
        member: Some(Member { part: 0, list: 0 }),
        borrowed: Vec::new(),
    };
    let mut borrowing = make(ListOperation::Unique);
    borrowing.borrowed = vec![Borrowed {
        list: 0,
        part: 0,
        other: 0,
    }];
    let call = Call::new(vec![make(ListOperation::Sum), member, borrowing]);
    let (mut solver, ids) = call.solver();
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    let _ = solver.solve(&call.parts(&ids), &mut random);
}

#[test]
#[should_panic(expected = "borrows from a list that borrows")]
fn borrowing_from_a_borrower_is_refused() {
    let width = Width::new(2).unwrap();
    let [owner, member] = lender(width);
    let mut second = borrower(width, false, false);
    second.borrowed[0].part = 2;
    let call = Call::new(vec![owner, member, borrower(width, false, false), second]);
    let (mut solver, ids) = call.solver();
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    let _ = solver.solve(&call.parts(&ids), &mut random);
}

#[test]
#[should_panic(expected = "borrows twice for one set of members")]
fn borrowing_twice_is_refused() {
    let width = Width::new(2).unwrap();
    let [owner, member] = lender(width);
    let mut twice = borrower(width, false, false);
    twice.borrowed.push(twice.borrowed[0]);
    let call = Call::new(vec![owner, member, twice]);
    let (mut solver, ids) = call.solver();
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    let _ = solver.solve(&call.parts(&ids), &mut random);
}

#[test]
#[should_panic(expected = "for a list that has members of its own")]
fn borrowing_beside_own_members_is_refused() {
    let width = Width::new(2).unwrap();
    let [owner, member] = lender(width);
    let own = element(Member { part: 2, list: 0 }, width, None);
    let call = Call::new(vec![owner, member, borrower(width, false, false), own]);
    let (mut solver, ids) = call.solver();
    let mut generator = SplitMix64(3);
    let mut random = move || generator.next();
    let _ = solver.solve(&call.parts(&ids), &mut random);
}

/// A `soft`, a `disable soft` and a `dist` act on a constraint over a list as on any
/// other: they see the members' variables.
#[test]
fn soft_constraints_and_distributions_see_the_members() {
    let width = Width::new(2).unwrap();
    // `soft d.sum() == 3`, `disable soft x` if asked, with `x` also the one element.
    let call = |disable: bool| {
        let mut builder = ModelBuilder::new();
        let x = builder.variable(width);
        let present = builder.constant(Width::BOOLEAN, 1);
        let sum = builder.list(ListOperation::Sum, width, present, &[]).expr();
        let three = builder.constant(width, 3);
        let wanted = builder.equal(sum, three);
        let block = builder.block();
        builder.soft(block, &[], wanted, &[0]);
        if disable {
            builder.disable_soft(block, &[], &[x], &[1]);
        }
        let owner = Spec {
            model: builder.finish(),
            values: vec![Value::Random],
            enabled: vec![true],
            links: Vec::new(),
            member: None,
            borrowed: Vec::new(),
        };
        let member = Member { part: 0, list: 0 };
        let call = Call::new(vec![owner, element(member, width, Some((0, 0)))]);
        let (mut solver, ids) = call.solver();
        let mut generator = SplitMix64(3);
        let mut random = move || generator.next();
        let mut seen = BTreeSet::new();
        for _ in 0..80 {
            let solution = solver.solve(&call.parts(&ids), &mut random).unwrap();
            seen.insert(solution.expect("solutions").values[0]);
        }
        seen.into_iter().collect::<Vec<_>>()
    };
    assert_eq!(call(false), [3]);
    assert_eq!(call(true), [0, 1, 2, 3]);

    // `d.sum() dist {1 := 1, 2 := 3}` over two elements.
    let mut builder = ModelBuilder::new();
    let present = builder.constant(Width::BOOLEAN, 1);
    let sum = builder.list(ListOperation::Sum, width, present, &[]).expr();
    let items = [1, 3].map(|weight| {
        let value = builder.constant(width, if weight == 1 { 1 } else { 2 });
        let weight = builder.constant(width, weight);
        builder.value_item(sum, value, weight)
    });
    let block = builder.block();
    builder.dist(block, &[], sum, &items);
    let owner = Spec {
        model: builder.finish(),
        values: Vec::new(),
        enabled: vec![true],
        links: Vec::new(),
        member: None,
        borrowed: Vec::new(),
    };
    let member = Member { part: 0, list: 0 };
    let elements = [element(member, width, None), element(member, width, None)];
    let call = Call::new([vec![owner], elements.to_vec()].concat());
    let (mut solver, ids) = call.solver();
    let mut generator = SplitMix64(5);
    let mut random = move || generator.next();
    let mut twos = 0;
    for _ in 0..4000 {
        let solution = solver.solve(&call.parts(&ids), &mut random).unwrap();
        let values = solution.expect("solutions").values;
        let sum = (values[0] + values[1]) % 4;
        assert!(sum == 1 || sum == 2, "{values:?}");
        twos += usize::from(sum == 2);
    }
    assert!((2850..3150).contains(&twos), "{twos}");
}

/// `q[p[i]] == i`. The positions are `p`, so an element has to count its position
/// once for each member: with `q` decided first, the fallback's search finds
/// repeated values of `q` only late, and takes many times the work.
#[test]
fn the_positions_of_elements_are_decided_before_their_members() {
    const COUNT: usize = 12;
    let width = Width::new(4).unwrap();
    let mut builder = ModelBuilder::new();
    let present = builder.constant(Width::BOOLEAN, 1);
    let positions: Vec<Expr> = (0..COUNT).map(|_| builder.variable(width).expr()).collect();
    for _ in 0..COUNT {
        builder.variable(width);
    }
    let block = builder.block();
    let mut first = None;
    for (number, &position) in positions.iter().enumerate() {
        let operands = [position];
        let element = match first {
            None => builder.list(ListOperation::Element, width, present, &operands),
            Some(of) => builder.list_over(of, ListOperation::Element, width, present, &operands),
        };
        first.get_or_insert(element);
        let number = builder.constant(width, number as u64);
        let equal = builder.equal(element.expr(), number);
        builder.constraint(block, equal);
    }
    let mut specs = vec![Spec {
        model: builder.finish(),
        values: vec![Value::Random; 2 * COUNT],
        enabled: vec![true],
        links: Vec::new(),
        member: None,
        borrowed: Vec::new(),
    }];
    let member = Member { part: 0, list: 0 };
    specs.extend((COUNT..2 * COUNT).map(|of| element(member, width, Some((0, of)))));
    let call = Call::new(specs);
    let (mut solver, ids) = call.solver();
    let parts = call.parts(&ids);
    let mut generator = SplitMix64(1);
    let mut random = move || generator.next();
    let spent = units_spent(|| {
        for _ in 0..4 {
            let found = solver.solve(&parts, &mut random).unwrap();
            let values = found.expect("a solution").values;
            let (p, q) = values[..2 * COUNT].split_at(COUNT);
            assert!(
                (0..COUNT).all(|i| q[p[i] as usize] == i as u64),
                "{values:?}"
            );
        }
    });
    // Without that, it is a thousand times this much.
    assert!(spent < 20_000_000, "{spent}");
}
