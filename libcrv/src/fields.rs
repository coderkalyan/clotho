// SPDX-License-Identifier: MIT

//! A variable that is only read in separate fields is solved as one variable per
//! field.
//!
//! A packed structure (7.2.1) reaches a model as one variable whose members are read
//! as part-selects. Narrowing keeps the values of a variable as ranges and known bits,
//! which say little about the values of a field in the middle of it. With a variable
//! per field, the constraints are on whole variables. The solutions of the two models
//! correspond one to one, as the fields and the bits between them make up the
//! variable, so each is as likely as before.

use std::collections::BTreeSet;

use crate::evaluate::evaluate;
use crate::model::{BinaryOperator, Expr, Model, ModelBuilder, Node, UnaryOperator};
use crate::request::Value;
use crate::width::Width;

/// The bits of a variable from `shift` up, as many as `width` has.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
struct Piece {
    shift: u32,
    width: Width,
}

/// A model with variables split, and how its values go with those of the model that it
/// was made from.
#[derive(Clone, Debug)]
pub(crate) struct Fields {
    pub(crate) model: Model,
    /// For each variable of the original model, in order: its width and the pieces
    /// that are variables in its place, from bit 0 up, or none if it stays whole.
    variables: Vec<(Width, Box<[Piece]>)>,
}

impl Fields {
    /// Splits each variable of `model` that can be split; `None` if there is none.
    ///
    /// A variable can be split if every use of it reads a field at a constant position,
    /// the fields read are equal or apart, and nothing names the variable as a whole:
    /// no ordering, `disable soft` or declared set of values.
    pub(crate) fn of(model: &Model) -> Option<Fields> {
        let pieces = pieces(model)?;
        let variables: Vec<(Width, Box<[Piece]>)> = model
            .variables()
            .iter()
            .map(|&variable| model.width(variable))
            .zip(pieces)
            .collect();
        Some(Fields {
            model: rebuilt(model, &variables),
            variables,
        })
    }

    /// Writes into `split` the values of a call of the split model, given `values` of
    /// the original one.
    ///
    /// Panics if a known value does not fit its variable.
    pub(crate) fn values(&self, values: &[Value], split: &mut Vec<Value>) {
        split.clear();
        for (number, ((width, pieces), &value)) in self.variables.iter().zip(values).enumerate() {
            if let Value::Known(known) = value {
                assert!(
                    known <= width.max_value(),
                    "value {known} of variable {number} does not fit"
                );
            }
            if pieces.is_empty() {
                split.push(value);
            }
            split.extend(pieces.iter().map(|piece| match value {
                Value::Known(known) => Value::Known(known >> piece.shift & piece.width.max_value()),
                other => other,
            }));
        }
    }

    /// Writes into `solution` the values of the original variables, given those of the
    /// split model.
    pub(crate) fn solution(&self, split: &[u64], solution: &mut Vec<u64>) {
        solution.clear();
        let mut split = split.iter();
        let mut next = || *split.next().expect("a value per variable");
        for (_, pieces) in &self.variables {
            solution.push(if pieces.is_empty() {
                next()
            } else {
                pieces
                    .iter()
                    .fold(0, |whole, piece| whole | next() << piece.shift)
            });
        }
    }
}

/// The variable number and piece that `expr` reads, if it is a field at a constant
/// position: the low bits of a variable or of a variable shifted right.
fn field(model: &Model, constants: &[Option<u64>], expr: Expr) -> Option<(usize, Piece)> {
    let Node::Unary {
        operator: UnaryOperator::Truncate,
        operand,
    } = *model.node(expr)
    else {
        return None;
    };
    let (variable, shift) = match *model.node(operand) {
        Node::Variable(number) => (number, 0),
        _ => shifted(model, constants, operand)?,
    };
    let whole = model.width(model.variables()[variable]).bits();
    // What is above the variable is 0.
    let width = Width::new(model.width(expr).bits().min(whole - shift))?;
    Some((variable, Piece { shift, width }))
}

/// The variable number and amount of `expr`, if it is a variable shifted right by a
/// constant below its width.
fn shifted(model: &Model, constants: &[Option<u64>], expr: Expr) -> Option<(usize, u32)> {
    let Node::Binary {
        operator: BinaryOperator::ShiftRight,
        left,
        right,
    } = *model.node(expr)
    else {
        return None;
    };
    let Node::Variable(variable) = *model.node(left) else {
        return None;
    };
    let amount = u32::try_from(constants[right.index()]?).ok()?;
    (amount < model.width(left).bits()).then_some((variable, amount))
}

/// For each variable, the pieces to split it into, or none; `None` if all stay whole.
fn pieces(model: &Model) -> Option<Vec<Box<[Piece]>>> {
    let truncates = model.nodes().iter().any(|(node, _)| {
        matches!(
            node,
            Node::Unary {
                operator: UnaryOperator::Truncate,
                ..
            }
        )
    });
    if !truncates {
        return None;
    }
    // The values of the expressions that read no variable.
    let mut constants: Vec<Option<u64>> = Vec::with_capacity(model.nodes().len());
    for (node, width) in model.nodes() {
        let value = match node {
            Node::Variable(_) => None,
            _ => {
                let operand = |expr: Expr| (model.width(expr), constants[expr.index()]);
                evaluate(node, *width, &[], operand)
            }
        };
        constants.push(value);
    }

    let count = model.variables().len();
    let mut whole = vec![false; count];
    let mut fields = vec![BTreeSet::new(); count];
    // Whether `expr` is a variable, or one shifted, which only a field may read.
    let inner = |expr: Expr| match *model.node(expr) {
        Node::Variable(number) => Some(number),
        _ => shifted(model, &constants, expr).map(|(variable, _)| variable),
    };
    for (index, (node, _)) in model.nodes().iter().enumerate() {
        let expr = model.expression(index);
        let read = field(model, &constants, expr);
        if let Some((variable, piece)) = read {
            fields[variable].insert(piece);
        }
        for operand in node.operands() {
            let Some(variable) = inner(operand) else {
                continue;
            };
            let shift_of_it = matches!(*model.node(operand), Node::Variable(_))
                && shifted(model, &constants, expr).is_some();
            if read.is_none() && !shift_of_it {
                whole[variable] = true;
            }
        }
    }

    // What the model reads an expression for, beside the nodes.
    let constraints = model.constraints().map(|(_, expr)| expr);
    let dists = model.dists().iter().flat_map(|dist| dist.parts());
    let softs = model.softs().iter().map(|soft| soft.mentions);
    let guards = model.disables().iter().filter_map(|disable| disable.guard);
    for expr in constraints.chain(dists).chain(softs).chain(guards) {
        if let Some(variable) = inner(expr) {
            whole[variable] = true;
        }
    }
    let ordered = model.orderings().iter();
    let ordered = ordered.flat_map(|ordering| ordering.before.iter().chain(&ordering.after));
    let disabled = model
        .disables()
        .iter()
        .flat_map(|disable| &disable.variables);
    for &variable in ordered.chain(disabled) {
        whole[variable as usize] = true;
    }
    for &(variable, _) in model.declared() {
        whole[variable] = true;
    }

    let mut split = false;
    let pieces = (0..count).map(|number| {
        let width = model.width(model.variables()[number]).bits();
        let found = if whole[number] {
            Vec::new()
        } else {
            cover(&fields[number], width).unwrap_or_default()
        };
        split |= !found.is_empty();
        found.into_boxed_slice()
    });
    let pieces: Vec<_> = pieces.collect();
    split.then_some(pieces)
}

/// The `fields` and the bits between them, from bit 0 up to `width`; `None` if two
/// overlap or they are not more than one piece.
fn cover(fields: &BTreeSet<Piece>, width: u32) -> Option<Vec<Piece>> {
    let mut pieces = Vec::new();
    let mut end = 0;
    let gap = |from: u32, to: u32| Width::new(to - from).map(|width| Piece { shift: from, width });
    for &field in fields {
        if field.shift < end {
            return None;
        }
        pieces.extend(gap(end, field.shift));
        pieces.push(field);
        end = field.shift + field.width.bits();
    }
    pieces.extend(gap(end, width));
    (pieces.len() > 1).then_some(pieces)
}

/// `model` with the `pieces` of its variables in their place. Its constraints, blocks
/// and the rest have the same numbers.
fn rebuilt(model: &Model, variables: &[(Width, Box<[Piece]>)]) -> Model {
    // Constants first: the builder folds them again.
    let mut constants: Vec<Option<u64>> = Vec::with_capacity(model.nodes().len());
    for (node, width) in model.nodes() {
        let operand = |expr: Expr| (model.width(expr), constants[expr.index()]);
        let value = match node {
            Node::Variable(_) => None,
            _ => evaluate(node, *width, &[], operand),
        };
        constants.push(value);
    }
    let split = |number: usize| !variables[number].1.is_empty();
    // The expressions of each variable's pieces.
    let mut made: Vec<Vec<Expr>> = vec![Vec::new(); variables.len()];
    let mut builder = ModelBuilder::new();
    builder.append_replacing(model, |builder, index| {
        let expr = model.expression(index);
        if let Node::Variable(number) = *model.node(expr) {
            made[number] = variables[number]
                .1
                .iter()
                .map(|piece| builder.variable(piece.width).expr())
                .collect();
            // Nothing that is kept reads the variable as a whole.
            return made[number].first().copied();
        }
        if let Some((number, _)) = shifted(model, &constants, expr)
            && split(number)
        {
            return made[number].first().copied();
        }
        let (number, piece) = field(model, &constants, expr).filter(|&(v, _)| split(v))?;
        let at = variables[number].1.binary_search(&piece).expect("a piece");
        let read = made[number][at];
        let width = model.width(expr);
        Some(if piece.width == width {
            read
        } else {
            builder.zero_extend(read, width)
        })
    });
    builder.finish()
}

#[cfg(test)]
mod tests;
