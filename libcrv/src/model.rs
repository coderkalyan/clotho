// SPDX-License-Identifier: MIT

//! Constraints as a graph of expressions.

use std::collections::HashMap;
use std::collections::hash_map::Entry;
use std::ops::RangeInclusive;

use smallvec::SmallVec;

use crate::evaluate::evaluate;
use crate::request::{Request, Value};
use crate::set::Range;
use crate::soft::Disabled;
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

impl Model {
    /// Whether `a` computes of the variable `of.0` what `b` computes of `of.1`:
    /// they are the same operators on the same constants and states, `values`
    /// saying which expressions are states.
    pub(crate) fn same_of(&self, a: Expr, b: Expr, of: (Expr, Expr), values: &[Value]) -> bool {
        if a == of.0 || b == of.1 {
            return a == of.0 && b == of.1;
        }
        if a == b && values[a.index()] != Value::Random {
            return true;
        }
        let ((left, width), (right, other)) = (&self.nodes[a.index()], &self.nodes[b.index()]);
        // Variables other than those of `of` are not the same.
        if matches!(left, Node::Variable(_)) || width != other {
            return false;
        }
        let pairs: SmallVec<[(Expr, Expr); 3]> = left.operands().zip(right.operands()).collect();
        let replaced = left.map_operands(|operand| {
            let pair = pairs.iter().find(|pair| pair.0 == operand);
            pair.map_or(operand, |pair| pair.1)
        });
        let all = left.operands().count() == right.operands().count()
            && (pairs.iter()).all(|&(a, b)| self.same_of(a, b, of, values));
        all && replaced == *right
    }
}

impl Distribution {
    /// Whether this is `other` with its expression's variable in place of the
    /// other's: the same condition, and in the same order the same items with the
    /// same weights, bounds and values. `values` says which expressions are states;
    /// anything else that is random makes two distributions differ.
    pub(crate) fn alike(&self, model: &Model, other: &Distribution, values: &[Value]) -> bool {
        // Every part is named here, so that one added has to be compared too.
        let Distribution {
            guard,
            expr,
            items,
            matches,
        } = self;
        let of = (*expr, other.expr);
        let same = |a: Expr, b: Expr| model.same_of(a, b, of, values);
        let state = |a: Expr, b: Expr| {
            let value = values[a.index()];
            value != Value::Random && value == values[b.index()]
        };
        let item = |(a, b): (&DistItem, &DistItem)| match (*a, *b) {
            (
                DistItem::Matching {
                    matches,
                    weight,
                    bounds: (low, high),
                    each,
                },
                DistItem::Matching {
                    matches: theirs,
                    weight: other,
                    bounds: (first, last),
                    each: per,
                },
            ) => {
                same(matches, theirs)
                    && state(weight, other)
                    && state(low, first)
                    && state(high, last)
                    && each == per
            }
            (
                DistItem::Default { weight, within },
                DistItem::Default {
                    weight: other,
                    within: theirs,
                },
            ) => state(weight, other) && same(within, theirs),
            _ => false,
        };
        let guards = match (*guard, other.guard) {
            (Some(a), Some(b)) => same(a, b),
            (a, b) => a.is_none() && b.is_none(),
        };
        guards
            && model.width(of.0) == model.width(of.1)
            && items.len() == other.items.len()
            && items.iter().zip(&other.items).all(item)
            && matches.len() == other.matches.len()
            && matches
                .iter()
                .zip(&other.matches)
                .all(|(&a, &b)| same(a, b))
    }
}

/// One item of a distribution (18.5.3).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DistItem {
    /// The values for which `matches`, a Boolean, holds: the value or range of the
    /// item, compared with the expression as `inside` compares.
    Matching {
        /// Whether the expression matches the item.
        matches: Expr,
        /// The weight, of any width, read as unsigned. All items with one weight for
        /// all their values have it here.
        weight: Expr,
        /// What `matches` compares with, as written: the bounds of a range, or the
        /// value of the item twice. Both of one width.
        bounds: (Expr, Expr),
        /// Whether `weight` is that of each value of the range (`:=`); the range is
        /// empty if `matches` never holds.
        each: bool,
    },
    /// `default :/ weight`: the values that no other item matches and that
    /// `within` holds for.
    Default {
        /// The weight of all these values together, read as unsigned.
        weight: Expr,
        /// A Boolean: whether the default may stand for the value of the
        /// expression.
        within: Expr,
    },
}

/// What a model keeps of a distribution, beside the constraint that says an item of
/// it with a weight above 0 matches.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Distribution {
    /// The condition under which the distribution applies.
    pub(crate) guard: Option<Expr>,
    /// What the weights are on.
    pub(crate) expr: Expr,
    pub(crate) items: Box<[DistItem]>,
    /// Whether the expression matches each item, the default's included.
    pub(crate) matches: Box<[Expr]>,
}

impl Distribution {
    /// Every expression that the distribution reads.
    pub(crate) fn parts(&self) -> impl Iterator<Item = Expr> {
        let own = self.guard.into_iter().chain([self.expr]);
        let numbers = self.items.iter().flat_map(DistItem::numbers);
        let within = self.items.iter().filter_map(|item| match *item {
            DistItem::Default { within, .. } => Some(within),
            DistItem::Matching { .. } => None,
        });
        let matches = self.matches.iter().copied();
        own.chain(matches).chain(numbers).chain(within)
    }

    /// What a call has to have a value for before the distribution can weigh: the
    /// condition, and the weights and bounds of the items.
    pub(crate) fn inputs(&self) -> impl Iterator<Item = Expr> {
        let numbers = self.items.iter().flat_map(DistItem::numbers);
        self.guard.into_iter().chain(numbers)
    }
}

impl DistItem {
    /// The weight and, unless the item is the default, the bounds.
    fn numbers(&self) -> impl Iterator<Item = Expr> + use<> {
        let (weight, bounds) = match *self {
            DistItem::Matching { weight, bounds, .. } => (weight, Some(bounds)),
            DistItem::Default { weight, .. } => (weight, None),
        };
        let bounds = bounds.into_iter().flat_map(|(low, high)| [low, high]);
        std::iter::once(weight).chain(bounds)
    }

    /// The item with each of its expressions replaced.
    pub(crate) fn map(&self, map: impl Fn(Expr) -> Expr) -> DistItem {
        match *self {
            DistItem::Matching {
                matches,
                weight,
                bounds: (low, high),
                each,
            } => DistItem::Matching {
                matches: map(matches),
                weight: map(weight),
                bounds: (map(low), map(high)),
                each,
            },
            DistItem::Default { weight, within } => DistItem::Default {
                weight: map(weight),
                within: map(within),
            },
        }
    }
}

#[derive(Clone, Debug)]
struct Constraint {
    expr: Expr,
    block: BlockId,
    kind: Kind,
    dist: Option<Box<Distribution>>,
}

/// What a constraint is beside what it requires.
#[derive(Clone, Debug)]
pub(crate) enum Kind {
    Hard,
    /// Soft (18.5.13): `guard -> expr`, as the constraint has it, or the
    /// distribution on `expr` under `guard`.
    Soft {
        guard: Option<Expr>,
        expr: Expr,
    },
    /// A `disable soft` (18.5.13.2), which requires only that its condition can be
    /// evaluated. `covers` are the earlier soft constraints that read one of the
    /// `variables`, ascending.
    DisableSoft {
        guard: Option<Expr>,
        variables: Box<[Expr]>,
        covers: Box<[ConstraintId]>,
    },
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
    pub(crate) declared: Vec<(usize, Expr)>,
    constraints: Vec<Constraint>,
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
    /// more than one. They are not among the [`constraints`](Self::constraints).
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
        constraints.map(|(number, constraint)| (ConstraintId(number), constraint.expr))
    }

    /// The block of a constraint.
    pub(crate) fn block(&self, constraint: ConstraintId) -> BlockId {
        self.constraints[constraint.0].block
    }

    /// Whether a constraint is soft.
    pub(crate) fn is_soft(&self, constraint: ConstraintId) -> bool {
        matches!(self.kind(constraint), Kind::Soft { .. })
    }

    /// What a constraint is beside what it requires.
    pub(crate) fn kind(&self, constraint: ConstraintId) -> &Kind {
        &self.constraints[constraint.0].kind
    }

    /// The distribution of a constraint that [`ModelBuilder::dist`] made.
    pub(crate) fn dist(&self, constraint: ConstraintId) -> Option<&Distribution> {
        self.constraints[constraint.0].dist.as_deref()
    }

    /// The number of blocks.
    pub(crate) fn blocks(&self) -> usize {
        self.blocks
    }

    /// Whether every constraint that is not soft holds, that is, is defined and 1,
    /// and every soft one that no `disable soft` leaves out is defined (18.3), for
    /// these values of the variables, given in the order they were made.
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
        let results = self.results(values);
        let known: Vec<Value> = values.iter().map(|&value| Value::Known(value)).collect();
        let request = Request {
            values: &known,
            enabled: &vec![true; self.blocks],
        };
        let disabled = Disabled::new(self, request, &mut Vec::new());
        let mut constraints = self.constraints.iter().enumerate();
        constraints.all(|(number, constraint)| {
            let result = results[constraint.expr.index()];
            if matches!(constraint.kind, Kind::Soft { .. }) {
                result.is_some() || disabled.out.get(number) == Some(&true)
            } else {
                result == Some(1)
            }
        })
    }

    /// The value of each expression for these values of the variables, given in the
    /// order they were made, `None` where it is undefined.
    pub(crate) fn results(&self, values: &[u64]) -> Vec<Option<u64>> {
        let mut results: Vec<Option<u64>> = Vec::with_capacity(self.nodes.len());
        for (node, width) in &self.nodes {
            let operand = |expr: Expr| (self.width(expr), results[expr.index()]);
            let result = evaluate(node, *width, values, operand);
            results.push(result);
        }
        results
    }
}

impl Model {
    /// This model in which each soft constraint listed in `lifted` also holds where
    /// the condition listed with it is 1, and a distribution of one weighs only where
    /// it is not: `soft (condition || constraint)`, which is what a `disable soft`
    /// under a random condition makes of the constraints it covers (18.5.13.2). A
    /// constraint can be listed more than once.
    pub(crate) fn relaxed(&self, lifted: &[(ConstraintId, Expr)]) -> Model {
        let nodes = self.nodes.iter().enumerate();
        // There are fewer than 2^32 expressions.
        let shared = nodes.map(|(number, node)| (node.clone(), Expr(number as u32)));
        let mut builder = ModelBuilder {
            model: self.clone(),
            shared: shared.collect(),
        };
        for &(id, condition) in lifted {
            let required = builder.model.constraints[id.0].expr;
            builder.model.constraints[id.0].expr = builder.logical_or(condition, required);
            let Some(dist) = &builder.model.constraints[id.0].dist else {
                continue;
            };
            let guard = dist.guard;
            let outside = builder.logical_not(condition);
            let guard = match guard {
                Some(guard) => builder.logical_and(guard, outside),
                None => outside,
            };
            if let Some(dist) = &mut builder.model.constraints[id.0].dist {
                dist.guard = Some(guard);
            }
        }
        builder.model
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
    pub(crate) model: Model,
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
        self.model.constraints.push(Constraint {
            expr,
            block,
            kind: Kind::Hard,
            dist: None,
        });
        ConstraintId(self.model.constraints.len() - 1)
    }

    /// A [`constraint`](Self::constraint) that is soft (18.5.13): `guard -> expr`, or
    /// `expr` without a guard, holds unless that contradicts the hard constraints or
    /// soft ones of higher priority, and is left out otherwise. A soft constraint made
    /// later has a higher priority than one made earlier (18.5.13.1), and the parts of
    /// a call come in ascending priority.
    ///
    /// Panics as [`constraint`](Self::constraint) does, or if the guard is not a
    /// Boolean.
    #[track_caller]
    pub fn soft(&mut self, block: BlockId, guard: Option<Expr>, expr: Expr) -> ConstraintId {
        self.require("soft", 0, expr, Width::BOOLEAN);
        let implied = match guard {
            Some(guard) => self.implies(guard, expr),
            None => expr,
        };
        let constraint = self.constraint(block, implied);
        self.model.constraints[constraint.0].kind = Kind::Soft { guard, expr };
        constraint
    }

    /// A [`dist`](Self::dist) that is soft: where what it requires of the expression
    /// cannot be kept, it is left out as a whole, weights included.
    ///
    /// Panics as [`dist`](Self::dist) does.
    #[track_caller]
    pub fn soft_dist(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        let constraint = self.dist(block, guard, expr, items);
        self.model.constraints[constraint.0].kind = Kind::Soft { guard, expr };
        constraint
    }

    /// `disable soft` (18.5.13.2) for each of the `variables`: while `block` is
    /// enabled and `guard`, if there is one, is 1, the soft constraints made before
    /// this one, and those of earlier parts of a call, that read one of them are left
    /// out. What the condition of a soft constraint reads does not count.
    ///
    /// Panics if the guard is not a Boolean, one of `variables` is not a variable or
    /// the builder does not have the block.
    #[track_caller]
    pub fn disable_soft(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        variables: &[Expr],
    ) -> ConstraintId {
        // Whether each expression reads one of the variables.
        let mut reads = vec![false; self.model.nodes.len()];
        for (position, &variable) in variables.iter().enumerate() {
            let is_variable = matches!(self.model.node(variable), Node::Variable(_));
            assert!(
                is_variable,
                "`disable_soft`, operand {position}: not a variable"
            );
            reads[variable.index()] = true;
        }
        for (at, (node, _)) in self.model.nodes.iter().enumerate() {
            reads[at] |= node.operands().any(|operand| reads[operand.index()]);
        }
        let constraints = self.model.constraints.iter().enumerate();
        let covers = constraints
            .filter_map(|(number, constraint)| {
                let Kind::Soft { expr, .. } = constraint.kind else {
                    return None;
                };
                let items = constraint.dist.iter().flat_map(|dist| {
                    let numbers = dist.items.iter().flat_map(DistItem::numbers);
                    dist.matches.iter().copied().chain(numbers)
                });
                let mut read = std::iter::once(expr).chain(items);
                read.any(|expr| reads[expr.index()])
                    .then_some(ConstraintId(number))
            })
            .collect();
        let required = match guard {
            Some(guard) => {
                self.require("disable_soft", 0, guard, Width::BOOLEAN);
                // Fails only where the guard cannot be evaluated.
                self.equal(guard, guard)
            }
            None => self.constant(Width::BOOLEAN, 1),
        };
        let constraint = self.constraint(block, required);
        self.model.constraints[constraint.0].kind = Kind::DisableSoft {
            guard,
            variables: variables.into(),
            covers,
        };
        constraint
    }

    /// Requires, while `block` is enabled and `guard`, if there is one, is 1, that
    /// `expr` matches one of the `items` with a weight that is not 0, and weighs its
    /// values as `expr dist { items }` does (18.5.3): an item is chosen in proportion
    /// to its weight among those that some solution matches, then a solution that
    /// matches it, all equally likely. The `matches` of each item have to be about
    /// `expr`.
    ///
    /// The guard, weights and bounds may depend on random variables. Among the
    /// solutions in which these have given values and the guard is 1, the items then
    /// occur in the ratio of their weights. Distributions that share random
    /// variables, directly or through other constraints, are all met so where every
    /// solution keeps a probability above 0; those in a smallest set that cannot be
    /// choose their items by weight alone; otherwise solutions are as close to
    /// uniform as that allows. A call reaches its limit where the items of those
    /// that share variables have more than 256 combinations, or where their
    /// probabilities depend on how many solutions each has and counting these takes
    /// more than 65,536 combinations of values.
    ///
    /// Panics if the builder does not have the block, there is no item or more than
    /// one default, the guard, a `matches` or a `within` is not a Boolean, or two bounds differ
    /// in width.
    #[track_caller]
    pub fn dist(
        &mut self,
        block: BlockId,
        guard: Option<Expr>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        assert!(!items.is_empty(), "`dist`: the list of items is empty");
        let defaults = |item: &&DistItem| matches!(item, DistItem::Default { .. });
        assert!(
            items.iter().filter(defaults).count() <= 1,
            "`dist`: there is more than one default"
        );
        let mut listed = self.constant(Width::BOOLEAN, 0);
        for (position, item) in items.iter().enumerate() {
            if let DistItem::Matching {
                matches,
                bounds: (low, high),
                ..
            } = *item
            {
                self.require("dist", position, matches, Width::BOOLEAN);
                let width = self.width(low);
                self.require("dist", position, high, width);
                listed = self.logical_or(listed, matches);
            }
            if let DistItem::Default { within, .. } = *item {
                self.require("dist", position, within, Width::BOOLEAN);
            }
        }
        let unlisted = self.logical_not(listed);
        let matched: Box<[Expr]> = items
            .iter()
            .map(|item| match *item {
                DistItem::Matching { matches, .. } => matches,
                DistItem::Default { within, .. } => match *self.model.node(within) {
                    Node::Constant(1) => unlisted,
                    _ => self.logical_and(unlisted, within),
                },
            })
            .collect();
        // Only what narrowing cannot do without, as it goes through the constraint
        // more than once in a call: nothing to test a constant weight, or that a
        // variable is defined.
        let mut member = None;
        for (item, &matches) in items.iter().zip(&matched) {
            let (DistItem::Matching { weight, .. } | DistItem::Default { weight, .. }) = *item;
            let part = match *self.model.node(weight) {
                Node::Constant(0) => continue,
                Node::Constant(_) => matches,
                _ => {
                    let zero = self.constant(self.width(weight), 0);
                    let weighs = self.not_equal(weight, zero);
                    self.logical_and(matches, weighs)
                }
            };
            member = Some(match member {
                Some(before) => self.logical_or(before, part),
                None => part,
            });
        }
        let mut member = member.unwrap_or_else(|| self.constant(Width::BOOLEAN, 0));
        // An undefined expression matches nothing, whatever the items say, and random
        // values that leave a weight or a bound undefined are no solution (18.3), also
        // where another item matches.
        for part in std::iter::once(expr).chain(items.iter().flat_map(DistItem::numbers)) {
            if !matches!(self.model.node(part), Node::Variable(_) | Node::Constant(_)) {
                let defined = self.equal(part, part);
                member = self.logical_and(member, defined);
            }
        }
        if let Some(guard) = guard {
            member = self.implies(guard, member);
        }
        let constraint = self.constraint(block, member);
        self.model.constraints[constraint.0].dist = Some(Box::new(Distribution {
            guard,
            expr,
            items: items.into(),
            matches: matched,
        }));
        constraint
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
