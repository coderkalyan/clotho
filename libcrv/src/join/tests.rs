// SPDX-License-Identifier: MIT

//! A random problem of [`reference`](crate::reference) split into two parts has the
//! solutions of the problem.

// `variable_in` takes a list of ranges, and a list of one range is meant as written.
#![allow(clippy::single_range_in_vec_init)]

use std::panic::{AssertUnwindSafe, catch_unwind};
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

use super::*;
use crate::model::{ConstraintId, DistItem, DistRange, Expr, Node, Per};
use crate::reference::{
    Answer, Problem, SplitMix64, answer, has_distribution_error, operands, state_value,
};
use crate::reference::{for_seeds, require};
use crate::request::{ModelId, Request, Value};
use crate::solver::{SolveError, Solver};
use crate::steps::heights;
use crate::width::Width;

/// One part of a split problem.
struct Side {
    model: Model,
    /// The number in the problem of each variable of the model.
    variables: Vec<usize>,
    /// The number in the problem of each constraint of the model.
    constraints: Vec<ConstraintId>,
    values: Vec<Value>,
    links: Vec<Link>,
}

/// `model` with up to two orderings between random variables, circles among them.
pub(crate) fn with_orderings(model: &Model, seed: u64) -> Model {
    let mut random = SplitMix64(seed.wrapping_add(0x5eed));
    let mut builder = ModelBuilder::new();
    builder.append(model, |_, _| None);
    for _ in 0..random.next() % 3 {
        let block = builder.block_id((random.next() % model.blocks() as u64) as u32);
        let count = model.variables().len() as u64;
        let mut some = || {
            let variables = 0..1 + random.next() % 2;
            variables
                .map(|_| builder.variable_at((random.next() % count) as u32))
                .collect::<Option<Vec<_>>>()
                .expect("a variable of the model")
        };
        let (before, after) = (some(), some());
        builder.solve_before(block.expect("a block of the model"), &before, &after);
    }
    builder.finish()
}

/// A problem in two parts: each constraint and ordering goes to one, a variable that
/// both use is linked, and a declaration of such a variable goes to either or both.
fn split(problem: &Problem, seed: u64) -> [Side; 2] {
    let model = &problem.model;
    let mut random = SplitMix64(seed);
    let mut side_of = Vec::new();
    for _ in model.constraints() {
        side_of.push(random.next() % 2);
    }
    let mut used = [0, 1].map(|side| {
        let mut used = vec![false; model.nodes().len()];
        for (id, expr) in model.constraints() {
            used[expr.index()] |= side_of[id.index()] == side;
        }
        // A distribution also needs what its constraint does not read.
        for dist in model.dists() {
            if side_of[dist.constraint.index()] == side {
                let items = dist.items.iter().flat_map(|item| {
                    let (low, high) = item.bounds.unzip();
                    [Some(item.weight), low, high].into_iter().flatten()
                });
                for expr in [Some(dist.expr), dist.guard]
                    .into_iter()
                    .flatten()
                    .chain(items)
                {
                    used[expr.index()] = true;
                }
            }
        }
        for at in (0..used.len()).rev() {
            if used[at] {
                for operand in operands(&model.nodes()[at].0) {
                    used[operand.index()] = true;
                }
            }
        }
        used
    });
    let ordered: Vec<u64> = model
        .orderings()
        .iter()
        .map(|_| random.next() % 2)
        .collect();
    for (ordering, &side) in model.orderings().iter().zip(&ordered) {
        for &number in ordering.before.iter().chain(&ordering.after) {
            used[side as usize][model.variables()[number as usize].index()] = true;
        }
    }
    for &variable in model.variables() {
        let at = variable.index();
        if !used[0][at] && !used[1][at] {
            used[(random.next() % 2) as usize][at] = true;
        }
    }
    let declarations: Vec<[bool; 2]> = (model.declared().iter())
        .map(|&(number, _)| {
            let at = model.variables()[number].index();
            match (used[0][at], used[1][at]) {
                (true, true) => {
                    [[true, false], [false, true], [true, true]][(random.next() % 3) as usize]
                }
                (first, second) => [first, second],
            }
        })
        .collect();
    let mut sides = [0, 1].map(|side| {
        let mut builder = ModelBuilder::new();
        let blocks: Vec<_> = (0..model.blocks()).map(|_| builder.block()).collect();
        let mut exprs: Vec<Option<Expr>> = vec![None; model.nodes().len()];
        let mut variables = Vec::new();
        for (at, (node, width)) in model.nodes().iter().enumerate() {
            // A declaration is made with its variable, below.
            if !used[side][at] {
                continue;
            }
            let expr = match *node {
                Node::Variable(number) => {
                    variables.push(number);
                    builder.variable(*width).expr()
                }
                _ => {
                    let node = node.map_operands(|each| exprs[each.index()].expect("used"));
                    builder.rebuild(&node, *width)
                }
            };
            exprs[at] = Some(expr);
        }
        for (&(number, inside), sides) in model.declared().iter().zip(&declarations) {
            if !sides[side] {
                continue;
            }
            let here = variables.iter().position(|&each| each == number);
            let here = here.expect("declared where it is used");
            let value = exprs[model.variables()[number].index()].expect("used");
            let mut node = model.node(inside).clone();
            let Node::Inside { value: of, .. } = &mut node else {
                panic!("a declaration is an `inside`");
            };
            *of = value;
            let inside = builder.rebuild(&node, Width::BOOLEAN);
            assert!(builder.declare(here, inside));
        }
        let mut constraints = Vec::new();
        for (id, expr) in model.constraints() {
            if side_of[id.index()] != side as u64 {
                continue;
            }
            let at = |expr: Expr| exprs[expr.index()].expect("used");
            let block = blocks[model.block(id).index()];
            let Some(dist) = model.dists().iter().find(|dist| dist.constraint == id) else {
                builder.constraint(block, at(expr));
                constraints.push(id);
                continue;
            };
            let items: Vec<DistItem> = (dist.items.iter())
                .map(|item| DistItem {
                    range: item.bounds.map_or(DistRange::Default, |(low, high)| {
                        let (low, high) = (at(low), at(high));
                        DistRange::Values { low, high }
                    }),
                    weight: at(item.weight),
                    per: if item.per_value {
                        Per::Value
                    } else {
                        Per::Range
                    },
                })
                .collect();
            let (guard, expr) = (dist.guard.map(at), at(dist.expr));
            if dist.signed {
                builder.dist_signed(block, guard, expr, &items);
            } else {
                builder.dist(block, guard, expr, &items);
            }
            constraints.push(id);
        }
        for (ordering, &at) in model.orderings().iter().zip(&ordered) {
            if at != side as u64 {
                continue;
            }
            let here = |list: &[u32]| {
                let numbers = list.iter().map(|&number| {
                    let here = variables.iter().position(|&each| each == number as usize);
                    builder.variable_at(here.expect("used") as u32)
                });
                numbers.collect::<Option<Vec<_>>>().expect("a variable")
            };
            let (before, after) = (here(&ordering.before), here(&ordering.after));
            builder.solve_before(blocks[ordering.block.index()], &before, &after);
        }
        let values = variables.iter().map(|&number| problem.values[number]);
        Side {
            values: values.collect(),
            model: builder.finish(),
            variables,
            constraints,
            links: Vec::new(),
        }
    });
    let [first, second] = &mut sides;
    for (variable, number) in second.variables.iter().enumerate() {
        if let Some(other) = first.variables.iter().position(|each| each == number) {
            second.links.push(Link {
                variable,
                part: 0,
                other,
            });
            // What a linked variable says about itself is ignored.
            second.values[variable] = Value::Error;
        }
    }
    sides
}

/// The parts of a call of `sides`, whose models are `ids`.
fn parts<'a>(sides: &'a [Side; 2], ids: [ModelId; 2], enabled: &'a [bool]) -> [Part<'a>; 2] {
    [0, 1].map(|side| Part {
        model: ids[side],
        values: &sides[side].values,
        enabled,
        links: &sides[side].links,
    })
}

/// A solver that has the models of `sides`.
fn solver_of(sides: &[Side; 2]) -> (Solver, [ModelId; 2]) {
    let mut solver = Solver::new();
    let ids = [0, 1].map(|side| solver.add(sides[side].model.clone()));
    (solver, ids)
}

fn call(solver: &mut Solver, parts: &[Part], seed: u64) -> Result<Option<Vec<u64>>, SolveError> {
    let mut generator = SplitMix64(seed);
    let mut random = move || generator.next();
    solver
        .solve(parts, &mut random)
        .map(|values| values.map(|values| values.to_vec()))
}

/// The values of all variables of `joined` for a solution of its model.
fn flat(joined: &Joined, solution: &[u64]) -> Vec<u64> {
    joined.variables.iter().map(|&n| solution[n]).collect()
}

#[test]
fn split_problems_have_the_solutions_of_the_whole() {
    let count = || AtomicUsize::new(0);
    let [invalid, disabled] = [(); 2].map(|()| [count(), count()]);
    let [links, without, ordered, circles] = [(); 4].map(|()| count());
    for_seeds(0..1000, |seed| {
        let mut problem = Problem::generate(seed);
        problem.model = with_orderings(&problem.model, seed);
        let sides = split(&problem, seed);
        let description = &problem.description;
        let whole = &problem.model;
        links.fetch_add(sides[1].links.len(), Relaxed);
        for (side, count) in sides.iter().zip(&disabled) {
            let mut blocks = side.constraints.iter().map(|&id| whole.block(id));
            let any = blocks.any(|block| !problem.enabled[block.index()]);
            count.fetch_add(usize::from(any), Relaxed);
        }

        // The first invalid constraint in the order of the parts.
        let error = sides.iter().enumerate().find_map(|(part, side)| {
            let at = side.constraints.iter().position(|&id| {
                let (_, expr) = whole.constraints().nth(id.index()).expect("a constraint");
                problem.enabled[whole.block(id).index()]
                    && (state_value(whole, &problem.values, expr) == Value::Error
                        || has_distribution_error(whole, &problem.values, id))
            });
            at.map(|constraint| (part, constraint))
        });
        // The solutions of the whole, as the parts give them.
        let expected = match answer(whole, problem.request()) {
            Answer::Invalid(_) => None,
            Answer::Solutions(solutions) => {
                let numbers = sides.iter().flat_map(|side| &side.variables);
                let numbers: Vec<usize> = numbers.copied().collect();
                let mut solutions: Vec<Vec<u64>> = (solutions.iter())
                    .map(|solution| numbers.iter().map(|&n| solution[n]).collect())
                    .collect();
                solutions.sort();
                Some(solutions)
            }
        };
        assert_eq!(error.is_some(), expected.is_none(), "{description}");

        let (mut solver, ids) = solver_of(&sides);
        let enabled = [&problem.enabled[..], &problem.enabled[..]].concat();
        let call_parts = parts(&sides, ids, &problem.enabled);
        if let Some(expected) = &expected {
            // The joined model has exactly these solutions.
            let models = sides.each_ref().map(|side| side.model.clone());
            let call_parts = parts(&sides, [ModelId(0), ModelId(1)], &problem.enabled);
            let joined = join(|id: ModelId| &models[id.index()], &call_parts);
            let mut values = Vec::new();
            let all = sides.iter().flat_map(|side| &side.values);
            for (&number, &value) in joined.variables.iter().zip(all) {
                if number == values.len() {
                    values.push(value);
                }
            }
            let request = Request {
                values: &values,
                enabled: &enabled,
            };
            let Answer::Solutions(solutions) = answer(&joined.model, request) else {
                panic!("the joined model is invalid\n{description}");
            };
            let mut solutions: Vec<_> = solutions.iter().map(|s| flat(&joined, s)).collect();
            solutions.sort();
            assert_eq!(&solutions, expected, "{description}");
            without.fetch_add(usize::from(expected.is_empty()), Relaxed);

            // The orderings of the parts are those of the whole: each variable is
            // solved in the same step.
            let whole_heights = heights(whole, problem.request(), &[]);
            let joined_heights = heights(&joined.model, request, &[]);
            assert_eq!(
                whole_heights.is_ok(),
                joined_heights.is_ok(),
                "{description}"
            );
            if let (Ok(whole_heights), Ok(joined_heights)) = (&whole_heights, &joined_heights) {
                let numbers = sides.iter().flat_map(|side| &side.variables);
                for (&number, &here) in numbers.zip(&joined.variables) {
                    assert_eq!(
                        whole_heights.get(number).unwrap_or(&0),
                        joined_heights.get(here).unwrap_or(&0),
                        "{description}"
                    );
                }
                ordered.fetch_add(usize::from(!whole_heights.is_empty()), Relaxed);
            }
        }
        let circular = expected.is_some() && heights(whole, problem.request(), &[]).is_err();

        for draw in 0..3 {
            let result = call(&mut solver, &call_parts, draw);
            match (&result, &expected) {
                (Err(SolveError::InvalidConstraint { part, constraint }), None) => {
                    let found = (*part, constraint.index());
                    assert_eq!(Some(found), error, "{description}");
                    invalid[*part].fetch_add(1, Relaxed);
                }
                (Err(SolveError::CircularOrder { part, block }), Some(_)) if circular => {
                    let orderings = sides[*part].model.orderings();
                    assert!(
                        orderings.iter().any(|each| each.block == *block),
                        "{description}"
                    );
                    assert!(problem.enabled[block.index()], "{description}");
                    circles.fetch_add(1, Relaxed);
                }
                (Ok(None), Some(solutions)) if !circular => {
                    assert!(solutions.is_empty(), "there are solutions\n{description}");
                }
                (Ok(Some(values)), Some(solutions)) if !circular => {
                    assert!(
                        solutions.contains(values),
                        "{values:?} is no solution\n{description}"
                    );
                }
                (Err(SolveError::LimitReached), Some(solutions))
                    if solutions.is_empty() && !circular => {}
                _ => panic!("{result:?} where {expected:?}\n{description}"),
            }
            // Neither a kept join nor its absence changes the result.
            let (mut fresh, ids) = solver_of(&sides);
            fresh.keep_at_most(0);
            let call_parts = parts(&sides, ids, &problem.enabled);
            assert_eq!(call(&mut fresh, &call_parts, draw), result, "{description}");
            assert_eq!(call(&mut fresh, &call_parts, draw), result, "{description}");
        }
    });
    let [invalid, disabled] = [invalid, disabled].map(|sides| sides.map(AtomicUsize::into_inner));
    let [links, without, ordered, circles] =
        [links, without, ordered, circles].map(AtomicUsize::into_inner);
    // Otherwise the problems would say little about parts.
    assert!(links > 500, "{links} links");
    assert!(invalid.iter().all(|&count| count > 50), "{invalid:?}");
    assert!(disabled.iter().all(|&count| count > 50), "{disabled:?}");
    assert!(without > 50, "{without} without solution");
    assert!(
        ordered > 100 && circles > 50,
        "{ordered} ordered, {circles} circles"
    );
}

fn width(bits: u32) -> Width {
    Width::new(bits).expect("a width from 1 to 64 bits")
}

/// Two objects of one class that share a `static` variable, and an inline constraint
/// on the variables of both, which also links to the second what that links to the
/// first. Declared values of either declaration apply.
#[test]
fn several_parts_share_variables() {
    let byte = width(8);
    // shared in 1..=20; own > shared
    let mut m = ModelBuilder::new();
    let shared = m.variable_in(byte, &[1..=20]).expr();
    let own = m.variable(byte).expr();
    let above = m.less(shared, own);
    let block = m.block();
    m.constraint(block, above);
    let class = m.finish();
    // shared in 15..=30; first + 1 == second
    let mut m = ModelBuilder::new();
    m.variable_in(byte, &[15..=30]);
    let [first, second] = [(); 2].map(|()| m.variable(byte).expr());
    let one = m.constant(byte, 1);
    let next = m.add(first, one);
    let equal = m.equal(next, second);
    let block = m.block();
    m.constraint(block, equal);
    let inline = m.finish();

    let mut solver = Solver::new();
    let class = solver.add(class);
    let inline = solver.add(inline);
    let link = |variable, part, other| Link {
        variable,
        part,
        other,
    };
    let second_links = [link(0, 0, 0)];
    let inline_links = [link(0, 1, 0), link(1, 0, 1), link(2, 1, 1)];
    let values = [Value::Random; 3];
    let part = |model, count, links| Part {
        model,
        values: &values[..count],
        enabled: &[true],
        links,
    };
    let call_parts = [
        part(class, 2, &[][..]),
        part(class, 2, &second_links),
        part(inline, 3, &inline_links),
    ];
    for seed in 0..100 {
        let values = call(&mut solver, &call_parts, seed).unwrap().unwrap();
        let [s, a, t, b, u, first, second] = values[..] else {
            panic!("seven values, not {values:?}");
        };
        assert!(s == t && t == u && (15..=20).contains(&s), "{values:?}");
        assert!(a > s && b > s, "{values:?}");
        assert!(a == first && b == second && a + 1 == b, "{values:?}");
    }
}

/// Two handles of one part that refer to one object, the second also to an object of
/// an earlier part: the three are one variable, with the constraints of each.
#[test]
fn variables_of_one_part_can_be_the_same() {
    let byte = width(8);
    let mut m = ModelBuilder::new();
    let own = m.variable_in(byte, &[10..=30]).expr();
    let twenty = m.constant(byte, 20);
    let below = m.less(own, twenty);
    let block = m.block();
    m.constraint(block, below);
    let object = m.finish();
    // p.x, q.x, y: p.x + q.x == y, q.x > 17
    let mut m = ModelBuilder::new();
    let [p, q, y] = [(); 3].map(|()| m.variable(byte).expr());
    let sum = m.add(p, q);
    let equal = m.equal(sum, y);
    let low = m.constant(byte, 17);
    let above = m.less(low, q);
    let block = m.block();
    m.constraint(block, equal);
    m.constraint(block, above);
    let container = m.finish();

    let mut solver = Solver::new();
    let object = solver.add(object);
    let container = solver.add(container);
    let link = |variable, part, other| Link {
        variable,
        part,
        other,
    };
    // Alone, q.x is p.x; with the object, p.x is its variable and q.x is p.x.
    let alone = [link(1, 0, 0)];
    let with_object = [link(0, 0, 0), link(1, 1, 0)];
    let values = [Value::Random; 3];
    let part = |model, count, links| Part {
        model,
        values: &values[..count],
        enabled: &[true],
        links,
    };
    for seed in 0..100 {
        let values = call(&mut solver, &[part(container, 3, &alone)], seed);
        let values = values.unwrap().unwrap();
        let [p, q, y] = values[..] else {
            panic!("three values, not {values:?}");
        };
        assert!(
            p == q && q > 17 && y == p.wrapping_add(q) & 0xff,
            "{values:?}"
        );

        let parts = [part(object, 1, &[][..]), part(container, 3, &with_object)];
        let values = call(&mut solver, &parts, seed).unwrap().unwrap();
        let [x, p, q, y] = values[..] else {
            panic!("four values, not {values:?}");
        };
        assert!(
            x == p && p == q && (18..20).contains(&q) && y == 2 * q,
            "{values:?}"
        );
    }
}

/// A link to a later variable of its own part has no meaning.
#[test]
fn a_link_to_a_later_variable_of_the_same_part_panics() {
    let mut m = ModelBuilder::new();
    m.variable(width(8));
    m.variable(width(8));
    let mut solver = Solver::new();
    let id = solver.add(m.finish());
    let part = Part {
        model: id,
        values: &[Value::Random; 2],
        enabled: &[],
        links: &[Link {
            variable: 0,
            part: 0,
            other: 1,
        }],
    };
    let called = catch_unwind(AssertUnwindSafe(|| {
        call(&mut solver, &[part], 0).unwrap();
    }));
    assert!(called.is_err());
}

/// The joins of the same models and links are one, and those that the limit drops are
/// made again.
#[test]
fn joins_are_kept_within_the_limit() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(8)).expr();
    let y = m.variable(width(8)).expr();
    let below = m.less(x, y);
    let block = m.block();
    m.constraint(block, below);
    let mut solver = Solver::new();
    let id = solver.add(m.finish());
    let values = [Value::Random; 2];
    let links = [0, 1].map(|variable| {
        [Link {
            variable,
            part: 0,
            other: variable,
        }]
    });
    let call_parts = |links| {
        let part = |links| Part {
            model: id,
            values: &values,
            enabled: &[true],
            links,
        };
        [part(&[]), part(links)]
    };
    for (links, kept) in links.iter().chain(&links).zip([1, 2, 2, 2]) {
        call(&mut solver, &call_parts(links), 0).unwrap();
        assert_eq!(solver.kept(), kept);
    }
    // A new join beyond the limit leaves only itself, and one that was dropped is
    // made again with the same result.
    let both = [links[0][0], links[1][0]];
    let before = call(&mut solver, &call_parts(&links[0]), 0);
    solver.keep_at_most(0);
    for links in [&both[..], &links[0]] {
        let result = call(&mut solver, &call_parts(links), 0);
        assert_eq!(solver.kept(), 1);
        assert!(links.len() == 2 || result == before);
    }
}

/// A mistake is reported with the part and the variable of that part. The value of a
/// linked variable is ignored, so it can be any.
#[test]
fn a_value_that_does_not_fit_is_named_by_its_part() {
    let mut m = ModelBuilder::new();
    m.variable(width(4));
    m.variable(width(4));
    let mut solver = Solver::new();
    let id = solver.add(m.finish());
    let link = [Link {
        variable: 0,
        part: 0,
        other: 0,
    }];
    let random = [Value::Random; 2];
    let good = Part {
        model: id,
        values: &random,
        enabled: &[],
        links: &[],
    };
    let ignored = [Value::Known(300), Value::Random];
    let linked = Part {
        values: &ignored,
        links: &link,
        ..good
    };
    assert!(call(&mut solver, &[good, linked], 0).unwrap().is_some());
    let wrong = Part {
        values: &[Value::Known(300), Value::Known(300)],
        ..linked
    };
    let action = AssertUnwindSafe(|| call(&mut solver, &[good, wrong], 0));
    let panic = catch_unwind(action).expect_err("a value that does not fit");
    let message = panic.downcast_ref::<String>().expect("a message");
    assert_eq!(message, "value 300 of variable 1 of part 1 does not fit");
}

#[test]
fn wrong_parts_panic() {
    let mut m = ModelBuilder::new();
    m.variable(width(4));
    m.variable(width(8));
    m.block();
    let mut solver = Solver::new();
    let id = solver.add(m.finish());
    let link = |variable, part, other| Link {
        variable,
        part,
        other,
    };
    let two = [Value::Random; 2];
    let good = Part {
        model: id,
        values: &two,
        enabled: &[true],
        links: &[],
    };
    let wrong: [(&str, &[Link]); 6] = [
        ("its own part", &[link(0, 1, 0)]),
        ("widths", &[link(0, 0, 1)]),
        ("no such variable", &[link(2, 0, 0)]),
        ("no such target", &[link(0, 0, 2)]),
        ("twice", &[link(0, 0, 0), link(0, 0, 0)]),
        ("descending", &[link(1, 0, 1), link(0, 0, 0)]),
    ];
    for (name, links) in wrong {
        let second = Part { links, ..good };
        let action = AssertUnwindSafe(|| call(&mut solver, &[good, second], 0));
        assert!(catch_unwind(action).is_err(), "{name}");
    }
    // Too many values in one part and too few in another.
    let three = [Value::Random; 3];
    let one = [Value::Random; 1];
    let parts = [
        Part {
            values: &three,
            ..good
        },
        Part {
            values: &one,
            ..good
        },
    ];
    let action = AssertUnwindSafe(|| call(&mut solver, &parts, 0));
    assert!(catch_unwind(action).is_err(), "lengths");
    let linked = [link(0, 0, 0)];
    let parts = [Part {
        links: &linked,
        ..good
    }];
    let action = AssertUnwindSafe(|| call(&mut solver, &parts, 0));
    assert!(catch_unwind(action).is_err(), "a link in the only part");
    assert_eq!(call(&mut solver, &[], 0), Ok(Some(Vec::new())));
    assert!(call(&mut solver, &[good, good], 0).unwrap().is_some());
}

/// A class with `rand bit s; rand bit [2:0] d; constraint c { s -> d == 0; }` and the
/// constraints of a call site, which refer to `s` and `d`, each with `solve s before d`
/// or the other way round if `order` says so.
struct Objects {
    solver: Solver,
    ids: [ModelId; 2],
}

impl Objects {
    /// `order` is for the class and the call site: `Some(true)` is `s` before `d`,
    /// `Some(false)` is `d` before `s`.
    fn new(order: [Option<bool>; 2]) -> Objects {
        let mut solver = Solver::new();
        let ids = order.map(|order| {
            let mut m = ModelBuilder::new();
            let s = m.variable(Width::BOOLEAN);
            let d = m.variable(width(3));
            let block = m.block();
            let zero = m.constant(width(3), 0);
            let is_zero = m.equal(d.expr(), zero);
            let implies = m.implies(s.expr(), is_zero);
            m.constraint(block, implies);
            match order {
                Some(true) => m.solve_before(block, &[s], &[d]),
                Some(false) => m.solve_before(block, &[d], &[s]),
                None => {}
            }
            solver.add(m.finish())
        });
        Objects { solver, ids }
    }

    fn call(&mut self, enabled: [bool; 2], seed: u64) -> Result<Option<Vec<u64>>, SolveError> {
        let links = [0, 1].map(|variable| Link {
            variable,
            part: 0,
            other: variable,
        });
        let values = [Value::Random; 2];
        let flags = enabled.map(|flag| [flag]);
        let parts = [0, 1].map(|part| Part {
            model: self.ids[part],
            values: &values,
            enabled: &flags[part],
            links: if part == 0 { &[] } else { &links },
        });
        call(&mut self.solver, &parts, seed)
    }

    /// How often `s` is 1.
    fn ones(&mut self, enabled: [bool; 2]) -> f64 {
        let ones: u64 = (0..4000)
            .map(|seed| self.call(enabled, seed).unwrap().unwrap()[0])
            .sum();
        ones as f64 / 4000.0
    }
}

/// An ordering of either part orders the variables that are linked, while its block
/// is enabled: `s` is 1 in half of the calls instead of in one of the 9 solutions.
#[test]
fn orderings_of_either_part_hold_across_links() {
    let near = |found: f64, expected: f64| {
        assert!((found - expected).abs() < 0.03, "{found}, not {expected}");
    };
    for order in [[Some(true), None], [None, Some(true)]] {
        let mut objects = Objects::new(order);
        near(objects.ones([true, true]), 0.5);
        // Without the ordering's block, its constraint is left in the other part.
        let ordering_off = order.map(|each| each.is_none());
        near(objects.ones(ordering_off), 1.0 / 9.0);
    }
    near(Objects::new([None, None]).ones([true, true]), 1.0 / 9.0);
}

/// A circle that only the joined model has is an error of the call.
#[test]
fn a_circle_across_parts_is_an_error() {
    let mut objects = Objects::new([Some(true), Some(false)]);
    let error = objects.call([true, true], 0).unwrap_err();
    let SolveError::CircularOrder { part, block } = error else {
        panic!("{error:?}");
    };
    assert!(part < 2 && block.index() == 0, "{error:?}");
    for enabled in [[true, false], [false, true]] {
        assert!(objects.call(enabled, 0).unwrap().is_some());
    }
}

/// A distribution of a part weighs a variable that is linked to one of an earlier
/// part: the constraints of `randomize() with { x dist {...}; }`.
#[test]
fn a_distribution_of_a_part_weighs_a_linked_variable() {
    let byte = width(8);
    let mut m = ModelBuilder::new();
    let x = m.variable(byte).expr();
    let limit = m.constant(byte, 16);
    let below = m.less(x, limit);
    require(&mut m, below);
    let class = m.finish();
    let mut m = ModelBuilder::new();
    let x = m.variable(byte).expr();
    let block = m.block();
    let [zero, three, four, top] = [0, 3, 4, 255].map(|value| m.constant(byte, value));
    let [one, nine] = [1, 9].map(|value| m.constant(byte, value));
    let item = |low, high, weight| DistItem {
        range: DistRange::Values { low, high },
        weight,
        per: Per::Range,
    };
    m.dist(
        block,
        None,
        x,
        &[item(zero, three, nine), item(four, top, one)],
    );
    let site = m.finish();

    let mut solver = Solver::new();
    let [class, site] = [class, site].map(|model| solver.add(model));
    let links = [Link {
        variable: 0,
        part: 0,
        other: 0,
    }];
    let values = [Value::Random];
    let part = |model, links| Part {
        model,
        values: &values,
        enabled: &[true],
        links,
    };
    let call_parts = [part(class, &[]), part(site, &links[..])];
    let low = (0..4000)
        .filter(|&seed| call(&mut solver, &call_parts, seed).unwrap().unwrap()[0] < 4)
        .count();
    assert!((3500..3700).contains(&low), "{low} of 4000");
}

/// The soft constraints of a later part have priority over those of an earlier one,
/// and its `disable soft` discards them, also through a link.
#[test]
fn a_later_part_has_priority_over_an_earlier_one() {
    let byte = width(8);
    // `soft x == 3; soft y == 5;`
    let mut m = ModelBuilder::new();
    let [x, y] = [(); 2].map(|()| m.variable(byte).expr());
    let block = m.block();
    for (variable, value) in [(x, 3), (y, 5)] {
        let value = m.constant(byte, value);
        let equal = m.equal(variable, value);
        m.soft(block, None, equal);
    }
    let class = m.finish();
    // `soft x == 4; disable soft y;`
    let mut m = ModelBuilder::new();
    let x = m.variable(byte).expr();
    let y = m.variable(byte);
    let block = m.block();
    let four = m.constant(byte, 4);
    let equal = m.equal(x, four);
    m.soft(block, None, equal);
    let disabling = m.block();
    m.disable_soft(disabling, None, &[y]);
    let site = m.finish();

    let mut solver = Solver::new();
    let [class, site] = [class, site].map(|model| solver.add(model));
    let links = [0, 1].map(|variable| Link {
        variable,
        part: 0,
        other: variable,
    });
    let values = [Value::Random; 2];
    let mut call_with = |first, second, links: &[Link], enabled: [bool; 2]| {
        let flags = |model| {
            if model == class {
                &[true][..]
            } else {
                &enabled[..]
            }
        };
        let part = |model, links| Part {
            model,
            values: &values,
            enabled: flags(model),
            links,
        };
        let values = call(&mut solver, &[part(first, &[]), part(second, links)], 0);
        values.unwrap().unwrap()[..2].to_vec()
    };
    let both = call_with(class, site, &links, [true, true]);
    assert!(both[0] == 4 && both[1] != 5, "{both:?}");
    assert_eq!(call_with(class, site, &links, [true, false]), [4, 5]);
    assert_eq!(call_with(class, site, &links, [false, false]), [3, 5]);
    // With the parts the other way round, the class is above and what it has is not
    // discarded.
    assert_eq!(call_with(site, class, &links, [true, true]), [3, 5]);
}
