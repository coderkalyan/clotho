// SPDX-License-Identifier: MIT

//! Constraints as a graph of expressions.

use std::collections::hash_map::Entry;
use std::collections::{HashMap, HashSet};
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
        match self {
            Multiply | And | Or | Xor | Equal | LogicalAnd | LogicalOr => true,
            Subtract | DivideUnsigned | RemainderUnsigned | DivideSigned | RemainderSigned
            | ShiftLeft | ShiftRight | ShiftRightSigned | Concat | Less | LessSigned => false,
        }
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
        builder.finish()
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
/// Unless a method says otherwise, its operands have the same width, the logical
/// operators take Booleans and the amount of a shift has any width. A wrong operand is
/// a mistake of the caller, so the method given one panics: an operand of a wrong
/// width, a constant that does not fit, or an [`Expr`] or [`BlockId`] of another builder
/// that is out of range here.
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
    ///
    /// Panics if there is no value or one does not fit `width`.
    #[track_caller]
    pub fn variable_in(&mut self, width: Width, ranges: &[RangeInclusive<u64>]) -> Variable {
        let ranges = join_fitting("variable_in", width, ranges);
        assert!(
            !ranges.is_empty(),
            "`variable_in`, operand 0: the list of values is empty"
        );
        let variable = self.variable(width);
        let value = variable.expr;
        let inside = self.push(Node::Inside { value, ranges }, Width::BOOLEAN);
        self.model.declared.push((variable.number, inside));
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
    ///
    /// Panics if it does not.
    #[track_caller]
    pub fn constant(&mut self, width: Width, value: u64) -> Expr {
        assert!(
            value <= width.max_value(),
            "`constant`, operand 0: {value} does not fit width {}",
            width.bits()
        );
        self.push(Node::Constant(value), width)
    }

    /// The width of `expr`. Panics if the builder has no such expression.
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
    ///
    /// Panics if it is not one or the builder does not have the block.
    #[track_caller]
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
    ///
    /// Panics if the builder does not have the block or `expr` or the guard is not a
    /// Boolean.
    #[track_caller]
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
    ///
    /// Panics where [`dist`](Self::dist) does.
    #[track_caller]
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
    ///
    /// Panics where [`dist`](Self::dist) does.
    #[track_caller]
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
    /// Panics if `guard` is not a Boolean or the builder does not have the block or a
    /// variable.
    #[track_caller]
    pub fn disable_soft(&mut self, block: BlockId, guard: Option<Expr>, variables: &[Variable]) {
        let variables = variables
            .iter()
            .map(|v| u32::try_from(v.number).expect("fewer variables than expressions"))
            .collect();
        if let Some(guard) = guard {
            self.require("disable_soft", 0, guard, Width::BOOLEAN);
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
    ///
    /// Panics if the builder does not have the block, the guard is not a Boolean,
    /// there is no item, the defaults are not as said or a bound does not have the
    /// width of `expr`.
    #[track_caller]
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
    ///
    /// Panics where [`dist`](Self::dist) does.
    #[track_caller]
    pub fn dist_signed(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        self.distribution(block, guard, expr, true, items)
    }

    #[track_caller]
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
    #[track_caller]
    fn member(
        &mut self,
        guard: Option<Expr>,
        expr: Expr,
        signed: bool,
        items: &[Weighted],
    ) -> Expr {
        let width = self.width(expr);
        let defaults: Vec<&Weighted> = items.iter().filter(|i| i.bounds.is_none()).collect();
        assert!(
            !items.is_empty(),
            "`dist`, operand 0: the list of values is empty"
        );
        assert!(
            defaults.len() <= 1 && !defaults.iter().any(|item| item.per_value),
            "`dist`, operand 0: there can be one default, which weighs its whole range"
        );
        for (position, item) in items.iter().enumerate() {
            if let Some((low, high)) = item.bounds {
                self.require("dist", position, low, width);
                self.require("dist", position, high, width);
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
        let same = self.model.nodes.len() == nodes && self.model.constraints[id].0 == member;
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
    #[track_caller]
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

    /// The model of the variables and constraints made.
    pub fn finish(self) -> Model {
        self.model
    }

    /// `left + right` modulo 2^width.
    #[track_caller]
    pub fn add(&mut self, left: Expr, right: Expr) -> Expr {
        let width = self.same_width("add", left, right);
        self.push(Node::Sum(sorted(&[left, right])), width)
    }

    /// `left - right` modulo 2^width.
    #[track_caller]
    pub fn subtract(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Subtract, left, right)
    }

    /// `left * right` modulo 2^width.
    #[track_caller]
    pub fn multiply(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Multiply, left, right)
    }

    /// The unsigned quotient, undefined if `right` is 0.
    #[track_caller]
    pub fn divide_unsigned(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::DivideUnsigned, left, right)
    }

    /// The unsigned remainder, undefined if `right` is 0.
    #[track_caller]
    pub fn remainder_unsigned(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::RemainderUnsigned, left, right)
    }

    /// The two's complement quotient, rounded toward zero (11.4.3) and undefined if
    /// `right` is 0. The most negative value divided by -1 is itself.
    #[track_caller]
    pub fn divide_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::DivideSigned, left, right)
    }

    /// The two's complement remainder, which has the sign of `left` (11.4.3) and is
    /// undefined if `right` is 0.
    #[track_caller]
    pub fn remainder_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::RemainderSigned, left, right)
    }

    /// The bitwise and.
    #[track_caller]
    pub fn and(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::And, left, right)
    }

    /// The bitwise or.
    #[track_caller]
    pub fn or(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Or, left, right)
    }

    /// The bitwise exclusive or.
    #[track_caller]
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
    ///
    /// Panics if `width` is smaller than that of `value`.
    #[track_caller]
    pub fn zero_extend(&mut self, value: Expr, width: Width) -> Expr {
        self.resize(UnaryOperator::ZeroExtend, value, width)
    }

    /// `value` with copies of its sign bit added above it, up to `width`.
    ///
    /// Panics if `width` is smaller than that of `value`.
    #[track_caller]
    pub fn sign_extend(&mut self, value: Expr, width: Width) -> Expr {
        self.resize(UnaryOperator::SignExtend, value, width)
    }

    /// The low `width` bits of `value`.
    ///
    /// Panics if `width` is larger than that of `value`.
    #[track_caller]
    pub fn truncate(&mut self, value: Expr, width: Width) -> Expr {
        self.resize(UnaryOperator::Truncate, value, width)
    }

    /// The bits of `high` above the bits of `low`, at most 64 together.
    ///
    /// Panics if there are more.
    #[track_caller]
    pub fn concat(&mut self, high: Expr, low: Expr) -> Expr {
        let (high_width, low_width) = (self.width(high), self.width(low));
        let width = Width::new(high_width.bits() + low_width.bits());
        assert!(
            width.is_some(),
            "`concat`, operand 1: widths {} and {} give more than 64 bits",
            high_width.bits(),
            low_width.bits()
        );
        let width = width.expect("asserted above");
        self.binary(BinaryOperator::Concat, high, low, width)
    }

    /// The Boolean `left == right`.
    #[track_caller]
    pub fn equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Equal, left, right)
    }

    /// The Boolean `left != right`.
    #[track_caller]
    pub fn not_equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.same_width("not_equal", left, right);
        let equal = self.binary(BinaryOperator::Equal, left, right, Width::BOOLEAN);
        self.not(equal)
    }

    /// The Boolean `left < right`, unsigned.
    #[track_caller]
    pub fn less(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::Less, left, right)
    }

    /// The Boolean `left < right`, two's complement.
    #[track_caller]
    pub fn less_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::LessSigned, left, right)
    }

    /// The Boolean `left <= right`, unsigned.
    #[track_caller]
    pub fn less_equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.same_width("less_equal", left, right);
        let greater = self.binary(BinaryOperator::Less, right, left, Width::BOOLEAN);
        self.not(greater)
    }

    /// The Boolean `left <= right`, two's complement.
    #[track_caller]
    pub fn less_equal_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.same_width("less_equal_signed", left, right);
        let greater = self.binary(BinaryOperator::LessSigned, right, left, Width::BOOLEAN);
        self.not(greater)
    }

    /// The Boolean and. It is 0 if either operand is 0, even if the other is
    /// undefined (Figure 18-3).
    #[track_caller]
    pub fn logical_and(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::LogicalAnd, left, right)
    }

    /// The Boolean or. It is 1 if either operand is 1, even if the other is
    /// undefined (Figure 18-3).
    #[track_caller]
    pub fn logical_or(&mut self, left: Expr, right: Expr) -> Expr {
        self.apply(BinaryOperator::LogicalOr, left, right)
    }

    /// The Boolean negation.
    #[track_caller]
    pub fn logical_not(&mut self, value: Expr) -> Expr {
        self.require("logical_not", 0, value, Width::BOOLEAN);
        self.not(value)
    }

    /// The constraint `left -> right`: `right` if `left` is 1, and 1 if it is 0
    /// (18.5.5). `if (left) a; else b;` is [`select`](Self::select) in the same way
    /// (18.5.6).
    ///
    /// It differs from `!left || right` if `left` is undefined: then it is undefined
    /// too, even if `right` is 1, because a condition that cannot be evaluated makes
    /// the constraint fail (18.5.12).
    #[track_caller]
    pub fn implies(&mut self, left: Expr, right: Expr) -> Expr {
        self.require_all("implies", &[left, right], Width::BOOLEAN);
        let one = self.constant(Width::BOOLEAN, 1);
        self.select(left, right, one)
    }

    /// The Boolean `left <-> right`, which for Booleans is `left == right`.
    #[track_caller]
    pub fn equivalent(&mut self, left: Expr, right: Expr) -> Expr {
        self.require_all("equivalent", &[left, right], Width::BOOLEAN);
        self.binary(BinaryOperator::Equal, left, right, Width::BOOLEAN)
    }

    /// `then` if the Boolean `condition` is 1 and `otherwise` if it is 0. It is
    /// undefined if the condition is, and otherwise only the selected operand counts
    /// (11.4.11).
    ///
    /// Panics if `condition` is not a Boolean or the widths of `then` and `otherwise`
    /// differ.
    #[track_caller]
    pub fn select(&mut self, condition: Expr, then: Expr, otherwise: Expr) -> Expr {
        let width = self.width(then);
        self.require("select", 0, condition, Width::BOOLEAN);
        self.require("select", 2, otherwise, width);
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
    ///
    /// Panics if a bound of a nonempty range does not fit.
    #[track_caller]
    pub fn inside(&mut self, value: Expr, ranges: &[RangeInclusive<u64>]) -> Expr {
        let width = self.width(value);
        let ranges = join_fitting("inside", width, ranges);
        self.push(Node::Inside { value, ranges }, Width::BOOLEAN)
    }

    /// [`inside`](Self::inside) with the value and the bounds read as two's
    /// complement numbers (11.4.13 with signed operands).
    ///
    /// Panics if a bound of a nonempty range is not such a number of the width of
    /// `value`.
    #[track_caller]
    pub fn inside_signed(&mut self, value: Expr, ranges: &[RangeInclusive<i64>]) -> Expr {
        let width = self.width(value);
        let mask = width.max_value();
        let largest = (mask >> 1) as i64;
        let numbers = -largest - 1..=largest;
        for (position, range) in ranges.iter().enumerate() {
            for bound in [*range.start(), *range.end()] {
                assert!(
                    range.is_empty() || numbers.contains(&bound),
                    "`inside_signed`, operand {position}: {bound} does not fit signed width {}",
                    width.bits()
                );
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
    ///
    /// Panics if there is none or one does not fit.
    #[track_caller]
    pub fn table(&mut self, index: Expr, width: Width, entries: &[u64]) -> Expr {
        assert!(
            !entries.is_empty(),
            "`table`, operand 1: the table has no entries"
        );
        for (position, &entry) in entries.iter().enumerate() {
            assert!(
                entry <= width.max_value(),
                "`table`, operand {position}: {entry} does not fit width {}",
                width.bits()
            );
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
    #[track_caller]
    pub fn unique(&mut self, operands: &[Expr]) -> Expr {
        if let Some(&first) = operands.first() {
            let width = self.width(first);
            self.require_all("unique", operands, width);
        }
        if operands.len() < 2 {
            return self.constant(Width::BOOLEAN, 1);
        }
        self.push(Node::Unique(sorted(operands)), Width::BOOLEAN)
    }

    /// The sum of the operands modulo 2^width, each of which has that width. The
    /// empty sum is 0.
    ///
    /// Panics if an operand has another width.
    #[track_caller]
    pub fn sum(&mut self, width: Width, operands: &[Expr]) -> Expr {
        self.require_all("sum", operands, width);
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

    /// Asserts that operand `position` of the method `name`, which is `expr`, has
    /// width `expected`.
    #[track_caller]
    fn require(&self, name: &str, position: usize, expr: Expr, expected: Width) {
        let found = self.width(expr);
        assert!(
            found == expected,
            "`{name}`, operand {position}: width {} where {} is required",
            found.bits(),
            expected.bits()
        );
    }

    /// [`require`](Self::require) for every operand of a list.
    #[track_caller]
    fn require_all(&self, name: &str, operands: &[Expr], expected: Width) {
        for (position, &operand) in operands.iter().enumerate() {
            self.require(name, position, operand, expected);
        }
    }

    /// Asserts that two operands have the same width, and returns it.
    #[track_caller]
    fn same_width(&self, name: &str, left: Expr, right: Expr) -> Width {
        let width = self.width(left);
        self.require_all(name, &[left, right], width);
        width
    }

    /// A two-operand operator other than a shift or `concat`: checks the operands and
    /// builds the node.
    #[track_caller]
    fn apply(&mut self, operator: BinaryOperator, left: Expr, right: Expr) -> Expr {
        use BinaryOperator::*;
        let name = operator.name();
        let operand_width = match operator {
            LogicalAnd | LogicalOr => {
                self.require_all(name, &[left, right], Width::BOOLEAN);
                Width::BOOLEAN
            }
            _ => self.same_width(name, left, right),
        };
        let width = match operator {
            Equal | Less | LessSigned => Width::BOOLEAN,
            _ => operand_width,
        };
        self.binary(operator, left, right, width)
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
    #[track_caller]
    fn resize(&mut self, operator: UnaryOperator, value: Expr, to: Width) -> Expr {
        let from = self.width(value);
        let allowed = if operator == UnaryOperator::Truncate {
            to <= from
        } else {
            to >= from
        };
        assert!(
            allowed,
            "`{}`, operand 0: width {} cannot be changed to {} by this operator",
            operator.name(),
            from.bits(),
            to.bits()
        );
        if to == from {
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

/// `ranges` joined, once each nonempty one of them is asserted to fit `width`, as
/// operands of the method `name`.
#[track_caller]
fn join_fitting(name: &str, width: Width, ranges: &[RangeInclusive<u64>]) -> Box<[Range]> {
    for (position, range) in ranges.iter().enumerate() {
        let end = *range.end();
        assert!(
            range.is_empty() || end <= width.max_value(),
            "`{name}`, operand {position}: {end} does not fit width {}",
            width.bits()
        );
    }
    join(ranges.iter().cloned())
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
