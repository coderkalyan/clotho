// SPDX-License-Identifier: MIT

//! Constraints as a graph of expressions.

use std::collections::HashMap;
use std::collections::hash_map::Entry;
use std::error::Error;
use std::fmt;
use std::ops::RangeInclusive;

use crate::evaluate::evaluate;
use crate::width::Width;

/// An expression of the [`ModelBuilder`] that returned it, and of the [`Model`] that
/// builder finishes as.
///
/// An expression is an unsigned bit pattern of some [`Width`]; signedness is a
/// property of the operators. Expressions are numbered from 0, and every operand has
/// a smaller number than the expressions that use it.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct Expr(u32);

impl Expr {
    /// The number of the expression, which is below [`Model::len`].
    pub fn index(self) -> usize {
        self.0 as usize
    }
}

/// A constraint of a model.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct ConstraintId(usize);

impl ConstraintId {
    /// The position of the constraint in [`Model::constraints`].
    pub fn index(self) -> usize {
        self.0
    }
}

/// An operator with one operand. Each is described at the [`ModelBuilder`] method of
/// the same name.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
#[allow(missing_docs)]
pub enum UnaryOperator {
    Not,
    LogicalNot,
    ZeroExtend,
    SignExtend,
    Truncate,
    CountOnes,
}

/// An operator with two operands. Each is described at the [`ModelBuilder`] method of
/// the same name.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
#[allow(missing_docs)]
pub enum BinaryOperator {
    Add,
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

impl BinaryOperator {
    /// Whether exchanging the operands never changes the result.
    fn is_commutative(self) -> bool {
        use BinaryOperator::*;
        matches!(
            self,
            Add | Multiply | And | Or | Xor | Equal | LogicalAnd | LogicalOr
        )
    }
}

/// What an expression is. Its width is [`Model::width`].
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub enum Node {
    /// The random variable with this number.
    Variable(usize),
    /// The input with this number.
    Input(usize),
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
        ranges: Box<[RangeInclusive<u64>]>,
    },
    /// The entry at `index`.
    Table {
        /// The position of the entry, from 0.
        index: Expr,
        /// Constants that fit the width of the expression.
        entries: Box<[u64]>,
    },
    /// Whether the operands, in ascending order here, are all different.
    Unique(Box<[Expr]>),
    /// The sum of the operands, in ascending order here.
    Sum(Box<[Expr]>),
}

impl Node {
    /// The expressions the node uses, in the order it holds them.
    pub fn operands(&self) -> impl Iterator<Item = Expr> {
        let (fixed, list): ([Option<Expr>; 3], &[Expr]) = match self {
            Node::Variable(_) | Node::Input(_) | Node::Constant(_) => ([None; 3], &[]),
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

/// The first operator that a [`ModelBuilder`] was given a wrong operand for.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ModelError {
    /// The name of the builder method.
    pub operator: &'static str,
    /// The position of the wrong operand, from 0, among the method's expressions and
    /// constants. In a list of operands, ranges or entries it is the position in the
    /// list, and 0 for an empty list.
    pub operand: usize,
    /// What is wrong with it.
    pub problem: OperandError,
}

/// What is wrong with an operand.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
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
    /// The list is empty.
    Empty,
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
}

impl fmt::Display for ModelError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "`{}`, operand {}: ", self.operator, self.operand)?;
        match self.problem {
            OperandError::Mismatch { expected, found } => write!(
                f,
                "width {} where {} is required",
                found.bits(),
                expected.bits()
            ),
            OperandError::DoesNotFit { value, width } => {
                write!(f, "{value} does not fit width {}", width.bits())
            }
            OperandError::Empty => f.write_str("the list is empty"),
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

/// The variables, inputs and constraints of a problem. It does not change and says
/// nothing about how values are drawn.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Model {
    /// Each node with its width, operands before the nodes that use them.
    nodes: Vec<(Node, Width)>,
    variables: Vec<Expr>,
    inputs: Vec<Expr>,
    constraints: Vec<Expr>,
}

impl Model {
    /// The random variables, in the order they were made.
    pub fn variables(&self) -> &[Expr] {
        &self.variables
    }

    /// The inputs, in the order they were made.
    pub fn inputs(&self) -> &[Expr] {
        &self.inputs
    }

    /// The Boolean expression of each constraint, in the order they were made.
    pub fn constraints(&self) -> &[Expr] {
        &self.constraints
    }

    /// The width of `expr`. Panics if the model has no such expression.
    pub fn width(&self, expr: Expr) -> Width {
        self.nodes[expr.index()].1
    }

    /// What `expr` is. Panics if the model has no such expression.
    pub fn node(&self, expr: Expr) -> &Node {
        &self.nodes[expr.index()].0
    }

    /// The number of expressions.
    pub fn len(&self) -> usize {
        self.nodes.len()
    }

    /// Whether the model has no expressions.
    pub fn is_empty(&self) -> bool {
        self.nodes.is_empty()
    }

    /// Whether every constraint holds, that is, is defined and 1, for these values of
    /// the inputs and the variables, each given in the order they were made.
    ///
    /// Panics if a slice has the wrong length or a value does not fit its width.
    pub fn accepts(&self, inputs: &[u64], values: &[u64]) -> bool {
        self.assert_fits("input", &self.inputs, inputs);
        self.assert_fits("variable", &self.variables, values);
        let mut results: Vec<Option<u64>> = Vec::with_capacity(self.len());
        for (node, width) in &self.nodes {
            let operand = |expr: Expr| (self.width(expr), results[expr.index()]);
            let result = evaluate(node, *width, inputs, values, operand);
            results.push(result);
        }
        self.constraints
            .iter()
            .all(|expr| results[expr.index()] == Some(1))
    }

    /// Panics unless there is one value for each of `declared` and it fits.
    fn assert_fits(&self, kind: &str, declared: &[Expr], values: &[u64]) {
        assert_eq!(
            values.len(),
            declared.len(),
            "wrong number of {kind} values"
        );
        for (number, (&expr, &value)) in declared.iter().zip(values).enumerate() {
            let fits = value <= self.width(expr).max_value();
            assert!(fits, "value {value} of {kind} {number} does not fit");
        }
    }
}

/// Makes a [`Model`], one expression at a time.
///
/// Asking for an expression that is already there returns the existing [`Expr`]; the
/// operands of commutative operators are put in ascending order first. There is no
/// other simplification, except that extending or truncating to the operand's own width
/// returns the operand.
///
/// A wrong operand does not panic. The builder records the first such error, returns
/// an arbitrary valid expression, and [`finish`](Self::finish) reports the error, so
/// that a caller has one check to make. An [`Expr`] of another builder that is out of
/// range here does panic.
///
/// A division or remainder by 0 and a [`table`](Self::table) index past the end are
/// *undefined*: the LRM makes them evaluation errors in a constraint (11.4.3, 18.3,
/// 18.5.12), and they can depend on random values. An operator with an undefined
/// operand is undefined, except as [`logical_and`](Self::logical_and),
/// [`logical_or`](Self::logical_or) and [`select`](Self::select) say. A constraint
/// holds only if it is defined and 1.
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

    /// A new random variable.
    pub fn variable(&mut self, width: Width) -> Expr {
        let expr = self.push(Node::Variable(self.model.variables.len()), width);
        self.model.variables.push(expr);
        expr
    }

    /// A new input: a value that is given, not drawn, when solving.
    pub fn input(&mut self, width: Width) -> Expr {
        let expr = self.push(Node::Input(self.model.inputs.len()), width);
        self.model.inputs.push(expr);
        expr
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

    /// Requires `expr`, a Boolean, to hold.
    pub fn constraint(&mut self, expr: Expr) -> ConstraintId {
        self.require("constraint", 0, expr, Width::BIT);
        self.model.constraints.push(expr);
        ConstraintId(self.model.constraints.len() - 1)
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
        self.arithmetic("add", BinaryOperator::Add, left, right)
    }

    /// `left - right` modulo 2^width.
    pub fn subtract(&mut self, left: Expr, right: Expr) -> Expr {
        self.arithmetic("subtract", BinaryOperator::Subtract, left, right)
    }

    /// `left * right` modulo 2^width.
    pub fn multiply(&mut self, left: Expr, right: Expr) -> Expr {
        self.arithmetic("multiply", BinaryOperator::Multiply, left, right)
    }

    /// The unsigned quotient, undefined if `right` is 0.
    pub fn divide_unsigned(&mut self, left: Expr, right: Expr) -> Expr {
        let operator = BinaryOperator::DivideUnsigned;
        self.arithmetic("divide_unsigned", operator, left, right)
    }

    /// The unsigned remainder, undefined if `right` is 0.
    pub fn remainder_unsigned(&mut self, left: Expr, right: Expr) -> Expr {
        let operator = BinaryOperator::RemainderUnsigned;
        self.arithmetic("remainder_unsigned", operator, left, right)
    }

    /// The two's complement quotient, rounded toward zero (11.4.3) and undefined if
    /// `right` is 0. The most negative value divided by -1 is itself.
    pub fn divide_signed(&mut self, left: Expr, right: Expr) -> Expr {
        let operator = BinaryOperator::DivideSigned;
        self.arithmetic("divide_signed", operator, left, right)
    }

    /// The two's complement remainder, which has the sign of `left` (11.4.3) and is
    /// undefined if `right` is 0.
    pub fn remainder_signed(&mut self, left: Expr, right: Expr) -> Expr {
        let operator = BinaryOperator::RemainderSigned;
        self.arithmetic("remainder_signed", operator, left, right)
    }

    /// The bitwise and.
    pub fn and(&mut self, left: Expr, right: Expr) -> Expr {
        self.arithmetic("and", BinaryOperator::And, left, right)
    }

    /// The bitwise or.
    pub fn or(&mut self, left: Expr, right: Expr) -> Expr {
        self.arithmetic("or", BinaryOperator::Or, left, right)
    }

    /// The bitwise exclusive or.
    pub fn xor(&mut self, left: Expr, right: Expr) -> Expr {
        self.arithmetic("xor", BinaryOperator::Xor, left, right)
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
        self.resize("zero_extend", UnaryOperator::ZeroExtend, value, width)
    }

    /// `value` with copies of its sign bit added above it, up to `width`.
    pub fn sign_extend(&mut self, value: Expr, width: Width) -> Expr {
        self.resize("sign_extend", UnaryOperator::SignExtend, value, width)
    }

    /// The low `width` bits of `value`.
    pub fn truncate(&mut self, value: Expr, width: Width) -> Expr {
        self.resize("truncate", UnaryOperator::Truncate, value, width)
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
                self.fail("concat", 1, problem)
            }
        }
    }

    /// The Boolean `left == right`.
    pub fn equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.comparison("equal", BinaryOperator::Equal, left, right)
    }

    /// The Boolean `left != right`.
    pub fn not_equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.same_width("not_equal", left, right);
        let equal = self.equal(left, right);
        self.logical_not(equal)
    }

    /// The Boolean `left < right`, unsigned.
    pub fn less(&mut self, left: Expr, right: Expr) -> Expr {
        self.comparison("less", BinaryOperator::Less, left, right)
    }

    /// The Boolean `left < right`, two's complement.
    pub fn less_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.comparison("less_signed", BinaryOperator::LessSigned, left, right)
    }

    /// The Boolean `left <= right`, unsigned.
    pub fn less_equal(&mut self, left: Expr, right: Expr) -> Expr {
        self.same_width("less_equal", left, right);
        let greater = self.less(right, left);
        self.logical_not(greater)
    }

    /// The Boolean `left <= right`, two's complement.
    pub fn less_equal_signed(&mut self, left: Expr, right: Expr) -> Expr {
        self.same_width("less_equal_signed", left, right);
        let greater = self.less_signed(right, left);
        self.logical_not(greater)
    }

    /// The Boolean and. It is 0 if either operand is 0, even if the other is
    /// undefined (Figure 18-3).
    pub fn logical_and(&mut self, left: Expr, right: Expr) -> Expr {
        self.logical("logical_and", BinaryOperator::LogicalAnd, left, right)
    }

    /// The Boolean or. It is 1 if either operand is 1, even if the other is
    /// undefined (Figure 18-3).
    pub fn logical_or(&mut self, left: Expr, right: Expr) -> Expr {
        self.logical("logical_or", BinaryOperator::LogicalOr, left, right)
    }

    /// The Boolean negation.
    pub fn logical_not(&mut self, value: Expr) -> Expr {
        if !self.require("logical_not", 0, value, Width::BIT) {
            return self.placeholder();
        }
        self.unary(UnaryOperator::LogicalNot, value, Width::BIT)
    }

    /// The Boolean `left -> right`, that is, `!left || right`.
    pub fn implies(&mut self, left: Expr, right: Expr) -> Expr {
        self.booleans("implies", left, right);
        let not_left = self.logical_not(left);
        self.logical_or(not_left, right)
    }

    /// The Boolean `left <-> right`, that is, implication both ways.
    pub fn equivalent(&mut self, left: Expr, right: Expr) -> Expr {
        self.booleans("equivalent", left, right);
        let forward = self.implies(left, right);
        let backward = self.implies(right, left);
        self.logical_and(forward, backward)
    }

    /// `then` if the Boolean `condition` is 1 and `otherwise` if it is 0. It is
    /// undefined if the condition is, and otherwise only the selected operand counts
    /// (11.4.11).
    pub fn select(&mut self, condition: Expr, then: Expr, otherwise: Expr) -> Expr {
        let width = self.width(then);
        let condition_fits = self.require("select", 0, condition, Width::BIT);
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
    /// (11.4.13); the bounds of the others have to fit the width of `value`.
    pub fn inside(&mut self, value: Expr, ranges: &[RangeInclusive<u64>]) -> Expr {
        let width = self.width(value);
        let too_large =
            |range: &RangeInclusive<u64>| !range.is_empty() && *range.end() > width.max_value();
        if let Some(position) = ranges.iter().position(too_large) {
            let value = *ranges[position].end();
            return self.fail(
                "inside",
                position,
                OperandError::DoesNotFit { value, width },
            );
        }
        let ranges = join(ranges);
        self.push(Node::Inside { value, ranges }, Width::BIT)
    }

    /// The entry at the unsigned `index`, which may have any width; undefined past
    /// the end. There has to be at least one entry, and each has to fit `width`.
    pub fn table(&mut self, index: Expr, width: Width, entries: &[u64]) -> Expr {
        // Panics for an expression of another builder, like every operand.
        self.width(index);
        if entries.is_empty() {
            return self.fail("table", 0, OperandError::Empty);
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
        // Panics for an expression of another builder, like every operand.
        self.width(value);
        self.unary(UnaryOperator::CountOnes, value, width)
    }

    /// The Boolean that says whether the operands, all of one width, are pairwise
    /// different.
    pub fn unique(&mut self, operands: &[Expr]) -> Expr {
        match self.list("unique", operands) {
            Some((_, operands)) => self.push(Node::Unique(operands), Width::BIT),
            None => self.placeholder(),
        }
    }

    /// The sum of the operands, all of one width, modulo 2^width.
    pub fn sum(&mut self, operands: &[Expr]) -> Expr {
        match self.list("sum", operands) {
            Some((width, operands)) => self.push(Node::Sum(operands), width),
            None => self.placeholder(),
        }
    }

    /// The expression of `node` with `width`, which is new only if there is none yet.
    fn push(&mut self, node: Node, width: Width) -> Expr {
        match self.shared.entry((node, width)) {
            Entry::Occupied(found) => *found.get(),
            Entry::Vacant(place) => {
                let number = u32::try_from(self.model.nodes.len()).expect("too many expressions");
                self.model.nodes.push(place.key().clone());
                *place.insert(Expr(number))
            }
        }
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
        self.push(Node::Constant(0), Width::BIT)
    }

    /// [`record`](Self::record) followed by [`placeholder`](Self::placeholder).
    fn fail(&mut self, operator: &'static str, operand: usize, problem: OperandError) -> Expr {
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

    /// Whether the two operands have one width; records the error if not.
    fn same_width(&mut self, name: &'static str, left: Expr, right: Expr) -> bool {
        let width = self.width(left);
        self.require(name, 1, right, width)
    }

    /// Whether both operands are Booleans; records the error if not.
    fn booleans(&mut self, name: &'static str, left: Expr, right: Expr) -> bool {
        let left_fits = self.require(name, 0, left, Width::BIT);
        let right_fits = self.require(name, 1, right, Width::BIT);
        left_fits && right_fits
    }

    /// An operator whose operands and result have one width.
    fn arithmetic(
        &mut self,
        name: &'static str,
        operator: BinaryOperator,
        left: Expr,
        right: Expr,
    ) -> Expr {
        if !self.same_width(name, left, right) {
            return self.placeholder();
        }
        let width = self.width(left);
        self.binary(operator, left, right, width)
    }

    /// An operator with operands of one width and a Boolean result.
    fn comparison(
        &mut self,
        name: &'static str,
        operator: BinaryOperator,
        left: Expr,
        right: Expr,
    ) -> Expr {
        if !self.same_width(name, left, right) {
            return self.placeholder();
        }
        self.binary(operator, left, right, Width::BIT)
    }

    /// An operator with Boolean operands and result.
    fn logical(
        &mut self,
        name: &'static str,
        operator: BinaryOperator,
        left: Expr,
        right: Expr,
    ) -> Expr {
        if !self.booleans(name, left, right) {
            return self.placeholder();
        }
        self.binary(operator, left, right, Width::BIT)
    }

    /// A shift, which has the width of the value shifted.
    fn shift(&mut self, operator: BinaryOperator, value: Expr, amount: Expr) -> Expr {
        // Panics for an expression of another builder, like every operand.
        self.width(amount);
        let width = self.width(value);
        self.binary(operator, value, amount, width)
    }

    /// The node of a two-operand operator, with commutative operands in order.
    fn binary(&mut self, operator: BinaryOperator, left: Expr, right: Expr, width: Width) -> Expr {
        let (left, right) = if operator.is_commutative() && right < left {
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
    fn resize(
        &mut self,
        name: &'static str,
        operator: UnaryOperator,
        value: Expr,
        to: Width,
    ) -> Expr {
        let from = self.width(value);
        let allowed = if operator == UnaryOperator::Truncate {
            to <= from
        } else {
            to >= from
        };
        if !allowed {
            self.fail(name, 0, OperandError::Resize { from, to })
        } else if to == from {
            value
        } else {
            self.unary(operator, value, to)
        }
    }

    /// The width of a nonempty list of operands of one width, and the operands in
    /// ascending order; records the error and returns `None` otherwise.
    fn list(&mut self, name: &'static str, operands: &[Expr]) -> Option<(Width, Box<[Expr]>)> {
        let Some(&first) = operands.first() else {
            self.record(name, 0, OperandError::Empty);
            return None;
        };
        let width = self.width(first);
        let mut all_fit = true;
        for (position, &operand) in operands.iter().enumerate() {
            all_fit &= self.require(name, position, operand, width);
        }
        all_fit.then(|| {
            let mut sorted = Box::<[Expr]>::from(operands);
            sorted.sort_unstable();
            (width, sorted)
        })
    }
}

/// The values of `ranges` as nonempty ascending ranges that neither overlap nor
/// touch, so that equal sets give equal lists.
fn join(ranges: &[RangeInclusive<u64>]) -> Box<[RangeInclusive<u64>]> {
    let mut sorted: Vec<(u64, u64)> = ranges
        .iter()
        .filter(|range| !range.is_empty())
        .map(|range| (*range.start(), *range.end()))
        .collect();
    sorted.sort_unstable();
    let mut joined: Vec<RangeInclusive<u64>> = Vec::with_capacity(sorted.len());
    for (start, end) in sorted {
        match joined.last_mut() {
            Some(last) if start <= last.end().saturating_add(1) => {
                *last = *last.start()..=end.max(*last.end());
            }
            _ => joined.push(start..=end),
        }
    }
    joined.into_boxed_slice()
}
