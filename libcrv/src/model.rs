// SPDX-License-Identifier: MIT

//! Constraints as a graph of expressions.

use std::collections::hash_map::Entry;
use std::collections::{HashMap, HashSet};
use std::error::Error;
use std::fmt;
use std::ops::RangeInclusive;

use crate::dist::bit_ranges;
use crate::evaluate::evaluate;
use crate::set::Range;
use crate::width::Width;

/// An expression of the [`ModelBuilder`] that returned it, and of the [`Model`] that
/// builder finishes as.
///
/// An expression is an unsigned bit pattern of some [`Width`]; signedness is a
/// property of the operators.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct Expr(u32);

impl Expr {
    /// The number of the expression, from 0 in the order the expressions were made,
    /// for a caller that keeps expressions as integers.
    /// [`ModelBuilder::expression`] is the inverse.
    pub fn number(self) -> u32 {
        self.0
    }

    /// The number of the expression, from 0. An operand has a smaller number than
    /// the expressions that use it.
    pub(crate) fn index(self) -> usize {
        self.0 as usize
    }
}

/// A variable of a model.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct Variable {
    number: usize,
    expr: Expr,
}

impl Variable {
    /// The position of the variable's value in the values passed to and returned by
    /// the library, from 0 in the order the variables were made.
    pub fn index(self) -> usize {
        self.number
    }

    /// The variable as an operand.
    pub fn expr(self) -> Expr {
        self.expr
    }
}

/// A group of constraints that a call enables or disables together, as
/// `constraint_mode` does with a constraint block (18.9).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct BlockId(pub(crate) usize);

impl BlockId {
    /// The number of the block, from 0 in the order the blocks were made.
    /// [`ModelBuilder::block_id`] is the inverse.
    pub fn index(self) -> usize {
        self.0
    }
}

/// One `solve ... before` (18.5.9): the variables of `before` are solved before those
/// of `after`, while `block` is enabled. The variables are given by number.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct VariableOrdering {
    pub(crate) block: BlockId,
    pub(crate) before: Box<[u32]>,
    pub(crate) after: Box<[u32]>,
}

/// A constraint that is soft (18.5.13).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Soft {
    pub(crate) constraint: ConstraintId,
    /// The expression whose variables a `disable soft` looks for: that of the
    /// constraint without its condition.
    pub(crate) mentions: Expr,
}

/// A `disable soft` (18.5.13.2).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Disable {
    /// The number of constraints made before it: those are of lower priority.
    pub(crate) position: usize,
    pub(crate) block: BlockId,
    pub(crate) guard: Option<Expr>,
    /// Variable numbers.
    pub(crate) variables: Box<[u32]>,
}

/// One item of a distribution (18.5.3).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct DistItem {
    /// The values of the item.
    pub range: DistRange,
    /// The weight, an expression of any width whose value is read as unsigned. It
    /// must not depend on random variables in a call.
    pub weight: Expr,
    /// What the weight is given to.
    pub per: Per,
}

/// The values of a [`DistItem`].
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DistRange {
    /// From `low` to `high`, of the width of the expression; nothing if `low` is
    /// above `high`. A single value has `low` equal to `high`. The bounds must not
    /// depend on random variables in a call.
    Values {
        /// The least value.
        low: Expr,
        /// The greatest value.
        high: Expr,
    },
    /// Every value that no other item lists, as `default :/ w` has it.
    Default,
}

/// Whether the weight of a [`DistItem`] is that of each value or of the whole range.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Per {
    /// `:=`: the range weighs the weight times its number of values.
    Value,
    /// `:/`: the range weighs the weight.
    Range,
}

/// A distribution of a model, beside the constraint that says its expression has one
/// of its values.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Distribution {
    pub(crate) constraint: ConstraintId,
    pub(crate) guard: Option<Expr>,
    pub(crate) expr: Expr,
    pub(crate) signed: bool,
    pub(crate) items: Box<[Weighted]>,
}

impl Distribution {
    /// The condition, the expression and every weight and bound. If one of them is
    /// undefined, so is the distribution (18.5.3, 18.5.12).
    pub(crate) fn parts(&self) -> impl Iterator<Item = Expr> {
        let items = self.items.iter().flat_map(|item| {
            let (low, high) = item.bounds.unzip();
            [Some(item.weight), low, high].into_iter().flatten()
        });
        self.guard.into_iter().chain([self.expr]).chain(items)
    }
}

/// A [`DistItem`] as a model keeps it; no bounds are the default.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Weighted {
    pub(crate) bounds: Option<(Expr, Expr)>,
    pub(crate) weight: Expr,
    pub(crate) per_value: bool,
}

/// A constraint of a model.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct ConstraintId(pub(crate) usize);

impl ConstraintId {
    /// The number of the constraint, from 0 in the order the constraints were made.
    pub fn index(self) -> usize {
        self.0
    }
}

/// Defines an operator enum together with the list of its variants, so that the list
/// is complete.
macro_rules! operators {
    ($(#[$attribute:meta])* $name:ident { $($variant:ident,)* }) => {
        $(#[$attribute])*
        #[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
        pub(crate) enum $name {
            $($variant,)*
        }

        impl $name {
            /// Every operator, each at the position `operator as usize`.
            pub(crate) const ALL: &[$name] = &[$($name::$variant,)*];
        }
    };
}

operators! {
    /// An operator with one operand. Each is described at the [`ModelBuilder`] method
    /// of the same name.
    UnaryOperator {
        Not,
        ZeroExtend,
        SignExtend,
        Truncate,
        CountOnes,
    }
}

impl UnaryOperator {
    /// The name of the builder method.
    fn name(self) -> &'static str {
        use UnaryOperator::*;
        match self {
            Not => "not",
            ZeroExtend => "zero_extend",
            SignExtend => "sign_extend",
            Truncate => "truncate",
            CountOnes => "count_ones",
        }
    }
}

operators! {
    /// An operator with two operands. Each is described at the [`ModelBuilder`] method
    /// of the same name.
    BinaryOperator {
        Subtract,
        Multiply,
        DivideUnsigned,
        RemainderUnsigned,
        DivideSigned,
        RemainderSigned,
        And,
        Or,
        Xor,
        ShiftLeft,
        ShiftRight,
        ShiftRightSigned,
        Concat,
        Equal,
        Less,
        LessSigned,
        LogicalAnd,
        LogicalOr,
    }
}

impl BinaryOperator {
    /// The name of the builder method.
    fn name(self) -> &'static str {
        use BinaryOperator::*;
        match self {
            Subtract => "subtract",
            Multiply => "multiply",
            DivideUnsigned => "divide_unsigned",
            RemainderUnsigned => "remainder_unsigned",
            DivideSigned => "divide_signed",
            RemainderSigned => "remainder_signed",
            And => "and",
            Or => "or",
            Xor => "xor",
            ShiftLeft => "shift_left",
            ShiftRight => "shift_right",
            ShiftRightSigned => "shift_right_signed",
            Concat => "concat",
            Equal => "equal",
            Less => "less",
            LessSigned => "less_signed",
            LogicalAnd => "logical_and",
            LogicalOr => "logical_or",
        }
    }

    /// Whether exchanging the operands never changes the result.
    fn is_commutative(self) -> bool {
        use BinaryOperator::*;
        matches!(
            self,
            Multiply | And | Or | Xor | Equal | LogicalAnd | LogicalOr
        )
    }
}

/// What an expression is. Its width is [`Model::width`].
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub(crate) enum Node {
    /// The variable with this number.
    Variable(usize),
    /// A constant that fits the width of the expression.
    Constant(u64),
    /// An operator with one operand.
    Unary {
        /// The operator.
        operator: UnaryOperator,
        /// Its operand.
        operand: Expr,
    },
    /// An operator with two operands.
    Binary {
        /// The operator.
        operator: BinaryOperator,
        /// The first operand, the high part of a concatenation.
        left: Expr,
        /// The second operand, the amount of a shift.
        right: Expr,
    },
    /// `then` if `condition` is 1 and `otherwise` if it is 0.
    Select {
        /// A Boolean.
        condition: Expr,
        /// The result if the condition is 1.
        then: Expr,
        /// The result if the condition is 0.
        otherwise: Expr,
    },
    /// Whether `value` is in one of the ranges.
    Inside {
        /// The value looked for.
        value: Expr,
        /// Nonempty ranges in ascending order that neither overlap nor touch.
        ranges: Box<[Range]>,
    },
    /// The entry at `index`.
    Table {
        /// The position of the entry, from 0.
        index: Expr,
        /// Constants that fit the width of the expression.
        entries: Box<[u64]>,
    },
    /// Whether the operands, at least two and in ascending order here, are all
    /// different.
    Unique(Box<[Expr]>),
    /// The sum of at least two operands, in ascending order here.
    Sum(Box<[Expr]>),
}

impl Node {
    /// The expressions the node uses, in the order it holds them.
    pub(crate) fn operands(&self) -> impl Iterator<Item = Expr> {
        let (fixed, list): ([Option<Expr>; 3], &[Expr]) = match self {
            Node::Variable(_) | Node::Constant(_) => ([None; 3], &[]),
            Node::Unary { operand, .. } => ([Some(*operand), None, None], &[]),
            Node::Binary { left, right, .. } => ([Some(*left), Some(*right), None], &[]),
            Node::Select {
                condition,
                then,
                otherwise,
            } => ([Some(*condition), Some(*then), Some(*otherwise)], &[]),
            Node::Inside { value, .. } => ([Some(*value), None, None], &[]),
            Node::Table { index, .. } => ([Some(*index), None, None], &[]),
            Node::Unique(operands) | Node::Sum(operands) => ([None; 3], operands),
        };
        fixed.into_iter().flatten().chain(list.iter().copied())
    }
}

impl Node {
    /// The operands that the value depends on, where `known` gives those whose value
    /// is certain: with a known condition, only the selected operand of `?:` counts
    /// (11.4.11), so the other one is left out.
    pub(crate) fn relevant_operands(
        &self,
        known: impl Fn(Expr) -> Option<u64>,
    ) -> impl Iterator<Item = Expr> {
        let ignored = self.ignored_operand(known);
        self.operands()
            .filter(move |&operand| Some(operand) != ignored)
    }

    /// The operand that [`relevant_operands`](Self::relevant_operands) leaves out,
    /// if there is one.
    pub(crate) fn ignored_operand(&self, known: impl Fn(Expr) -> Option<u64>) -> Option<Expr> {
        match *self {
            Node::Select {
                condition,
                then,
                otherwise,
            } if then != otherwise => known(condition)
                .map(|value| if value == 1 { otherwise } else { then })
                // The condition counts even if it is also that operand.
                .filter(|&ignored| ignored != condition),
            _ => None,
        }
    }
}

impl Node {
    /// The node with `map` applied to each operand.
    pub(crate) fn map_operands(&self, map: impl Fn(Expr) -> Expr) -> Node {
        let mut node = self.clone();
        match &mut node {
            Node::Variable(_) | Node::Constant(_) => {}
            Node::Unary { operand, .. } => *operand = map(*operand),
            Node::Binary { left, right, .. } => (*left, *right) = (map(*left), map(*right)),
            Node::Select {
                condition,
                then,
                otherwise,
            } => (*condition, *then, *otherwise) = (map(*condition), map(*then), map(*otherwise)),
            Node::Inside { value, .. } => *value = map(*value),
            Node::Table { index, .. } => *index = map(*index),
            Node::Unique(operands) | Node::Sum(operands) => {
                operands.iter_mut().for_each(|each| *each = map(*each));
            }
        }
        node
    }
}

/// The first operator that a [`ModelBuilder`] was given a wrong operand for.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub struct ModelError {
    /// The name of the builder method.
    pub operator: &'static str,
    /// The position of the wrong operand, from 0, among the method's expressions and
    /// constants. In a list of operands, ranges or entries it is the position in the
    /// list; see [`OperandError::Empty`] for a list without any. It is 0 for a width,
    /// block or operator that does not exist.
    pub operand: usize,
    /// What is wrong with it.
    pub problem: OperandError,
}

/// What is wrong with an operand.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub enum OperandError {
    /// The operand has width `found` where `expected` is required.
    Mismatch {
        /// The required width.
        expected: Width,
        /// The width of the operand.
        found: Width,
    },
    /// The constant does not fit its width.
    DoesNotFit {
        /// The constant.
        value: u64,
        /// The width it has to fit.
        width: Width,
    },
    /// A bound of a signed range is outside the two's complement numbers of the
    /// width.
    DoesNotFitSigned {
        /// The bound.
        value: i64,
        /// The width it has to fit.
        width: Width,
    },
    /// A table has no entries, or a [`variable_in`](ModelBuilder::variable_in) no
    /// values. [`ModelError::operand`] is then the position of the empty list: 1
    /// after the index of a table, and 0 for the values of a variable.
    Empty,
    /// A distribution has more than one default, or one that weighs each value.
    Default,
    /// An extension to a smaller width or a truncation to a larger one.
    Resize {
        /// The width of the operand.
        from: Width,
        /// The width asked for.
        to: Width,
    },
    /// The operands of a concatenation have more than 64 bits together.
    ConcatTooWide {
        /// The width of the high part.
        high: Width,
        /// The width of the low part.
        low: Width,
    },
    /// A number of bits that is not from 1 to 64.
    NotAWidth(u32),
    /// No expression has this [`Expr::number`].
    NoExpression(u32),
    /// No block has this [`BlockId::index`].
    NoBlock(u32),
    /// No variable has this [`Variable::index`].
    NoVariable(u32),
    /// The number stands for no operator. Only a caller of [`ModelBuilder::fail`]
    /// that numbers the operators reports this.
    NoOperator(u32),
}

impl fmt::Display for ModelError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        use OperandError::{NoBlock, NoOperator, NotAWidth};
        write!(f, "`{}`", self.operator)?;
        if !matches!(self.problem, NotAWidth(_) | NoBlock(_) | NoOperator(_)) {
            write!(f, ", operand {}", self.operand)?;
        }
        f.write_str(": ")?;
        match self.problem {
            NotAWidth(bits) => write!(f, "width {bits} is not from 1 to 64"),
            OperandError::NoExpression(number) => {
                write!(f, "no expression has the number {number}")
            }
            NoBlock(number) => write!(f, "no block has the number {number}"),
            OperandError::NoVariable(number) => {
                write!(f, "no variable has the number {number}")
            }
            NoOperator(number) => write!(f, "no operator has the number {number}"),
            OperandError::Mismatch { expected, found } => write!(
                f,
                "width {} where {} is required",
                found.bits(),
                expected.bits()
            ),
            OperandError::DoesNotFit { value, width } => {
                write!(f, "{value} does not fit width {}", width.bits())
            }
            OperandError::DoesNotFitSigned { value, width } => {
                write!(f, "{value} does not fit signed width {}", width.bits())
            }
            OperandError::Empty => f.write_str("the list of values is empty"),
            OperandError::Default => {
                f.write_str("there can be one default, which weighs its whole range")
            }
            OperandError::Resize { from, to } => write!(
                f,
                "width {} cannot be changed to {} by this operator",
                from.bits(),
                to.bits()
            ),
            OperandError::ConcatTooWide { high, low } => write!(
                f,
                "widths {} and {} give more than 64 bits",
                high.bits(),
                low.bits()
            ),
        }
    }
}

impl Error for ModelError {}

/// The variables and constraints of a problem. It does not change and says nothing
/// about how values are drawn.
#[derive(Clone, Debug, Default)]
pub struct Model {
    /// Each node with its width, operands before the nodes that use them.
    nodes: Vec<(Node, Width)>,
    variables: Vec<Expr>,
    /// The number of each variable made with [`ModelBuilder::variable_in`] and the
    /// Boolean that says whether it has one of its values, ascending.
    declared: Vec<(usize, Expr)>,
    constraints: Vec<(Expr, BlockId)>,
    orderings: Vec<VariableOrdering>,
    /// In the order of their constraints.
    dists: Vec<Distribution>,
    /// In the order of their constraints.
    softs: Vec<Soft>,
    /// In the order they were made.
    disables: Vec<Disable>,
    /// The number of blocks.
    blocks: usize,
}

impl Model {
    /// What `expr` is. Panics if the model has no such expression.
    pub(crate) fn node(&self, expr: Expr) -> &Node {
        &self.nodes[expr.index()].0
    }

    /// The width of `expr`. Panics if the model has no such expression.
    pub(crate) fn width(&self, expr: Expr) -> Width {
        self.nodes[expr.index()].1
    }

    /// Every expression's node and width, at its [`Expr::index`], so operands come
    /// before the expressions that use them.
    pub(crate) fn nodes(&self) -> &[(Node, Width)] {
        &self.nodes
    }

    /// The variables, in the order they were made.
    pub(crate) fn variables(&self) -> &[Expr] {
        &self.variables
    }

    /// The Booleans that hold while a variable is random, each with the number of the
    /// variable, in the order of the variables. A variable of joined models can have
    /// more than one. They are not among the
    /// [`constraints`](Self::constraints).
    pub(crate) fn declared(&self) -> &[(usize, Expr)] {
        &self.declared
    }

    /// The expression with this [`Expr::index`], which the model has to have.
    pub(crate) fn expression(&self, index: usize) -> Expr {
        debug_assert!(index < self.nodes.len());
        // Every index of a model fits, as `ModelBuilder::push` checks.
        Expr(index as u32)
    }

    /// The constraints, in the order they were made.
    pub(crate) fn constraints(&self) -> impl Iterator<Item = (ConstraintId, Expr)> {
        let constraints = self.constraints.iter().enumerate();
        constraints.map(|(number, &(expr, _))| (ConstraintId(number), expr))
    }

    /// The block of a constraint.
    pub(crate) fn block(&self, constraint: ConstraintId) -> BlockId {
        self.constraints[constraint.0].1
    }

    /// This model with `guard || constraint` in place of each constraint listed with a
    /// guard, and the weights of its distribution applying only where the guard is 0:
    /// what a `disable soft` under a random condition makes of the soft constraints it
    /// may discard (18.5.13.2). A constraint can be listed more than once.
    pub(crate) fn relaxed(&self, relaxations: &[(ConstraintId, Expr)]) -> Model {
        let shared = self.nodes.iter().enumerate();
        let shared = shared.map(|(index, node)| (node.clone(), self.expression(index)));
        let mut builder = ModelBuilder {
            model: self.clone(),
            shared: shared.collect(),
            error: None,
        };
        for &(constraint, guard) in relaxations {
            let (expr, block) = builder.model.constraints[constraint.0];
            let either = builder.logical_or(guard, expr);
            builder.model.constraints[constraint.0] = (either, block);
            let dists = &builder.model.dists;
            if let Ok(at) = dists.binary_search_by_key(&constraint.0, |dist| dist.constraint.0) {
                let mut holds = builder.logical_not(guard);
                if let Some(other) = builder.model.dists[at].guard {
                    holds = builder.logical_and(holds, other);
                }
                builder.model.dists[at].guard = Some(holds);
            }
        }
        builder.finish().expect("the guards are Boolean")
    }

    /// The soft constraints, in ascending priority.
    pub(crate) fn softs(&self) -> &[Soft] {
        &self.softs
    }

    /// Whether a constraint is soft.
    pub(crate) fn is_soft(&self, constraint: ConstraintId) -> bool {
        self.softs
            .binary_search_by_key(&constraint.index(), |soft| soft.constraint.index())
            .is_ok()
    }

    /// The `disable soft` items, in the order they were made.
    pub(crate) fn disables(&self) -> &[Disable] {
        &self.disables
    }

    /// The distributions, in the order of their constraints.
    pub(crate) fn dists(&self) -> &[Distribution] {
        &self.dists
    }

    /// The distribution of a constraint, if it has one.
    pub(crate) fn find_dist(&self, constraint: ConstraintId) -> Option<&Distribution> {
        let found = self
            .dists
            .binary_search_by_key(&constraint.index(), |dist| dist.constraint.index());
        found.ok().map(|at| &self.dists[at])
    }

    /// The distribution of a constraint that has one.
    pub(crate) fn dist(&self, constraint: ConstraintId) -> &Distribution {
        self.find_dist(constraint)
            .expect("a constraint with a distribution")
    }

    /// The variable orderings, in the order they were made.
    pub(crate) fn orderings(&self) -> &[VariableOrdering] {
        &self.orderings
    }

    /// The number of blocks.
    pub(crate) fn blocks(&self) -> usize {
        self.blocks
    }

    /// Whether every constraint holds, that is, is defined and 1, for these values of
    /// the variables, given in the order they were made.
    ///
    /// This is the answer of a call in which no variable is random, such as
    /// `randomize(null)` (18.11.1), so the values declared with
    /// [`variable_in`](ModelBuilder::variable_in) do not matter.
    ///
    /// Panics if there is not one value per variable or a value does not fit its
    /// width.
    pub fn accepts(&self, values: &[u64]) -> bool {
        assert_eq!(values.len(), self.variables.len(), "wrong number of values");
        for (number, (&expr, &value)) in self.variables.iter().zip(values).enumerate() {
            let fits = value <= self.width(expr).max_value();
            assert!(fits, "value {value} of variable {number} does not fit");
        }
        let results = self.values_up_to(self.nodes.len(), values, |_| None);
        self.constraints
            .iter()
            .all(|(expr, _)| results[expr.index()] == Some(1))
    }

    /// Whether `expr` divides by what may be 0 or reads past the end of a table.
    pub(crate) fn can_be_undefined(&self, expr: Expr) -> bool {
        use BinaryOperator::{DivideSigned, DivideUnsigned, RemainderSigned, RemainderUnsigned};
        let mut seen = HashSet::new();
        let mut left = vec![expr];
        while let Some(expr) = left.pop() {
            if !seen.insert(expr.index()) {
                continue;
            }
            let node = self.node(expr);
            match *node {
                Node::Binary {
                    operator: DivideUnsigned | DivideSigned | RemainderUnsigned | RemainderSigned,
                    right,
                    ..
                } if !matches!(*self.node(right), Node::Constant(value) if value != 0) => {
                    return true;
                }
                Node::Table { .. } => return true,
                _ => left.extend(node.operands()),
            }
        }
        false
    }

    /// The values of the first `count` expressions when the variables have the values
    /// of `values`, except for those of which `decided` has it. `None` is undefined.
    pub(crate) fn values_up_to(
        &self,
        count: usize,
        values: &[u64],
        decided: impl Fn(Expr) -> Option<Option<u64>>,
    ) -> Vec<Option<u64>> {
        let mut results: Vec<Option<u64>> = Vec::with_capacity(count);
        for (node, width) in &self.nodes[..count] {
            let operand = |expr: Expr| (self.width(expr), results[expr.index()]);
            let result = decided(self.expression(results.len()))
                .unwrap_or_else(|| evaluate(node, *width, values, operand));
            results.push(result);
        }
        results
    }
}

/// What [`ModelBuilder::checked`] requires of two operands.
enum Rule {
    /// The second has the width of the first.
    SameWidth,
    /// Both are Booleans.
    Booleans,
}

/// Makes a [`Model`], one expression at a time. A Boolean is an expression of width
/// 1.
///
/// Asking for an expression that is already there returns the existing [`Expr`]. So
/// that equal expressions are found, the operands of commutative operators are put in
/// ascending order, and [`inside`](Self::inside) sorts and joins its ranges. The graph
/// is otherwise what the caller wrote, except that some methods are defined by other
/// expressions: [`add`](Self::add), [`not_equal`](Self::not_equal) and its like,
/// extending or truncating to the operand's own width, and [`sum`](Self::sum) and
/// [`unique`](Self::unique) of fewer than two operands.
///
/// A wrong operand does not panic. The builder records the first such error, returns
/// an arbitrary valid expression, and [`finish`](Self::finish) reports the error, so
/// that a caller has one check to make. An [`Expr`] or [`BlockId`] of another builder
/// that is out of range here does panic.
///
/// A division or remainder by 0 and a [`table`](Self::table) index past the end are
/// *undefined*: the LRM makes them evaluation errors in a constraint (11.4.3, 18.3,
/// 18.5.12), and they can depend on random values. An operator with an undefined
/// operand is undefined, except as [`logical_and`](Self::logical_and),
/// [`logical_or`](Self::logical_or), [`implies`](Self::implies) and
/// [`select`](Self::select) say. A constraint holds only if it is defined and 1.
#[derive(Default)]
pub struct ModelBuilder {
    model: Model,
    /// The expression of each node, so that equal nodes are shared. It is only looked
    /// up and never iterated, so nothing depends on hash order.
    shared: HashMap<(Node, Width), Expr>,
    error: Option<ModelError>,
}

impl ModelBuilder {
    /// A builder with nothing in it.
    pub fn new() -> Self {
        Self::default()
    }

    /// A new variable: a value that the constraints refer to and that is not a
    /// constant. A model does not say which variables are random.
    pub fn variable(&mut self, width: Width) -> Variable {
        let number = self.model.variables.len();
        let expr = self.push(Node::Variable(number), width);
        self.model.variables.push(expr);
        Variable { number, expr }
    }

    /// A [`variable`](Self::variable) that takes only the values of `ranges` while it
    /// is random, as an active random variable of an enumerated type takes only its
    /// named constants (18.3). In a call where it is not random it can hold any value
    /// of its width.
    ///
    /// The ranges may be in any order, and one whose start is above its end is empty.
    /// There has to be at least one value, and each has to fit `width`.
    pub fn variable_in(&mut self, width: Width, ranges: &[RangeInclusive<u64>]) -> Variable {
        let name = "variable_in";
        let variable = self.variable(width);
        if let Some(ranges) = self.join_fitting(name, width, ranges) {
            if ranges.is_empty() {
                self.record(name, 0, OperandError::Empty);
            }
            let value = variable.expr;
            let inside = self.push(Node::Inside { value, ranges }, Width::BOOLEAN);
            self.model.declared.push((variable.number, inside));
        }
        variable
    }

    /// Declares that the variable with this number has only the values for which
    /// `inside` holds while it is random. `false`, and nothing is declared, unless
    /// `inside` is a nonempty membership of that variable and the variables come in
    /// ascending order.
    pub(crate) fn declare(&mut self, number: usize, inside: Expr) -> bool {
        let Some(&variable) = self.model.variables.get(number) else {
            return false;
        };
        let last = self.model.declared.last();
        let fits = last.is_none_or(|&(last, _)| last < number)
            && matches!(self.model.node(inside), Node::Inside { value, ranges }
                if *value == variable && !ranges.is_empty());
        if fits {
            self.model.declared.push((number, inside));
        }
        fits
    }

    /// The constant `value`, which has to fit `width`.
    pub fn constant(&mut self, width: Width, value: u64) -> Expr {
        if value > width.max_value() {
            return self.fail("constant", 0, OperandError::DoesNotFit { value, width });
        }
        self.push(Node::Constant(value), width)
    }

    /// The width of `expr`.
    pub fn width(&self, expr: Expr) -> Width {
        self.model.width(expr)
    }

    /// The expression with this [`Expr::number`], or `None` if the builder has none.
    pub fn expression(&self, number: u32) -> Option<Expr> {
        let count = self.model.nodes.len();
        ((number as usize) < count).then_some(Expr(number))
    }

    /// The model as far as it is made.
    pub(crate) fn model(&self) -> &Model {
        &self.model
    }

    /// The expression that the method for `node` makes with `width`. The operands of
    /// `node` have to be expressions of this builder; a variable is a new one.
    pub(crate) fn rebuild(&mut self, node: &Node, width: Width) -> Expr {
        use BinaryOperator::*;
        use UnaryOperator::*;
        match *node {
            Node::Variable(_) => self.variable(width).expr,
            Node::Constant(value) => self.constant(width, value),
            Node::Unary { operator, operand } => match operator {
                Not => self.not(operand),
                CountOnes => self.count_ones(operand, width),
                ZeroExtend | SignExtend | Truncate => self.resize(operator, operand, width),
            },
            Node::Binary {
                operator,
                left,
                right,
            } => match operator {
                ShiftLeft | ShiftRight | ShiftRightSigned => self.shift(operator, left, right),
                Concat => self.concat(left, right),
                _ => self.apply(operator, left, right),
            },
            Node::Select {
                condition,
                then,
                otherwise,
            } => self.select(condition, then, otherwise),
            Node::Inside { value, ref ranges } => {
                let ranges = ranges.iter().map(|range| range.low..=range.high);
                self.inside(value, &ranges.collect::<Vec<_>>())
            }
            Node::Table { index, ref entries } => self.table(index, width, entries),
            Node::Unique(ref operands) => self.unique(operands),
            Node::Sum(ref operands) => self.sum(width, operands),
        }
    }

    /// Adds the blocks, constraints, distributions, soft constraints, `disable soft`
    /// items, orderings and declared values of `model` after those here.
    /// Variable `n` of it becomes variable `same(n)` here, which has to have its
    /// width, or else a new one. Returns the variable that each became.
    pub(crate) fn append(
        &mut self,
        model: &Model,
        mut same: impl FnMut(usize) -> Option<usize>,
    ) -> Vec<usize> {
        let first_block = self.model.blocks;
        self.model.blocks += model.blocks;
        let mut variables = Vec::with_capacity(model.variables.len());
        let mut exprs: Vec<Expr> = Vec::with_capacity(model.nodes.len());
        for (node, width) in &model.nodes {
            let expr = if let Node::Variable(number) = *node {
                let (number, expr) = match same(number) {
                    Some(there) => (there, self.model.variables[there]),
                    None => {
                        let new = self.variable(*width);
                        (new.number, new.expr)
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
        let constraints = model.constraints.iter();
        let constraints = constraints
            .map(|&(expr, BlockId(block))| (exprs[expr.index()], BlockId(first_block + block)));
        self.model.constraints.extend(constraints);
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

    /// A new block without constraints.
    pub fn block(&mut self) -> BlockId {
        self.model.blocks += 1;
        BlockId(self.model.blocks - 1)
    }

    /// Adds `count` blocks without constraints.
    pub(crate) fn add_blocks(&mut self, count: usize) {
        self.model.blocks += count;
    }

    /// The block with this [`BlockId::index`], or `None` if the builder has none.
    pub fn block_id(&self, number: u32) -> Option<BlockId> {
        let number = number as usize;
        (number < self.model.blocks).then_some(BlockId(number))
    }

    /// Requires `expr`, a Boolean, to hold while `block` is enabled.
    pub fn constraint(&mut self, block: BlockId, expr: Expr) -> ConstraintId {
        assert!(block.0 < self.model.blocks, "a block of another builder");
        self.require("constraint", 0, expr, Width::BOOLEAN);
        self.model.constraints.push((expr, block));
        ConstraintId(self.model.constraints.len() - 1)
    }

    /// [`constraint`](Self::constraint) that is soft (18.5.13): `guard -> expr`, or
    /// `expr` without a guard, holds unless it contradicts the hard constraints or
    /// soft ones of higher priority. A soft constraint made later has a higher
    /// priority than one made earlier, so the caller makes them in ascending priority
    /// (18.5.13.1).
    pub fn soft(&mut self, block: BlockId, guard: Option<Expr>, expr: Expr) -> ConstraintId {
        let holds = match guard {
            Some(guard) => self.implies(guard, expr),
            None => expr,
        };
        let constraint = self.constraint(block, holds);
        self.model.softs.push(Soft {
            constraint,
            mentions: expr,
        });
        constraint
    }

    /// A [`dist`](Self::dist) whose values are a [`soft`](Self::soft) constraint.
    /// Its weights apply if it is kept.
    pub fn soft_dist(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        let constraint = self.dist(block, guard, expr, items);
        self.model.softs.push(Soft {
            constraint,
            mentions: expr,
        });
        constraint
    }

    /// [`soft_dist`](Self::soft_dist) with the expression and the bounds read as two's
    /// complement numbers.
    pub fn soft_dist_signed(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        let constraint = self.dist_signed(block, guard, expr, items);
        self.model.softs.push(Soft {
            constraint,
            mentions: expr,
        });
        constraint
    }

    /// Discards, while `block` is enabled and `guard`, if there is one, is 1, every
    /// soft constraint made before that mentions one of `variables` (18.5.13.2),
    /// other than in its condition. With a guard that depends on random variables,
    /// each of them becomes `soft (guard || constraint)`.
    ///
    /// Panics if the builder does not have the block or a variable.
    pub fn disable_soft(&mut self, block: BlockId, guard: Option<Expr>, variables: &[Variable]) {
        let variables = variables
            .iter()
            .map(|v| u32::try_from(v.number).expect("fewer variables than expressions"))
            .collect();
        if let Some(guard) = guard
            && !self.require("disable_soft", 0, guard, Width::BOOLEAN)
        {
            return;
        }
        let position = self.model.constraints.len();
        let added = self.add_disable(Disable {
            position,
            block,
            guard,
            variables,
        });
        assert!(added, "a block or variable of another builder");
    }

    /// Adds `soft` if the builder has its constraint and expression and it comes after
    /// the others.
    pub(crate) fn add_soft(&mut self, soft: Soft) -> bool {
        let last = self.model.softs.last().map(|s| s.constraint.0);
        let fits = soft.constraint.0 < self.model.constraints.len()
            && last.is_none_or(|last| last < soft.constraint.0);
        if fits {
            self.model.softs.push(soft);
        }
        fits
    }

    /// Adds `disable` if the builder has what it refers to and it comes after the
    /// others.
    pub(crate) fn add_disable(&mut self, disable: Disable) -> bool {
        let guard_fits = disable
            .guard
            .is_none_or(|guard| self.width(guard) == Width::BOOLEAN);
        let last = self.model.disables.last().map(|d| d.position);
        let count = self.model.variables.len();
        let fits = guard_fits
            && disable.block.0 < self.model.blocks
            && disable.position <= self.model.constraints.len()
            && last.is_none_or(|last| last <= disable.position)
            && disable.variables.iter().all(|&v| (v as usize) < count);
        if fits {
            self.model.disables.push(disable);
        }
        fits
    }

    /// Requires, while `block` is enabled and `guard`, if there is one, is 1, that
    /// `expr` has a value of one of the `items` with a weight above 0, and weighs
    /// these values as `expr dist { items }` does (18.5.3). There is at least one
    /// item, and at most one default, which weighs its whole range.
    pub fn dist(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        self.distribution(block, guard, expr, false, items)
    }

    /// [`dist`](Self::dist) with the expression and the bounds read as two's
    /// complement numbers.
    pub fn dist_signed(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        self.distribution(block, guard, expr, true, items)
    }

    fn distribution(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        signed: bool,
        items: &[DistItem],
    ) -> ConstraintId {
        let items: Box<[Weighted]> = items
            .iter()
            .map(|item| Weighted {
                bounds: match item.range {
                    DistRange::Values { low, high } => Some((low, high)),
                    DistRange::Default => None,
                },
                weight: item.weight,
                per_value: item.per == Per::Value,
            })
            .collect();
        let member = self.member(guard, expr, signed, &items);
        let constraint = self.constraint(block, member);
        self.model.dists.push(Distribution {
            constraint,
            guard,
            expr,
            signed,
            items,
        });
        constraint
    }

    /// The Boolean that says that `expr` may have its value under a distribution:
    /// it is in an item with a weight above 0, or the guard is 0. Without such an
    /// item it is 0.
    fn member(
        &mut self,
        guard: Option<Expr>,
        expr: Expr,
        signed: bool,
        items: &[Weighted],
    ) -> Expr {
        let width = self.width(expr);
        let defaults: Vec<&Weighted> = items.iter().filter(|i| i.bounds.is_none()).collect();
        if items.is_empty() {
            return self.fail("dist", 0, OperandError::Empty);
        }
        if defaults.len() > 1 || defaults.iter().any(|item| item.per_value) {
            return self.fail("dist", 0, OperandError::Default);
        }
        for (position, item) in items.iter().enumerate() {
            if let Some((low, high)) = item.bounds
                && !(self.require("dist", position, low, width)
                    && self.require("dist", position, high, width))
            {
                return self.placeholder();
            }
        }
        // Constant ranges are kept as one list, which is drawn from exactly.
        let mut weighted = Vec::new();
        let mut listed = Vec::new();
        let (mut any, mut in_list) = (None, None);
        for item in items {
            let Some((low, high)) = item.bounds else {
                continue;
            };
            let constant = |m: &Self, e: Expr| match *m.model.node(e) {
                Node::Constant(value) => Some(value),
                _ => None,
            };
            let bounds = constant(self, low).zip(constant(self, high));
            if let (Some((low, high)), Some(weight)) = (bounds, constant(self, item.weight)) {
                for range in bit_ranges(width, signed, low, high) {
                    let range = range.low..=range.high;
                    listed.push(range.clone());
                    if weight > 0 {
                        weighted.push(range);
                    }
                }
                continue;
            }
            let (below, above) = if signed {
                (
                    self.less_equal_signed(low, expr),
                    self.less_equal_signed(expr, high),
                )
            } else {
                (self.less_equal(low, expr), self.less_equal(expr, high))
            };
            let within = self.logical_and(below, above);
            in_list = Some(self.either(in_list, within));
            let nonzero = self.nonzero(item.weight);
            let part = self.logical_and(within, nonzero);
            any = Some(self.either(any, part));
        }
        if !weighted.is_empty() {
            let part = self.inside(expr, &weighted);
            any = Some(self.either(any, part));
        }
        if let Some(default) = defaults.first() {
            if !listed.is_empty() {
                let part = self.inside(expr, &listed);
                in_list = Some(self.either(in_list, part));
            }
            let mut part = self.nonzero(default.weight);
            if let Some(in_list) = in_list {
                let outside = self.logical_not(in_list);
                part = self.logical_and(outside, part);
            }
            any = Some(self.either(any, part));
        }
        let mut member = any.unwrap_or_else(|| self.constant(Width::BOOLEAN, 0));
        // An undefined operand makes the distribution undefined, whichever item
        // holds the value, so it is not 1 then (18.5.12).
        let bounds = items.iter().flat_map(|item| {
            let (low, high) = item.bounds.unzip();
            [Some(item.weight), low, high].into_iter().flatten()
        });
        for part in std::iter::once(expr).chain(bounds) {
            member = self.and_defined(member, part);
        }
        match guard {
            Some(guard) => {
                let implied = self.implies(guard, member);
                self.and_defined(implied, guard)
            }
            None => member,
        }
    }

    /// `boolean`, and that `part` is defined if the values of variables can make it
    /// undefined. An error of a state value is found by settling instead.
    fn and_defined(&mut self, boolean: Expr, part: Expr) -> Expr {
        if !self.model.can_be_undefined(part) {
            return boolean;
        }
        let defined = self.equal(part, part);
        self.logical_and(boolean, defined)
    }

    fn either(&mut self, so_far: Option<Expr>, part: Expr) -> Expr {
        match so_far {
            Some(other) => self.logical_or(other, part),
            None => part,
        }
    }

    fn nonzero(&mut self, value: Expr) -> Expr {
        let zero = self.constant(self.width(value), 0);
        self.not_equal(value, zero)
    }

    /// Adds `dist`, whose constraint the builder already has, if it is what
    /// [`dist`](Self::dist) would make.
    pub(crate) fn add_distribution(&mut self, dist: Distribution) -> bool {
        let last = self.model.dists.last().map(|d| d.constraint.0);
        let id = dist.constraint.0;
        if id >= self.model.constraints.len() || last.is_some_and(|last| last >= id) {
            return false;
        }
        let nodes = self.model.nodes.len();
        let member = self.member(dist.guard, dist.expr, dist.signed, &dist.items);
        let same = self.error.is_none()
            && self.model.nodes.len() == nodes
            && self.model.constraints[id].0 == member;
        if same {
            self.model.dists.push(dist);
        }
        same
    }

    /// Has the variables of `before` solved before those of `after` while `block` is
    /// enabled (`solve ... before`, 18.5.9). This changes how likely each solution is,
    /// never which values are solutions.
    ///
    /// Panics if the builder does not have the block or a variable.
    pub fn solve_before(&mut self, block: BlockId, before: &[Variable], after: &[Variable]) {
        let numbers = |list: &[Variable]| {
            list.iter()
                .map(|v| u32::try_from(v.number).expect("fewer variables than expressions"))
                .collect()
        };
        let (before, after) = (numbers(before), numbers(after));
        let added = self.order(VariableOrdering {
            block,
            before,
            after,
        });
        assert!(added, "a block or variable of another builder");
    }

    /// The variable with this [`Variable::index`], or `None` if the builder has none.
    pub fn variable_at(&self, number: u32) -> Option<Variable> {
        let number = number as usize;
        let expr = *self.model.variables.get(number)?;
        Some(Variable { number, expr })
    }

    /// Adds `ordering` if the builder has its block and variables.
    pub(crate) fn order(&mut self, ordering: VariableOrdering) -> bool {
        let count = self.model.variables.len();
        let mut numbers = ordering.before.iter().chain(&ordering.after);
        let known = ordering.block.0 < self.model.blocks && numbers.all(|&v| (v as usize) < count);
        if known {
            self.model.orderings.push(ordering);
        }
        known
    }

    /// The constraint with this [`ConstraintId::index`], if the builder has it.
    pub(crate) fn constraint_id(&self, number: u32) -> Option<ConstraintId> {
        let number = number as usize;
        (number < self.model.constraints.len()).then_some(ConstraintId(number))
    }

    /// The first error an operator has recorded so far, so that a caller can tell
    /// where it arose.
    pub fn error(&self) -> Option<&ModelError> {
        self.error.as_ref()
    }

    /// The model, or the first error an operator recorded.
    pub fn finish(self) -> Result<Model, ModelError> {
        match self.error {
            Some(error) => Err(error),
            None => Ok(self.model),
        }
    }

    /// `left + right` modulo 2^width.
    pub fn add(&mut self, left: Expr, right: Expr) -> Expr {
        self.checked("add", Rule::SameWidth, left, right, |builder, width| {
            builder.push(Node::Sum(sorted(&[left, right])), width)
        })
    }

    /// `left - right` modulo 2^width.
    pub fn subtract(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Subtract, left, right)
    }

    /// `left * right` modulo 2^width.
    pub fn multiply(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Multiply, left, right)
    }

    /// The unsigned quotient, undefined if `right` is 0.
    pub fn divide_unsigned(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::DivideUnsigned, left, right)
    }

    /// The unsigned remainder, undefined if `right` is 0.
    pub fn remainder_unsigned(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::RemainderUnsigned, left, right)
    }

    /// The two's complement quotient, rounded toward zero (11.4.3) and undefined if
    /// `right` is 0. The most negative value divided by -1 is itself.
    pub fn divide_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::DivideSigned, left, right)
    }

    /// The two's complement remainder, which has the sign of `left` (11.4.3) and is
    /// undefined if `right` is 0.
    pub fn remainder_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::RemainderSigned, left, right)
    }

    /// The bitwise and.
    pub fn and(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::And, left, right)
    }

    /// The bitwise or.
    pub fn or(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Or, left, right)
    }

    /// The bitwise exclusive or.
    pub fn xor(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Xor, left, right)
    }

    /// The bitwise complement.
    pub fn not(&mut self, value: Expr) -> Expr {
        let width = self.width(value);
        self.unary(UnaryOperator::Not, value, width)
    }

    /// `value` shifted left by the unsigned `amount`, which may have any width. It is
    /// 0 if the amount is at least the width of `value`.
    pub fn shift_left(&mut self, value: Expr, amount: Expr) -> Expr {
        self.shift(BinaryOperator::ShiftLeft, value, amount)
    }

    /// `value` shifted right by the unsigned `amount`, filled with zeros.
    pub fn shift_right(&mut self, value: Expr, amount: Expr) -> Expr {
        self.shift(BinaryOperator::ShiftRight, value, amount)
    }

    /// `value` shifted right by the unsigned `amount`, filled with its sign bit
    /// (11.4.10).
    pub fn shift_right_signed(&mut self, value: Expr, amount: Expr) -> Expr {
        self.shift(BinaryOperator::ShiftRightSigned, value, amount)
    }

    /// `value` with zeros added above it, up to `width`.
    pub fn zero_extend(&mut self, value: Expr, width: Width) -> Expr {
        self.resize(UnaryOperator::ZeroExtend, value, width)
    }

    /// `value` with copies of its sign bit added above it, up to `width`.
    pub fn sign_extend(&mut self, value: Expr, width: Width) -> Expr {
        self.resize(UnaryOperator::SignExtend, value, width)
    }

    /// The low `width` bits of `value`.
    pub fn truncate(&mut self, value: Expr, width: Width) -> Expr {
        self.resize(UnaryOperator::Truncate, value, width)
    }

    /// The bits of `high` above the bits of `low`, at most 64 together.
    pub fn concat(&mut self, high: Expr, low: Expr) -> Expr {
        let (high_width, low_width) = (self.width(high), self.width(low));
        match Width::new(high_width.bits() + low_width.bits()) {
            Some(width) => self.binary(BinaryOperator::Concat, high, low, width),
            None => {
                let problem = OperandError::ConcatTooWide {
                    high: high_width,
                    low: low_width,
                };
                self.fail(BinaryOperator::Concat.name(), 1, problem)
            }
        }
    }

    /// The Boolean `left == right`.
    pub fn equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Equal, left, right)
    }

    /// The Boolean `left != right`.
    pub fn not_equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.checked("not_equal", Rule::SameWidth, left, right, |builder, _| {
            let equal = builder.binary(BinaryOperator::Equal, left, right, Width::BOOLEAN);
            builder.not(equal)
        })
    }

    /// The Boolean `left < right`, unsigned.
    pub fn less(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Less, left, right)
    }

    /// The Boolean `left < right`, two's complement.
    pub fn less_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::LessSigned, left, right)
    }

    /// The Boolean `left <= right`, unsigned.
    pub fn less_equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.checked("less_equal", Rule::SameWidth, left, right, |builder, _| {
            let greater = builder.binary(BinaryOperator::Less, right, left, Width::BOOLEAN);
            builder.not(greater)
        })
    }

    /// The Boolean `left <= right`, two's complement.
    pub fn less_equal_signed(&mut self, left: Expr, right: Expr) -> Expr {
        let name = "less_equal_signed";
        self.checked(name, Rule::SameWidth, left, right, |builder, _| {
            let operator = BinaryOperator::LessSigned;
            let greater = builder.binary(operator, right, left, Width::BOOLEAN);
            builder.not(greater)
        })
    }

    /// The Boolean and. It is 0 if either operand is 0, even if the other is
    /// undefined (Figure 18-3).
    pub fn logical_and(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::LogicalAnd, left, right)
    }

    /// The Boolean or. It is 1 if either operand is 1, even if the other is
    /// undefined (Figure 18-3).
    pub fn logical_or(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::LogicalOr, left, right)
    }

    /// The Boolean negation.
    pub fn logical_not(&mut self, value: Expr) -> Expr {
        if !self.require("logical_not", 0, value, Width::BOOLEAN) {
            return self.placeholder();
        }
        self.not(value)
    }

    /// The constraint `left -> right`: `right` if `left` is 1, and 1 if it is 0
    /// (18.5.5). `if (left) a; else b;` is [`select`](Self::select) in the same way
    /// (18.5.6).
    ///
    /// It differs from `!left || right` if `left` is undefined: then it is undefined
    /// too, even if `right` is 1, because a condition that cannot be evaluated makes
    /// the constraint fail (18.5.12).
    pub fn implies(&mut self, left: Expr, right: Expr) -> Expr {
        self.checked("implies", Rule::Booleans, left, right, |builder, width| {
            let one = builder.constant(width, 1);
            builder.select(left, right, one)
        })
    }

    /// The Boolean `left <-> right`, which for Booleans is `left == right`.
    pub fn equivalent(&mut self, left: Expr, right: Expr) -> Expr {
        self.checked(
            "equivalent",
            Rule::Booleans,
            left,
            right,
            |builder, width| builder.binary(BinaryOperator::Equal, left, right, width),
        )
    }

    /// `then` if the Boolean `condition` is 1 and `otherwise` if it is 0. It is
    /// undefined if the condition is, and otherwise only the selected operand counts
    /// (11.4.11).
    pub fn select(&mut self, condition: Expr, then: Expr, otherwise: Expr) -> Expr {
        let width = self.width(then);
        let condition_fits = self.require("select", 0, condition, Width::BOOLEAN);
        let otherwise_fits = self.require("select", 2, otherwise, width);
        if !(condition_fits && otherwise_fits) {
            return self.placeholder();
        }
        let node = Node::Select {
            condition,
            then,
            otherwise,
        };
        self.push(node, width)
    }

    /// The Boolean that says whether `value` is in one of the unsigned `ranges`,
    /// which may be in any order. A range whose start is above its end is empty
    /// (11.4.13); the bounds of the others have to fit the width of `value`. Bounds
    /// are compared unsigned; [`inside_signed`](Self::inside_signed) is for signed
    /// operands.
    pub fn inside(&mut self, value: Expr, ranges: &[RangeInclusive<u64>]) -> Expr {
        let width = self.width(value);
        match self.join_fitting("inside", width, ranges) {
            Some(ranges) => self.push(Node::Inside { value, ranges }, Width::BOOLEAN),
            None => self.placeholder(),
        }
    }

    /// [`inside`](Self::inside) with the value and the bounds read as two's
    /// complement numbers (11.4.13 with signed operands).
    pub fn inside_signed(&mut self, value: Expr, ranges: &[RangeInclusive<i64>]) -> Expr {
        let width = self.width(value);
        let mask = width.max_value();
        let largest = (mask >> 1) as i64;
        let numbers = -largest - 1..=largest;
        for (position, range) in ranges.iter().enumerate() {
            let mut bounds = [*range.start(), *range.end()].into_iter();
            let outside = bounds.find(|bound| !numbers.contains(bound));
            if let Some(value) = outside.filter(|_| !range.is_empty()) {
                let problem = OperandError::DoesNotFitSigned { value, width };
                return self.fail("inside_signed", position, problem);
            }
        }
        let unsigned = ranges
            .iter()
            .filter(|range| !range.is_empty())
            .flat_map(|range| {
                let start = *range.start() as u64 & mask;
                let end = *range.end() as u64 & mask;
                // A range that crosses 0 is two ranges of bit patterns.
                let crosses = *range.start() < 0 && *range.end() >= 0;
                let parts = if crosses {
                    [Some(start..=mask), Some(0..=end)]
                } else {
                    [Some(start..=end), None]
                };
                parts.into_iter().flatten()
            });
        let ranges = join(unsigned);
        self.push(Node::Inside { value, ranges }, Width::BOOLEAN)
    }

    /// The entry at the unsigned `index`, which may have any width; undefined past
    /// the end. There has to be at least one entry, and each has to fit `width`.
    pub fn table(&mut self, index: Expr, width: Width, entries: &[u64]) -> Expr {
        if entries.is_empty() {
            return self.fail("table", 1, OperandError::Empty);
        }
        let too_large = |&entry: &u64| entry > width.max_value();
        if let Some(position) = entries.iter().position(too_large) {
            let value = entries[position];
            return self.fail("table", position, OperandError::DoesNotFit { value, width });
        }
        let entries = entries.into();
        self.push(Node::Table { index, entries }, width)
    }

    /// The number of ones in `value`, modulo 2^width.
    pub fn count_ones(&mut self, value: Expr, width: Width) -> Expr {
        self.unary(UnaryOperator::CountOnes, value, width)
    }

    /// The Boolean that says whether the operands, all of one width, are pairwise
    /// different. It is 1 for fewer than two operands, whatever they are (18.5.4:
    /// no effect).
    pub fn unique(&mut self, operands: &[Expr]) -> Expr {
        if let Some(&first) = operands.first() {
            let width = self.width(first);
            if !self.all_have_width("unique", operands, width) {
                return self.placeholder();
            }
        }
        if operands.len() < 2 {
            return self.constant(Width::BOOLEAN, 1);
        }
        self.push(Node::Unique(sorted(operands)), Width::BOOLEAN)
    }

    /// The sum of the operands modulo 2^width, each of which has that width. The
    /// empty sum is 0.
    pub fn sum(&mut self, width: Width, operands: &[Expr]) -> Expr {
        if !self.all_have_width("sum", operands, width) {
            return self.placeholder();
        }
        match *operands {
            [] => self.constant(width, 0),
            [only] => only,
            _ => self.push(Node::Sum(sorted(operands)), width),
        }
    }

    /// The expression of `node` with `width`, which is new only if there is none yet.
    /// Panics if a new node has an operand that the builder does not have.
    fn push(&mut self, node: Node, width: Width) -> Expr {
        match self.shared.entry((node, width)) {
            Entry::Occupied(found) => *found.get(),
            Entry::Vacant(place) => {
                let count = self.model.nodes.len();
                let own = place
                    .key()
                    .0
                    .operands()
                    .all(|operand| operand.index() < count);
                assert!(own, "an expression of another builder");
                let number = u32::try_from(count).expect("too many expressions");
                self.model.nodes.push(place.key().clone());
                *place.insert(Expr(number))
            }
        }
    }

    /// `ranges` joined, or `None` with the error recorded if a nonempty one of them
    /// does not fit `width`.
    fn join_fitting(
        &mut self,
        operator: &'static str,
        width: Width,
        ranges: &[RangeInclusive<u64>],
    ) -> Option<Box<[Range]>> {
        let too_large =
            |range: &RangeInclusive<u64>| !range.is_empty() && *range.end() > width.max_value();
        if let Some(position) = ranges.iter().position(too_large) {
            let value = *ranges[position].end();
            self.record(
                operator,
                position,
                OperandError::DoesNotFit { value, width },
            );
            return None;
        }
        Some(join(ranges.iter().cloned()))
    }

    /// Keeps the error unless there is an earlier one.
    fn record(&mut self, operator: &'static str, operand: usize, problem: OperandError) {
        self.error.get_or_insert(ModelError {
            operator,
            operand,
            problem,
        });
    }

    /// The expression returned by an operator that has recorded an error.
    fn placeholder(&mut self) -> Expr {
        self.push(Node::Constant(0), Width::BOOLEAN)
    }

    /// Records that an argument of `operator` is wrong, as the operators do, and
    /// returns an arbitrary valid expression. This is for a caller that converts
    /// arguments of its own to those of the builder, so that
    /// [`error`](Self::error) is the first error of either kind.
    pub fn fail(&mut self, operator: &'static str, operand: usize, problem: OperandError) -> Expr {
        self.record(operator, operand, problem);
        self.placeholder()
    }

    /// Whether `expr` has width `expected`; records the error if not.
    fn require(
        &mut self,
        operator: &'static str,
        operand: usize,
        expr: Expr,
        expected: Width,
    ) -> bool {
        let found = self.width(expr);
        if found != expected {
            self.record(
                operator,
                operand,
                OperandError::Mismatch { expected, found },
            );
        }
        found == expected
    }

    /// Checks two operands against `rule` and returns what `build` makes of them,
    /// given their width.
    fn checked(
        &mut self,
        name: &'static str,
        rule: Rule,
        left: Expr,
        right: Expr,
        build: impl FnOnce(&mut Self, Width) -> Expr,
    ) -> Expr {
        let width = match rule {
            Rule::SameWidth => self.width(left),
            Rule::Booleans => Width::BOOLEAN,
        };
        let left_fits = self.require(name, 0, left, width);
        let right_fits = self.require(name, 1, right, width);
        if left_fits && right_fits {
            build(self, width)
        } else {
            self.placeholder()
        }
    }

    /// Whether every operand of a list has width `expected`; records the error if not.
    fn all_have_width(&mut self, name: &'static str, operands: &[Expr], expected: Width) -> bool {
        let operands = operands.iter().enumerate();
        operands.fold(true, |all, (position, &operand)| {
            self.require(name, position, operand, expected) && all
        })
    }

    /// A two-operand operator other than a shift or `concat`: checks the operands and
    /// builds the node.
    fn apply(&mut self, operator: BinaryOperator, left: Expr, right: Expr) -> Expr {
        use BinaryOperator::*;
        let rule = match operator {
            LogicalAnd | LogicalOr => Rule::Booleans,
            _ => Rule::SameWidth,
        };
        self.checked(operator.name(), rule, left, right, |builder, width| {
            let width = match operator {
                Equal | Less | LessSigned => Width::BOOLEAN,
                _ => width,
            };
            builder.binary(operator, left, right, width)
        })
    }

    /// A shift, which has the width of the value shifted.
    fn shift(&mut self, operator: BinaryOperator, value: Expr, amount: Expr) -> Expr {
        let width = self.width(value);
        self.binary(operator, value, amount, width)
    }

    /// The node of a two-operand operator, with commutative operands in order.
    fn binary(&mut self, operator: BinaryOperator, left: Expr, right: Expr, width: Width) -> Expr {
        let (left, right) = if operator.is_commutative() && right.index() < left.index() {
            (right, left)
        } else {
            (left, right)
        };
        let node = Node::Binary {
            operator,
            left,
            right,
        };
        self.push(node, width)
    }

    /// The node of a one-operand operator.
    fn unary(&mut self, operator: UnaryOperator, operand: Expr, width: Width) -> Expr {
        self.push(Node::Unary { operator, operand }, width)
    }

    /// An extension or a truncation of `value` to the width `to`.
    fn resize(&mut self, operator: UnaryOperator, value: Expr, to: Width) -> Expr {
        let from = self.width(value);
        let allowed = if operator == UnaryOperator::Truncate {
            to <= from
        } else {
            to >= from
        };
        if !allowed {
            self.fail(operator.name(), 0, OperandError::Resize { from, to })
        } else if to == from {
            value
        } else {
            self.unary(operator, value, to)
        }
    }
}

/// The operands in ascending order, duplicates kept.
fn sorted(operands: &[Expr]) -> Box<[Expr]> {
    let mut sorted = Box::<[Expr]>::from(operands);
    sorted.sort_unstable_by_key(|operand| operand.index());
    sorted
}

/// The values of `ranges` as nonempty ascending ranges that neither overlap nor
/// touch, so that equal sets give equal lists.
fn join(ranges: impl Iterator<Item = RangeInclusive<u64>>) -> Box<[Range]> {
    let mut joined: Vec<Range> = ranges
        .filter(|range| !range.is_empty())
        .map(|range| Range {
            low: *range.start(),
            high: *range.end(),
        })
        .collect();
    joined.sort_unstable_by_key(|range| range.low);
    joined.dedup_by(|next, last| {
        let meets = next.low <= last.high.saturating_add(1);
        if meets {
            last.high = last.high.max(next.high);
        }
        meets
    });
    joined.into_boxed_slice()
}
