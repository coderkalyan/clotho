// SPDX-License-Identifier: MIT

//! Constraints as a graph of expressions.

use std::collections::HashMap;
use std::collections::hash_map::Entry;
use std::ops::RangeInclusive;

use crate::join::join as join_parts;
use crate::request::{ModelId, Part, Value};
use crate::set::Range;
use crate::settle::{Within, settle_within};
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

/// How a [list](ModelBuilder::list) combines the members that the parts of a call give
/// it. Each is described at [`ModelBuilder::list`].
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum ListOperation {
    /// The sum of the members.
    Sum,
    /// The product of the members.
    Product,
    /// The bitwise and of the members.
    And,
    /// The bitwise or of the members.
    Or,
    /// The bitwise exclusive or of the members.
    Xor,
    /// Whether the members are pairwise different.
    Unique,
    /// Whether a member equals a value.
    Contains,
    /// The member at a position.
    Element,
}

impl ListOperation {
    /// Every operation, each at the position `operation as usize`.
    pub(crate) const ALL: &[ListOperation] = {
        use ListOperation::*;
        &[Sum, Product, And, Or, Xor, Unique, Contains, Element]
    };
}

/// A list of a model, whose members are the outputs of parts of a call.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct List {
    number: usize,
    expr: Expr,
}

impl List {
    /// The number of the list, from 0 in the order the lists were made, by which
    /// [`Member::list`](crate::Member::list) refers to it.
    pub fn index(self) -> usize {
        self.number
    }

    /// What the list's members give, as an operand.
    pub fn expr(self) -> Expr {
        self.expr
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
        HasValue,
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
            HasValue => "has_value",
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
        /// An index past the end is of something that does not exist
        /// ([`Cause::Missing`](crate::Cause::Missing)); else it is an invalid one.
        missing: bool,
    },
    /// Whether the operands, at least two and in ascending order here, are all
    /// different.
    Unique(Box<[Expr]>),
    /// The sum of at least two operands, in ascending order here.
    Sum(Box<[Expr]>),
    /// The list with this number, which joining the parts of a call replaces with
    /// what its members give.
    List {
        operation: ListOperation,
        number: u32,
        /// The Boolean `present`, then the operands of the operation.
        operands: Box<[Expr]>,
    },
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
            Node::Unique(operands) | Node::Sum(operands) | Node::List { operands, .. } => {
                ([None; 3], operands)
            }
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
            Node::Unique(operands) | Node::Sum(operands) | Node::List { operands, .. } => {
                operands.iter_mut().for_each(|each| *each = map(*each));
            }
        }
        node
    }
}

/// One item of a distribution (18.5.3). The caller says what the item matches, a
/// Boolean that compares the expression as `inside` would: values of an item can be
/// compared in a type of their own. Beside it, an item has what it is weighed by.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum DistItem {
    /// `value := weight` or `value :/ weight`.
    Value {
        /// Whether the expression matches the value.
        matches: Expr,
        /// The value. One that is random is drawn before an item is chosen.
        value: Expr,
        /// The weight, of any width, read as unsigned.
        weight: Expr,
    },
    /// `[low:high] := weight` or `:/ weight`.
    Range {
        /// Whether the expression matches the range.
        matches: Expr,
        /// The first value of the range, of the type that `:=` counts its values in.
        low: Expr,
        /// The last value, of the width of `low`. Below `low`, the range has no
        /// value and the item is never chosen.
        high: Expr,
        /// The weight, of any width, read as unsigned.
        weight: Expr,
        /// Whether `low` and `high` are signed numbers.
        signed: bool,
        /// Whether `weight` is that of each value of the range (`:=`), and not of all
        /// of them together (`:/`).
        each: bool,
    },
    /// `default :/ weight`: the values that no other item matches.
    Default {
        /// Whether the expression has a value that the item can cover: a comparison
        /// can widen the expression past the values of its own type.
        within: Expr,
        /// The weight of all these values together, read as unsigned.
        weight: Expr,
    },
}

/// The nested `if`s and `->`s that a constraint of its own is inside (18.5.12): of
/// its conditions, the outermost first, each is read only where those before it
/// are 1, and one that is 0 hides all that is inside, also where one around it
/// depends on random variables. Those inside one another share what is made of
/// the conditions that they have in common.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) struct Guard {
    /// 0 where a condition is 0: there is no constraint.
    pub(crate) live: Expr,
    /// Undefined or an error where a condition that is read is, which is then one
    /// of the constraint.
    pub(crate) on: Expr,
}

impl Guard {
    /// The same guard with each expression as `there` has it.
    pub(crate) fn map(self, there: impl Fn(Expr) -> Expr) -> Guard {
        Guard {
            live: there(self.live),
            on: there(self.on),
        }
    }
}

/// What a model keeps of a distribution, beside the constraint that says an item of
/// it with a weight above 0 matches.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Distribution {
    /// The conditions that it was made under.
    pub(crate) guard: Option<Guard>,
    /// What the weights are on.
    pub(crate) expr: Expr,
    pub(crate) items: Box<[DistItem]>,
    /// Whether the expression matches each item, the default's included.
    pub(crate) matches: Box<[Expr]>,
    /// Whether each item that is a range has a value.
    pub(crate) some: Box<[Option<Expr>]>,
}

impl Distribution {
    /// Whether it applies, given what `known` says of its condition; `None` where
    /// that does not tell.
    pub(crate) fn applies(&self, known: impl Fn(Expr) -> Option<u64>) -> Option<bool> {
        match self.guard {
            None => Some(true),
            Some(guard) => known(guard.live).map(|value| value != 0),
        }
    }

    /// The Boolean that is 0 where a condition is, if the distribution has any.
    pub(crate) fn condition(&self) -> Option<Expr> {
        self.guard.map(|guard| guard.live)
    }

    /// What a call has to have a value for before the distribution can weigh: the
    /// condition, and the weights and bounds of the items.
    pub(crate) fn inputs(&self) -> impl Iterator<Item = Expr> {
        self.condition().into_iter().chain(self.numbers())
    }

    /// What choosing an item looks at: what each matches, and whether the ranges have
    /// values. The constraint need not be computed from these, as it may test several
    /// items as one set.
    pub(crate) fn looked_at(&self) -> impl Iterator<Item = Expr> {
        let some = self.some.iter().copied().flatten();
        self.matches.iter().copied().chain(some)
    }

    /// The weights and bounds of the items, and whether their ranges have values.
    pub(crate) fn numbers(&self) -> impl Iterator<Item = Expr> {
        let items = self.items.iter().flat_map(DistItem::numbers);
        items.chain(self.some.iter().copied().flatten())
    }
}

impl DistItem {
    /// The weight.
    pub(crate) fn weight(&self) -> Expr {
        match *self {
            DistItem::Value { weight, .. }
            | DistItem::Range { weight, .. }
            | DistItem::Default { weight, .. } => weight,
        }
    }

    /// The weight and what the item compares with.
    pub(crate) fn numbers(&self) -> impl Iterator<Item = Expr> + use<> {
        let bounds = match *self {
            DistItem::Value { value, .. } => [Some(value), None],
            DistItem::Range { low, high, .. } => [Some(low), Some(high)],
            DistItem::Default { .. } => [None, None],
        };
        std::iter::once(self.weight()).chain(bounds.into_iter().flatten())
    }

    /// The item with each of its expressions replaced.
    pub(crate) fn map(&self, map: impl Fn(Expr) -> Expr) -> DistItem {
        match *self {
            DistItem::Value {
                matches,
                value,
                weight,
            } => DistItem::Value {
                matches: map(matches),
                value: map(value),
                weight: map(weight),
            },
            DistItem::Range {
                matches,
                low,
                high,
                weight,
                signed,
                each,
            } => DistItem::Range {
                matches: map(matches),
                low: map(low),
                high: map(high),
                weight: map(weight),
                signed,
                each,
            },
            DistItem::Default { within, weight } => DistItem::Default {
                within: map(within),
                weight: map(weight),
            },
        }
    }
}

/// One `solve ... before` (18.5.9): while `block` is enabled, the variables of
/// `before` are solved before those of `after`. The variables are given by number.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Ordering {
    pub(crate) block: BlockId,
    pub(crate) before: Box<[usize]>,
    pub(crate) after: Box<[usize]>,
}

#[derive(Clone, Debug)]
struct Constraint {
    expr: Expr,
    block: BlockId,
    dist: Option<Box<Distribution>>,
    soft: Option<Box<Soft>>,
}

/// What a model keeps of a soft constraint or a `disable soft`.
#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) struct Soft {
    /// Where it ranks among the soft constraints: compared element by element, and
    /// the greater one is the stronger (18.5.13.1).
    pub(crate) priority: Box<[u32]>,
    pub(crate) kind: SoftKind,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) enum SoftKind {
    /// A constraint that is discarded where it contradicts stronger ones.
    Prefer {
        /// The conditions outside `soft`.
        guard: Option<Guard>,
        /// What follows `soft`; for a `dist`, that an item matches.
        condition: Expr,
        /// The conditions of the `disable soft`s that cover it, `None` for one without:
        /// set where models are joined, and `guard` then has them.
        disables: Box<[Option<Expr>]>,
        /// The guard without what `disable soft`s add to it, and the Boolean that holds
        /// where its conditions are defined. An error in one is one of the call, also
        /// where the constraint is discarded, as only what follows `soft` is (18.5.12).
        written: Option<(Guard, Expr)>,
    },
    /// `disable soft` (18.5.13.2): discards the weaker soft constraints that read a
    /// bit of one of the operands.
    Disable {
        guard: Option<Guard>,
        /// Variables.
        operands: Box<[Expr]>,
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
    /// What a part with the model gives to a list, in the order of
    /// [`ModelBuilder::output`].
    outputs: Vec<Expr>,
    /// Each list's expression and the number of the list whose members it takes, in the
    /// order of the lists' numbers.
    lists: Vec<(Expr, usize)>,
    orderings: Vec<Ordering>,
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

    /// The variable orderings, in the order they were made.
    pub(crate) fn orderings(&self) -> &[Ordering] {
        &self.orderings
    }

    /// The number of constraints.
    pub(crate) fn constraint_count(&self) -> usize {
        self.constraints.len()
    }

    /// The block of a constraint.
    pub(crate) fn block(&self, constraint: ConstraintId) -> BlockId {
        self.constraints[constraint.0].block
    }

    /// The distribution of a constraint that [`ModelBuilder::dist`] made.
    pub(crate) fn dist(&self, constraint: ConstraintId) -> Option<&Distribution> {
        self.constraints[constraint.0].dist.as_deref()
    }

    /// What makes a constraint soft, or a `disable soft`.
    pub(crate) fn soft(&self, constraint: ConstraintId) -> Option<&Soft> {
        self.constraints[constraint.0].soft.as_deref()
    }

    /// Whether the model has a `disable soft`.
    pub(crate) fn disables(&self) -> bool {
        self.constraints.iter().any(|constraint| {
            matches!(
                constraint.soft.as_deref(),
                Some(Soft {
                    kind: SoftKind::Disable { .. },
                    ..
                })
            )
        })
    }

    /// Calls `visit` with each variable that `expr` reads, once.
    pub(crate) fn variables_read(&self, expr: Expr, mut visit: impl FnMut(Expr)) {
        let mut pending = vec![expr];
        let mut seen = std::collections::HashSet::new();
        while let Some(expr) = pending.pop() {
            if seen.insert(expr) {
                match self.node(expr) {
                    Node::Variable(_) => visit(expr),
                    node => pending.extend(node.operands()),
                }
            }
        }
    }

    /// The outputs, in the order they were made.
    pub(crate) fn outputs(&self) -> &[Expr] {
        &self.outputs
    }

    /// The number of lists.
    pub(crate) fn lists(&self) -> usize {
        self.lists.len()
    }

    /// The operation, width and operands of list `number`, which the model has to have,
    /// the Boolean `present` left out.
    pub(crate) fn list(&self, number: usize) -> (ListOperation, Width, &[Expr]) {
        let expr = self.lists[number].0;
        let Node::List {
            operation,
            operands,
            ..
        } = self.node(expr)
        else {
            unreachable!("a list");
        };
        (*operation, self.width(expr), &operands[1..])
    }

    /// The number of the list whose members list `number` takes: its own, or that of
    /// the list it was made [over](ModelBuilder::list_over).
    pub(crate) fn list_members(&self, number: usize) -> usize {
        self.lists[number].1
    }

    /// The number of blocks.
    pub(crate) fn blocks(&self) -> usize {
        self.blocks
    }

    /// Whether a call in which no variable is random, such as `randomize(null)`
    /// (18.11.1), succeeds with these values of the variables, given in the order they
    /// were made: every hard constraint holds, `disable soft` applied, and no
    /// constraint reads an error. A soft constraint does not have to hold. The values
    /// declared with [`variable_in`](ModelBuilder::variable_in) do not matter.
    ///
    /// A [list](ModelBuilder::list) has no members here.
    ///
    /// Panics if there is not one value per variable or a value does not fit its
    /// width.
    pub fn accepts(&self, values: &[u64]) -> bool {
        assert_eq!(values.len(), self.variables.len(), "wrong number of values");
        for (number, (&expr, &value)) in self.variables.iter().zip(values).enumerate() {
            let fits = value <= self.width(expr).max_value();
            assert!(fits, "value {value} of variable {number} does not fit");
        }
        // The steps of a call, which leave nothing to draw.
        let values: Vec<Value> = values.iter().map(|&value| Value::Known(value)).collect();
        let enabled = vec![true; self.blocks];
        let part = Part {
            model: ModelId(0),
            values: &values,
            enabled: &enabled,
            links: &[],
            priority: &[],
            member: None,
            borrowed: &[],
        };
        let joined = join_parts(std::slice::from_ref(self), &[part]).model;
        let count = joined.nodes().len();
        let expressions: Vec<Expr> = (0..count).map(|index| joined.expression(index)).collect();
        let constraints: Vec<(ConstraintId, Expr)> = joined.constraints().collect();
        let within = Within {
            expressions: &expressions,
            constraints: &constraints,
        };
        let mut results = vec![Value::Known(0); expressions.len()];
        matches!(
            settle_within(&joined, &values, &within, &mut results),
            Ok(Some(_))
        )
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

    /// The list with this [`List::index`], or `None` if the builder has none.
    pub fn list_at(&self, index: u32) -> Option<List> {
        let number = index as usize;
        let &(expr, _) = self.model.lists.get(number)?;
        Some(List { number, expr })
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
                HasValue => self.has_value(operand),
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
            Node::Table {
                index,
                ref entries,
                missing,
            } => self.table_of(index, width, entries, missing),
            Node::Unique(ref operands) => self.unique(operands),
            Node::Sum(ref operands) => self.sum(width, operands),
            Node::List { .. } => unreachable!("a list is made with its members"),
        }
    }

    /// A list: `operation` on the members that parts of a call give it
    /// ([`Part::member`](crate::Part::member)), with a result of `width` bits. Its
    /// members are the [outputs](Self::output) of those parts, in the order of the
    /// parts. The result is an error unless the Boolean `present` is 1: it says that
    /// what the members stand for is there, as an array reached through a handle.
    ///
    /// The members of `Sum`, `Product`, `And`, `Or` and `Xor` have `width` bits, one
    /// output each, and there are no `operands`; without members the result is the
    /// operator's identity (7.12.3). The result of `Unique` and `Contains` is a
    /// Boolean:
    ///
    /// - `Unique`: the `operands` and the members, one output each and all of one
    ///   width, are pairwise different as [`unique`](Self::unique) says (18.5.4).
    /// - `Contains`: the one operand equals one of the members, one output each, of its
    ///   width (11.4.13).
    ///
    /// Every member is read, so an error or an undefined value in any is one of the
    /// result.
    ///
    /// `Element` is the member at the unsigned position that the one operand gives,
    /// from 0, each with one output of `width` bits. A member whose value is an error
    /// ([`has_value`](Self::has_value)) cannot be selected. The result is undefined at a
    /// position past the last member and at a member that cannot be selected.
    ///
    /// Panics if `width` is not as the operation requires, `present` is not a Boolean
    /// or the operation has another number of operands.
    #[track_caller]
    pub fn list(
        &mut self,
        operation: ListOperation,
        width: Width,
        present: Expr,
        operands: &[Expr],
    ) -> List {
        let own = self.model.lists.len();
        self.add_list(own, operation, width, present, operands)
    }

    /// [`list`](Self::list) on the members of `other`: each part that is a member of
    /// `other` is one of this list too, so that several constraints over one array take
    /// its members once.
    ///
    /// Panics as [`list`](Self::list) does, or if `other` is a list of another builder.
    #[track_caller]
    pub fn list_over(
        &mut self,
        other: List,
        operation: ListOperation,
        width: Width,
        present: Expr,
        operands: &[Expr],
    ) -> List {
        let found = self.model.lists.get(other.number);
        let found = found.filter(|&&(expr, _)| expr == other.expr);
        let &(_, members) = found.expect("`list_over`: a list of another builder");
        self.add_list(members, operation, width, present, operands)
    }

    /// The list with the next number on the members of list `members`, which is that
    /// number for members of its own.
    #[track_caller]
    pub(crate) fn add_list(
        &mut self,
        members: usize,
        operation: ListOperation,
        width: Width,
        present: Expr,
        operands: &[Expr],
    ) -> List {
        use ListOperation::*;
        self.require("list", 0, present, Width::BOOLEAN);
        let allowed = match operation {
            Sum | Product | And | Or | Xor => operands.is_empty(),
            Unique => true,
            Contains | Element => operands.len() == 1,
        };
        assert!(
            allowed,
            "`list`: {} operands for {operation:?}",
            operands.len()
        );
        if let Unique | Contains = operation {
            assert!(
                width == Width::BOOLEAN,
                "`list`: the result of {operation:?} is a Boolean"
            );
        }
        if let (Unique, Some(&first)) = (operation, operands.first()) {
            let width = self.width(first);
            self.require_all("list", operands, width);
        }
        let number = self.model.lists.len();
        let operands = [&[present], operands].concat().into();
        let node = Node::List {
            operation,
            // There are no more lists than expressions.
            number: u32::try_from(number).expect("too many lists"),
            operands,
        };
        let expr = self.push(node, width);
        self.model.lists.push((expr, members));
        List { number, expr }
    }

    /// `value` where each of the Booleans `conditions` is 1, and else undefined: the value
    /// at an index that may name none, or of an array that may not be there. The
    /// conditions are combined with the strict [`and`](Self::and), so that an error in one
    /// is one of the result whatever the others are. A condition that depends on random
    /// values excludes those that make it 0, which is no error (18.5.12). Without
    /// conditions it is `value`.
    ///
    /// Panics if a condition is not a Boolean.
    #[track_caller]
    pub fn defined_where(&mut self, conditions: &[Expr], value: Expr) -> Expr {
        self.only_where(conditions, value, false)
    }

    /// [`defined_where`](Self::defined_where) for conditions that say whether what
    /// `value` is read from exists: where they are 0, `value` is missing, so that a
    /// soft constraint that reads it is discarded (18.5.13).
    #[track_caller]
    pub(crate) fn present_where(&mut self, conditions: &[Expr], value: Expr) -> Expr {
        self.only_where(conditions, value, true)
    }

    #[track_caller]
    fn only_where(&mut self, conditions: &[Expr], value: Expr, missing: bool) -> Expr {
        self.require_all("defined_where", conditions, Width::BOOLEAN);
        let Some(defined) = (conditions.iter().copied()).reduce(|all, next| self.and(all, next))
        else {
            return value;
        };
        let width = self.width(value);
        let not = self.not(defined);
        let undefined = self.table_of(not, width, &[0], missing);
        self.select(defined, value, undefined)
    }

    /// Makes `expr` an output of the model: what a part with it gives to a list, after
    /// the outputs made before. Returns its number, from 0.
    pub fn output(&mut self, expr: Expr) -> usize {
        assert!(
            expr.index() < self.model.nodes.len(),
            "an expression of another builder"
        );
        self.model.outputs.push(expr);
        self.model.outputs.len() - 1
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
            dist: None,
            soft: None,
        });
        ConstraintId(self.model.constraints.len() - 1)
    }

    /// Whether `value` is from `low` to `high`, compared as signed numbers if
    /// `signed`: a member of a set that is a range. Strict, so that an undefined
    /// operand or an error in one is one of the result (18.3, 18.5.12).
    ///
    /// Panics unless the three have one width.
    #[track_caller]
    pub fn in_range(&mut self, value: Expr, low: Expr, high: Expr, signed: bool) -> Expr {
        let (above, below) = if signed {
            (
                self.less_equal_signed(low, value),
                self.less_equal_signed(value, high),
            )
        } else {
            (self.less_equal(low, value), self.less_equal(value, high))
        };
        self.and(above, below)
    }

    /// Whether any of the Booleans `members` holds, one for each member of a set:
    /// their bit-wise or, which is strict, so that an error in one member is one of
    /// the set also where another matches (18.3, 18.5.12). `None` without members.
    #[track_caller]
    pub fn any_of(&mut self, members: impl IntoIterator<Item = Expr>) -> Option<Expr> {
        let mut members = members.into_iter();
        let first = members.next()?;
        Some(members.fold(first, |any, member| self.or(any, member)))
    }

    /// [`any_of`](Self::any_of), with the members that are tests of one value for a
    /// set joined into one test for their union, which narrowing turns into the values
    /// that the value can have.
    #[track_caller]
    fn any_as_sets(&mut self, members: impl IntoIterator<Item = Expr>) -> Option<Expr> {
        let mut others = Vec::new();
        let mut sets: Vec<(Expr, Vec<RangeInclusive<u64>>)> = Vec::new();
        let mut positions = HashMap::new();
        for member in members {
            let Node::Inside { value, ref ranges } = *self.model.node(member) else {
                others.push(member);
                continue;
            };
            let ranges: Vec<_> = ranges.iter().map(|range| range.low..=range.high).collect();
            let at = *positions.entry(value).or_insert_with(|| {
                sets.push((value, Vec::new()));
                sets.len() - 1
            });
            sets[at].1.extend(ranges);
        }
        for (value, ranges) in sets {
            others.push(self.inside(value, &ranges));
        }
        self.any_of(others)
    }

    /// Whether `low` and `high` are constants with `low <= high`, as signed numbers
    /// if `signed`.
    fn constants_in_order(&self, low: Expr, high: Expr, signed: bool) -> bool {
        let (Node::Constant(from), Node::Constant(to)) =
            (self.model.node(low), self.model.node(high))
        else {
            return false;
        };
        // Flipping the sign bit puts two's complement numbers in unsigned order.
        let flip = if signed {
            1 << (self.width(low).bits() - 1)
        } else {
            0
        };
        (from ^ flip) <= (to ^ flip)
    }

    /// Requires, while `block` is enabled and each of the `guards` is 1, that
    /// `expr` matches one of the `items` with a weight that is not 0, and weighs its
    /// values as `expr dist { items }` does (18.5.3): an item is chosen in proportion
    /// to its weight among those that some solution matches, then a solution that
    /// matches it, all equally likely.
    ///
    /// An undefined value or an error in any item, bound or weight is one of the
    /// constraint, also where another item matches; a guard that is 0 hides it all.
    ///
    /// The `guards` are the conditions of the `if`s around the constraint, the
    /// outermost first, and count as nested `if`s do: each is read only where those
    /// before it are 1, so that an error in one is one of the constraint whatever a
    /// later one is (18.5.12).
    ///
    /// The guards, weights and bounds may depend on random variables. The distribution
    /// then weighs with the values that these have in a solution drawn without its
    /// weights. Distributions whose variables constraints connect have their items
    /// chosen by the product of their weights, and the result is then
    /// [approximate](crate::Solution::approximate).
    ///
    /// What the items are matched by and what they are weighed by are given apart:
    /// every random variable that `matches` reads, beside those of `expr`, has to be
    /// read by the item's value or bounds too, which is what has it drawn before an
    /// item is chosen. The `low` and `high` of a range are of the type in which
    /// `low <= high` is compared, as signed numbers if `signed`: a range for which
    /// that does not hold matches nothing and has no weight.
    ///
    /// Panics if the builder does not have the block, there is no item or more than
    /// one default, a guard or what an item matches is not a Boolean, or the bounds
    /// of a range differ in width.
    #[track_caller]
    pub fn dist(
        &mut self,
        block: BlockId,
        guards: &[Expr],
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        let guard = self.guard("dist", guards);
        self.dist_within(block, guard, expr, items)
    }

    /// [`dist`](Self::dist) inside a guard that is made.
    #[track_caller]
    pub(crate) fn dist_within(
        &mut self,
        block: BlockId,
        guard: Option<Guard>,
        expr: Expr,
        items: &[DistItem],
    ) -> ConstraintId {
        assert!(!items.is_empty(), "`dist`: the list of items is empty");
        let defaults = |item: &&DistItem| matches!(item, DistItem::Default { .. });
        assert!(
            items.iter().filter(defaults).count() <= 1,
            "`dist`: there is more than one default"
        );
        // What each item matches; none for the default.
        let mut listed: Vec<Option<Expr>> = Vec::with_capacity(items.len());
        // For each range, whether it has a value.
        let mut some: Vec<Option<Expr>> = vec![None; items.len()];
        for (position, item) in items.iter().enumerate() {
            listed.push(match *item {
                DistItem::Value { matches, value, .. } => {
                    self.require("dist", position, matches, Width::BOOLEAN);
                    // An error in the value is one of the item, also where what the
                    // item matches does not read it. A constant has none.
                    match self.model.node(value) {
                        Node::Constant(_) => Some(matches),
                        _ => {
                            let defined = self.defined(value);
                            Some(self.and(matches, defined))
                        }
                    }
                }
                DistItem::Range {
                    matches,
                    low,
                    high,
                    signed,
                    ..
                } => {
                    self.require("dist", position, high, self.width(low));
                    self.require("dist", position, matches, Width::BOOLEAN);
                    // A range whose bounds are reversed has no value (11.4.13),
                    // whatever the caller says it matches. This reads both bounds, so
                    // that an error in one is one of the item.
                    let ordered = match signed {
                        true => self.less_equal_signed(low, high),
                        false => self.less_equal(low, high),
                    };
                    some[position] = Some(ordered);
                    match self.constants_in_order(low, high, signed) {
                        true => Some(matches),
                        false => Some(self.and(matches, ordered)),
                    }
                }
                DistItem::Default { within, .. } => {
                    self.require("dist", position, within, Width::BOOLEAN);
                    None
                }
            });
        }
        // What the default matches.
        let otherwise = items.iter().find_map(|item| match *item {
            DistItem::Default { within, .. } => Some(within),
            _ => None,
        });
        let unlisted = otherwise.map(|within| {
            let others = self.any_as_sets(listed.iter().flatten().copied());
            let others = others.unwrap_or_else(|| self.constant(Width::BOOLEAN, 0));
            let other = self.logical_not(others);
            self.and(within, other)
        });
        let matched: Box<[Expr]> = (listed.into_iter())
            .map(|matches| matches.or(unlisted).expect("there is a default"))
            .collect();
        let weighed: Vec<Expr> = (items.iter().zip(&matched))
            .map(|(item, &matches)| {
                let weight = item.weight();
                match *self.model.node(weight) {
                    Node::Constant(0) => {
                        let never = self.constant(Width::BOOLEAN, 0);
                        self.and(matches, never)
                    }
                    // Nothing to test.
                    Node::Constant(_) => matches,
                    _ => {
                        let zero = self.constant(self.width(weight), 0);
                        let weighs = self.not_equal(weight, zero);
                        self.and(matches, weighs)
                    }
                }
            })
            .collect();
        // Strict throughout, so that an undefined value or an error anywhere in the
        // distribution is one of the constraint.
        let member = self.any_as_sets(weighed);
        let member = member.expect("an item");
        // Also where no item reads the expression.
        let defined = self.defined(expr);
        let member = self.and(member, defined);
        let member = self.inside_guard(guard, member);
        let constraint = self.constraint(block, member);
        self.model.constraints[constraint.0].dist = Some(Box::new(Distribution {
            guard,
            expr,
            items: items.into(),
            matches: matched,
            some: some.into(),
        }));
        constraint
    }

    /// Requires `condition`, a Boolean, while `block` is enabled and each of the
    /// `guards`, which count as in [`dist`](Self::dist), is 1, unless that
    /// contradicts stronger constraints: a soft constraint (18.5.13). Of two, the one with the greater `priority`, compared
    /// element by element, is the stronger; a part's [priority](crate::Part::priority)
    /// comes before it. Two soft constraints of a call must not have the same.
    ///
    /// Each from the strongest down is kept if it has a solution together with the
    /// constraints and the soft ones kept before it. One whose `condition` cannot be
    /// evaluated only for want of a value ([`Cause::Missing`](crate::Cause::Missing))
    /// is discarded; any other error in it is one of the call, as is every error in
    /// a guard that is read.
    ///
    /// Panics as [`constraint`](Self::constraint) does.
    #[track_caller]
    pub fn soft(
        &mut self,
        block: BlockId,
        guards: &[Expr],
        condition: Expr,
        priority: &[u32],
    ) -> ConstraintId {
        let guard = self.guard("soft", guards);
        self.soft_within(block, guard, condition, priority)
    }

    /// [`soft`](Self::soft) inside a guard that is made.
    #[track_caller]
    pub(crate) fn soft_within(
        &mut self,
        block: BlockId,
        guard: Option<Guard>,
        condition: Expr,
        priority: &[u32],
    ) -> ConstraintId {
        self.require("soft", 0, condition, Width::BOOLEAN);
        let holds = self.inside_guard(guard, condition);
        let constraint = self.constraint(block, holds);
        self.prefer(constraint, guard, condition, priority);
        constraint
    }

    /// A [`dist`](Self::dist) that is a [soft](Self::soft) constraint: it is
    /// discarded for the values that it allows, never for its weights.
    ///
    /// Panics as `dist` does.
    #[track_caller]
    pub fn soft_dist(
        &mut self,
        block: BlockId,
        guards: &[Expr],
        expr: Expr,
        items: &[DistItem],
        priority: &[u32],
    ) -> ConstraintId {
        let guard = self.guard("soft_dist", guards);
        self.soft_dist_within(block, guard, expr, items, priority)
    }

    /// [`soft_dist`](Self::soft_dist) inside a guard that is made.
    #[track_caller]
    pub(crate) fn soft_dist_within(
        &mut self,
        block: BlockId,
        guard: Option<Guard>,
        expr: Expr,
        items: &[DistItem],
        priority: &[u32],
    ) -> ConstraintId {
        // Without its guards, what the items require is the constraint's expression.
        let constraint = self.dist_within(block, None, expr, items);
        let condition = self.model.constraints[constraint.0].expr;
        if guard.is_some() {
            let holds = self.inside_guard(guard, condition);
            let made = &mut self.model.constraints[constraint.0];
            made.expr = holds;
            made.dist.as_mut().expect("a distribution").guard = guard;
        }
        self.prefer(constraint, guard, condition, priority);
        constraint
    }

    /// Adds to the guard of the soft constraint `id` that the conditions of the
    /// `disable soft`s that cover it are false.
    pub(crate) fn cover(&mut self, id: ConstraintId, disables: Vec<Option<Expr>>) {
        let Some(Soft {
            kind:
                SoftKind::Prefer {
                    guard,
                    condition,
                    written,
                    ..
                },
            ..
        }) = self.model.soft(id)
        else {
            unreachable!("a soft constraint");
        };
        let (mut guard, condition, written) = (*guard, *condition, *written);
        for &disable in &disables {
            let off = match disable {
                Some(condition) => self.logical_not(condition),
                None => self.constant(Width::BOOLEAN, 0),
            };
            guard = Some(match guard {
                Some(guard) => self.nest(guard, off),
                None => Guard { live: off, on: off },
            });
        }
        assert!(guard.is_some(), "something covers it");
        let holds = self.inside_guard(guard, condition);
        let constraint = &mut self.model.constraints[id.0];
        constraint.expr = holds;
        if let Some(dist) = &mut constraint.dist {
            dist.guard = guard;
        }
        let soft = constraint.soft.as_mut().expect("a soft constraint");
        soft.kind = SoftKind::Prefer {
            guard,
            condition,
            disables: disables.into(),
            written,
        };
    }

    fn prefer(
        &mut self,
        constraint: ConstraintId,
        guard: Option<Guard>,
        condition: Expr,
        priority: &[u32],
    ) {
        let written = guard.map(|guard| (guard, self.defined(guard.on)));
        self.model.constraints[constraint.0].soft = Some(Box::new(Soft {
            priority: priority.into(),
            kind: SoftKind::Prefer {
                guard,
                condition,
                disables: [].into(),
                written,
            },
        }));
    }

    /// `disable soft` (18.5.13.2): while `block` is enabled and each of the
    /// `guards`, which count as in [`dist`](Self::dist), is 1, discards every soft constraint weaker than `priority` that reads one
    /// of the `operands`, or a part of it, after its `soft`, the items of a `dist`
    /// included.
    ///
    /// An operand without a value makes the call fail, also where a guard depends on random
    /// variables, unless a guard that depends on none is 0.
    ///
    /// Panics if the builder does not have the block or an operand.
    #[track_caller]
    pub fn disable_soft(
        &mut self,
        block: BlockId,
        guards: &[Expr],
        operands: &[Variable],
        priority: &[u32],
    ) -> ConstraintId {
        let guard = self.guard("disable_soft", guards);
        let operands = operands.iter().enumerate().map(|(position, operand)| {
            let own = self.model.variables.get(operand.index());
            assert!(
                own == Some(&operand.expr()),
                "`disable_soft`, operand {position}: a variable of another builder"
            );
            operand.expr()
        });
        let operands: Vec<Expr> = operands.collect();
        self.disable(block, guard, &operands, priority)
    }

    /// [`disable_soft`](Self::disable_soft) with the variables as expressions.
    pub(crate) fn disable(
        &mut self,
        block: BlockId,
        guard: Option<Guard>,
        operands: &[Expr],
        priority: &[u32],
    ) -> ConstraintId {
        // The condition has to be defined, as that of any constraint. It reads `live` too,
        // which settling looks at: a condition on state that is 0 inside one on random
        // variables makes `live` 0 and leaves `on` open.
        let defined = match guard {
            Some(guard) => {
                self.require("disable_soft", 0, guard.live, Width::BOOLEAN);
                let on = self.defined(guard.on);
                let live = self.defined(guard.live);
                self.and(on, live)
            }
            None => self.constant(Width::BOOLEAN, 1),
        };
        let constraint = self.constraint(block, defined);
        self.model.constraints[constraint.0].soft = Some(Box::new(Soft {
            priority: priority.into(),
            kind: SoftKind::Disable {
                guard,
                operands: operands.into(),
            },
        }));
        constraint
    }

    /// `solve before` (18.5.9): while `block` is enabled, the variables of `before`
    /// are solved before those of `after`. This changes how likely each solution is,
    /// never which values are solutions, and it cannot make a call fail, except that a
    /// call in which the orderings that count are circular has no order to solve in.
    /// An ordering counts between the variables that are random in the call.
    ///
    /// Panics if the builder does not have the block or a variable.
    #[track_caller]
    pub fn solve_before(&mut self, block: BlockId, before: &[Variable], after: &[Variable]) {
        let numbers = |list: &[Variable]| -> Box<[usize]> {
            list.iter().map(|variable| variable.index()).collect()
        };
        let own = |variable: &Variable| {
            self.model.variables.get(variable.index()) == Some(&variable.expr())
        };
        let known = before.iter().chain(after).all(own);
        assert!(known, "`solve_before`: a variable of another builder");
        let added = self.order(Ordering {
            block,
            before: numbers(before),
            after: numbers(after),
        });
        assert!(added, "`solve_before`: a block of another builder");
    }

    /// Adds `ordering` if the builder has its block and variables.
    pub(crate) fn order(&mut self, ordering: Ordering) -> bool {
        let count = self.model.variables.len();
        let mut numbers = ordering.before.iter().chain(&ordering.after);
        let known = ordering.block.0 < self.model.blocks && numbers.all(|&v| v < count);
        if known {
            self.model.orderings.push(ordering);
        }
        known
    }

    /// The variable with this [`Variable::index`], or `None` if the builder has none.
    pub fn variable_at(&self, number: u32) -> Option<Variable> {
        let number = number as usize;
        let expr = *self.model.variables.get(number)?;
        Some(Variable { number, expr })
    }

    /// The guard that nested `if`s with the conditions `guards`, the outermost
    /// first, are, or `None` without any.
    #[track_caller]
    fn guard(&mut self, operator: &str, guards: &[Expr]) -> Option<Guard> {
        for (position, &guard) in guards.iter().enumerate() {
            self.require(operator, position, guard, Width::BOOLEAN);
        }
        let (&first, inner) = guards.split_first()?;
        let outermost = Guard {
            live: first,
            on: first,
        };
        Some(
            inner
                .iter()
                .fold(outermost, |outer, &condition| self.nest(outer, condition)),
        )
    }

    /// `outer` with an `if` with `condition` inside it.
    fn nest(&mut self, outer: Guard, condition: Expr) -> Guard {
        let without = self.constant(Width::BOOLEAN, 0);
        // The condition is read where no condition around it is 0: `outer.on` alone
        // is not known to be 0 while one of them depends on random variables.
        let read = self.select(outer.live, condition, without);
        Guard {
            live: self.logical_and(outer.live, condition),
            on: self.select(outer.on, read, without),
        }
    }

    /// Whether a constraint that requires `body` inside `guard` holds.
    fn inside_guard(&mut self, guard: Option<Guard>, body: Expr) -> Expr {
        let Some(guard) = guard else {
            return body;
        };
        // An error in a condition is one of the constraint also where the body holds.
        let defined = self.defined(guard.on);
        let implied = self.implies(guard.live, body);
        self.and(defined, implied)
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

    /// 1 where `value` has a value: the comparison of `value` with itself, which an
    /// error or an undefined value in it goes through.
    fn defined(&mut self, value: Expr) -> Expr {
        self.equal(value, value)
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
        self.table_of(index, width, entries, false)
    }

    /// [`table`](Self::table), or one whose index past the end is of something that
    /// does not exist.
    #[track_caller]
    fn table_of(&mut self, index: Expr, width: Width, entries: &[u64], missing: bool) -> Expr {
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
        let node = Node::Table {
            index,
            entries,
            missing,
        };
        self.push(node, width)
    }

    /// The number of ones in `value`, modulo 2^width.
    pub fn count_ones(&mut self, value: Expr, width: Width) -> Expr {
        self.unary(UnaryOperator::CountOnes, value, width)
    }

    /// 0 if `value` is an error that the values of the call alone make, as a read of an x
    /// bit or through a null handle, and 1 otherwise. A value that random values leave
    /// undefined makes this undefined too, as for any other operator.
    pub fn has_value(&mut self, value: Expr) -> Expr {
        self.unary(UnaryOperator::HasValue, value, Width::BOOLEAN)
    }

    /// The Boolean that says whether the operands, all of one width, are pairwise
    /// different. A variable that is several operands counts once: 18.5.4 constrains a
    /// group of variables, and a join of parts can make two of them one. It is 1 where
    /// fewer than two operands are left, whatever they are (18.5.4: no effect).
    #[track_caller]
    pub fn unique(&mut self, operands: &[Expr]) -> Expr {
        if let Some(&first) = operands.first() {
            let width = self.width(first);
            self.require_all("unique", operands, width);
        }
        let mut members = sorted(operands).into_vec();
        members.dedup_by(|one, other| {
            one == other && matches!(self.model.nodes[one.index()].0, Node::Variable(_))
        });
        if members.len() < 2 {
            return self.constant(Width::BOOLEAN, 1);
        }
        self.push(Node::Unique(members.into()), Width::BOOLEAN)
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
