// SPDX-License-Identifier: MIT

//! Making a model.

use std::ffi::{CStr, CString, c_char};
use std::mem;
use std::ops::RangeInclusive;
use std::ptr;

use crv::{BlockId, DistItem, Expr, ListOperation, ModelBuilder, Width};

use crate::{CrvBytes, Handle, array, enter, free, give};

/// Makes a model. One thread at a time may use it.
///
/// Every function that takes a builder accepts null and then does nothing. A wrong
/// argument is a mistake of the caller and breaks the builder: later calls do nothing
/// and return 0, crv_builder_finish gives the message of the first mistake, and the
/// builder can only be freed. A caller that has to locate the mistake asks
/// crv_builder_error after each call. An array may be null if its count is 0.
#[derive(Default)]
pub struct CrvBuilder {
    model: ModelBuilder,
    /// The message of a panic, after which the builder is not used.
    panic: Option<CString>,
}

impl Handle for CrvBuilder {
    fn panic(&mut self) -> &mut Option<CString> {
        &mut self.panic
    }
}

/// The number of an expression.
#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct CrvExpr {
    /// From 0 in the order the expressions were made.
    pub number: u32,
}

/// A new variable.
#[repr(C)]
#[derive(Default)]
pub struct CrvVariable {
    /// The position of its value in the values of a call, from 0.
    pub index: u32,
    /// The expression that reads it.
    pub expr: CrvExpr,
}

/// The unsigned values from `first` to `last`, none if `first` is above `last`.
#[repr(C)]
pub struct CrvRange {
    /// The smallest value.
    pub first: u64,
    /// The largest value.
    pub last: u64,
}

/// The signed values from `first` to `last`, none if `first` is above `last`.
#[repr(C)]
pub struct CrvSignedRange {
    /// The smallest value.
    pub first: i64,
    /// The largest value.
    pub last: i64,
}

/// What the items of a distribution are.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvDistKind {
    /// `value := weight` or `value :/ weight`: the value is `low`.
    Value,
    /// `[low:high] :/ weight`, compared as unsigned numbers.
    Range,
    /// `[low:high] := weight`, compared as unsigned numbers.
    RangeEach,
    /// Range, compared as signed numbers.
    SignedRange,
    /// RangeEach, compared as signed numbers.
    SignedRangeEach,
    /// `default :/ weight`; only `matches` and `weight` are read.
    Default,
}

/// One item of a distribution, as crv_builder_dist takes it.
#[repr(C)]
pub struct CrvDistItem {
    /// A crv_dist_kind.
    pub kind: u32,
    /// A Boolean: whether the expression that the weights are on matches the item,
    /// compared as `inside` compares it. For a default, whether it has a value that
    /// the item can cover, which the other items then take from it.
    pub matches: CrvExpr,
    /// The value, or the first value of the range. A range that `:=` weighs counts
    /// the values from `low` to `high`.
    pub low: CrvExpr,
    /// The last value of the range, of the width of `low`.
    pub high: CrvExpr,
    /// The weight, of any width, read as unsigned.
    pub weight: CrvExpr,
}

/// An operator with one operand.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvUnary {
    /// The bitwise complement.
    Not,
    /// The negation of a Boolean.
    LogicalNot,
}

/// An operator with two operands, as the method of the same name of the Rust
/// ModelBuilder describes it.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvBinary {
    /// left + right
    Add,
    /// left - right
    Subtract,
    /// left * right
    Multiply,
    /// The unsigned quotient.
    DivideUnsigned,
    /// The unsigned remainder.
    RemainderUnsigned,
    /// The signed quotient.
    DivideSigned,
    /// The signed remainder.
    RemainderSigned,
    /// The bitwise and.
    And,
    /// The bitwise or.
    Or,
    /// The bitwise exclusive or.
    Xor,
    /// left shifted left by right.
    ShiftLeft,
    /// left shifted right by right, filled with zeros.
    ShiftRight,
    /// left shifted right by right, filled with its sign bit.
    ShiftRightSigned,
    /// The bits of left above those of right.
    Concat,
    /// left == right
    Equal,
    /// left != right
    NotEqual,
    /// Unsigned left < right.
    Less,
    /// Signed left < right.
    LessSigned,
    /// Unsigned left <= right.
    LessEqual,
    /// Signed left <= right.
    LessEqualSigned,
    /// left && right
    LogicalAnd,
    /// left || right
    LogicalOr,
    /// left -> right
    Implies,
    /// left <-> right
    Equivalent,
}

/// An operator that changes the width.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvResize {
    /// Adds zeros above the value.
    ZeroExtend,
    /// Adds copies of the sign bit above the value.
    SignExtend,
    /// Keeps the low bits.
    Truncate,
}

type Unary = fn(&mut ModelBuilder, Expr) -> Expr;
type Binary = fn(&mut ModelBuilder, Expr, Expr) -> Expr;
type Resize = fn(&mut ModelBuilder, Expr, Width) -> Expr;

const UNARY: [(CrvUnary, Unary); 2] = [
    (CrvUnary::Not, ModelBuilder::not),
    (CrvUnary::LogicalNot, ModelBuilder::logical_not),
];

const BINARY: [(CrvBinary, Binary); 24] = [
    (CrvBinary::Add, ModelBuilder::add),
    (CrvBinary::Subtract, ModelBuilder::subtract),
    (CrvBinary::Multiply, ModelBuilder::multiply),
    (CrvBinary::DivideUnsigned, ModelBuilder::divide_unsigned),
    (
        CrvBinary::RemainderUnsigned,
        ModelBuilder::remainder_unsigned,
    ),
    (CrvBinary::DivideSigned, ModelBuilder::divide_signed),
    (CrvBinary::RemainderSigned, ModelBuilder::remainder_signed),
    (CrvBinary::And, ModelBuilder::and),
    (CrvBinary::Or, ModelBuilder::or),
    (CrvBinary::Xor, ModelBuilder::xor),
    (CrvBinary::ShiftLeft, ModelBuilder::shift_left),
    (CrvBinary::ShiftRight, ModelBuilder::shift_right),
    (
        CrvBinary::ShiftRightSigned,
        ModelBuilder::shift_right_signed,
    ),
    (CrvBinary::Concat, ModelBuilder::concat),
    (CrvBinary::Equal, ModelBuilder::equal),
    (CrvBinary::NotEqual, ModelBuilder::not_equal),
    (CrvBinary::Less, ModelBuilder::less),
    (CrvBinary::LessSigned, ModelBuilder::less_signed),
    (CrvBinary::LessEqual, ModelBuilder::less_equal),
    (CrvBinary::LessEqualSigned, ModelBuilder::less_equal_signed),
    (CrvBinary::LogicalAnd, ModelBuilder::logical_and),
    (CrvBinary::LogicalOr, ModelBuilder::logical_or),
    (CrvBinary::Implies, ModelBuilder::implies),
    (CrvBinary::Equivalent, ModelBuilder::equivalent),
];

const RESIZE: [(CrvResize, Resize); 3] = [
    (CrvResize::ZeroExtend, ModelBuilder::zero_extend),
    (CrvResize::SignExtend, ModelBuilder::sign_extend),
    (CrvResize::Truncate, ModelBuilder::truncate),
];

/// Calls the builder, unless it is null or broken. The result is 0 if nothing was
/// made.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
unsafe fn build<T: Default>(
    builder: *mut CrvBuilder,
    call: impl FnOnce(&mut ModelBuilder) -> T,
) -> T {
    // SAFETY: the caller's guarantee.
    let made = unsafe { enter(builder, |handle| call(&mut handle.model)) };
    made.unwrap_or_default()
}

// The conversions of arguments. Each panics, as `operator` given a wrong one.

fn width(operator: &str, bits: u32) -> Width {
    Width::new(bits).unwrap_or_else(|| panic!("`{operator}`: width {bits} is not from 1 to 64"))
}

fn list_operation(operator: &str, operation: u32) -> ListOperation {
    use CrvListOperation as C;
    use ListOperation as L;
    let operations = [
        (C::Sum, L::Sum),
        (C::Product, L::Product),
        (C::And, L::And),
        (C::Or, L::Or),
        (C::Xor, L::Xor),
        (C::Unique, L::Unique),
        (C::Contains, L::Contains),
        (C::Element, L::Element),
    ];
    let found = operations.into_iter().find(|&(c, _)| c as u32 == operation);
    found.unwrap_or_else(|| unknown(operator, operation)).1
}

fn expr(model: &ModelBuilder, operator: &str, position: usize, expr: CrvExpr) -> Expr {
    let number = expr.number;
    model.expression(number).unwrap_or_else(|| {
        panic!("`{operator}`, operand {position}: no expression has the number {number}")
    })
}

fn exprs(model: &ModelBuilder, operator: &str, operands: &[CrvExpr]) -> Vec<Expr> {
    let operands = operands.iter().enumerate();
    operands
        .map(|(position, &operand)| expr(model, operator, position, operand))
        .collect()
}

/// The variables with these numbers.
fn variables(model: &ModelBuilder, operator: &str, list: &[CrvVariable]) -> Vec<crv::Variable> {
    let found = list.iter().enumerate().map(|(position, variable)| {
        let number = variable.index;
        model.variable_at(number).unwrap_or_else(|| {
            panic!("`{operator}`, operand {position}: no variable has the number {number}")
        })
    });
    found.collect()
}

fn block_of(model: &ModelBuilder, operator: &str, number: u32) -> BlockId {
    let found = model.block_id(number);
    found.unwrap_or_else(|| panic!("`{operator}`: no block has the number {number}"))
}

fn made_constraint(number: usize) -> u32 {
    u32::try_from(number).expect("too many constraints")
}

/// Panics for a number that stands for no operator.
fn unknown(operator: &str, number: u32) -> ! {
    panic!("`{operator}`: no operator has the number {number}")
}

fn made(expr: Expr) -> CrvExpr {
    CrvExpr {
        number: expr.number(),
    }
}

fn made_variable(variable: crv::Variable) -> CrvVariable {
    CrvVariable {
        // There are no more variables than expressions, which have 32-bit numbers.
        index: variable.index() as u32,
        expr: made(variable.expr()),
    }
}

fn made_block(block: BlockId) -> u32 {
    u32::try_from(block.index()).expect("too many blocks")
}

fn dist_item(model: &ModelBuilder, position: usize, item: &CrvDistItem) -> DistItem {
    const VALUE: u32 = CrvDistKind::Value as u32;
    const RANGE: u32 = CrvDistKind::Range as u32;
    const RANGE_EACH: u32 = CrvDistKind::RangeEach as u32;
    const SIGNED_RANGE: u32 = CrvDistKind::SignedRange as u32;
    const SIGNED_RANGE_EACH: u32 = CrvDistKind::SignedRangeEach as u32;
    const DEFAULT: u32 = CrvDistKind::Default as u32;
    let read = |number: CrvExpr| expr(model, "dist", position, number);
    let weight = read(item.weight);
    let range = |signed, each| DistItem::Range {
        matches: read(item.matches),
        low: read(item.low),
        high: read(item.high),
        weight,
        signed,
        each,
    };
    match item.kind {
        VALUE => DistItem::Value {
            matches: read(item.matches),
            value: read(item.low),
            weight,
        },
        RANGE => range(false, false),
        RANGE_EACH => range(false, true),
        SIGNED_RANGE => range(true, false),
        SIGNED_RANGE_EACH => range(true, true),
        DEFAULT => DistItem::Default {
            within: read(item.matches),
            weight,
        },
        other => panic!("`dist`: no item has the kind {other}"),
    }
}

fn unsigned_ranges(ranges: &[CrvRange]) -> Vec<RangeInclusive<u64>> {
    ranges
        .iter()
        .map(|range| range.first..=range.last)
        .collect()
}

/// A new builder with nothing in it, or null if the library failed.
#[unsafe(no_mangle)]
pub extern "C" fn crv_builder_new() -> *mut CrvBuilder {
    give(CrvBuilder::default)
}

/// Frees a builder. Null is allowed.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_free(builder: *mut CrvBuilder) {
    // SAFETY: the caller's guarantee.
    unsafe { free(builder) }
}

/// Why the builder cannot be used, or null if it can. The text is valid until the
/// builder is freed.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_error(builder: *const CrvBuilder) -> *const c_char {
    // SAFETY: the caller's guarantee.
    match unsafe { builder.as_ref() } {
        None => c"there is no builder".as_ptr(),
        Some(builder) => builder
            .panic
            .as_ref()
            .map_or(ptr::null(), |text| text.as_ptr()),
    }
}

/// A new variable of `width_bits` bits.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_variable(
    builder: *mut CrvBuilder,
    width_bits: u32,
) -> CrvVariable {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let width = width("variable", width_bits);
            made_variable(m.variable(width))
        })
    }
}

/// A new variable that takes only the values of the ranges while it is random.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `ranges` points to `count` ranges.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_variable_in(
    builder: *mut CrvBuilder,
    width_bits: u32,
    ranges: *const CrvRange,
    count: usize,
) -> CrvVariable {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let ranges = unsigned_ranges(array(ranges, count));
            let width = width("variable_in", width_bits);
            made_variable(m.variable_in(width, &ranges))
        })
    }
}

/// The constant `value` of `width_bits` bits.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_constant(
    builder: *mut CrvBuilder,
    width_bits: u32,
    value: u64,
) -> CrvExpr {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let width = width("constant", width_bits);
            made(m.constant(width, value))
        })
    }
}

/// A new block without constraints, numbered from 0. A call enables or disables the
/// constraints of a block together.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_block(builder: *mut CrvBuilder) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe { build(builder, |m| made_block(m.block())) }
}

/// Requires the Boolean `condition` to hold while the block is enabled, and returns the
/// number of the constraint.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_constraint(
    builder: *mut CrvBuilder,
    block: u32,
    condition: CrvExpr,
) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let condition = expr(m, "constraint", 0, condition);
            let block = block_of(m, "constraint", block);
            made_constraint(m.constraint(block, condition).index())
        })
    }
}

/// Requires, while `block` is enabled and each of the `guards` is 1, that `value`
/// matches one of the items with a weight that is not 0, and weighs its values as
/// `value dist { items }` does. Returns the number of the constraint. The guards are
/// the conditions of the `if`s around the constraint, the outermost first, and count
/// as nested `if`s do: each is read only where those before it are 1. The guards,
/// weights and bounds may depend on random variables. Distributions whose variables
/// constraints connect have their items chosen by the product of their weights, and
/// the result is then approximate.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guards`
/// points to `guard_count` expressions and `items` to `count` items.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_dist(
    builder: *mut CrvBuilder,
    block: u32,
    guards: *const CrvExpr,
    guard_count: usize,
    value: CrvExpr,
    items: *const CrvDistItem,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder and the arrays.
    unsafe {
        build(builder, |m| {
            let items = array(items, count).iter().enumerate();
            let items: Vec<DistItem> = items
                .map(|(position, item)| dist_item(m, position, item))
                .collect();
            let guards = exprs(m, "dist", array(guards, guard_count));
            let value = expr(m, "dist", 0, value);
            let block = block_of(m, "dist", block);
            made_constraint(m.dist(block, &guards, value, &items).index())
        })
    }
}

/// Requires, while `block` is enabled and each of the `guards`, as for
/// crv_builder_dist, is 1, that `condition` holds unless that contradicts stronger constraints (18.5.13), and
/// returns the number of the constraint. Of two soft constraints the one with the
/// greater priority is the stronger: that of the part, then `priority`, compared
/// element by element. Two soft constraints of a call must not have the same.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guards`
/// points to `guard_count` expressions and `priority` to `count` numbers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_soft(
    builder: *mut CrvBuilder,
    block: u32,
    guards: *const CrvExpr,
    guard_count: usize,
    condition: CrvExpr,
    priority: *const u32,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder, the guards and the array.
    unsafe {
        build(builder, |m| {
            let guards = exprs(m, "soft", array(guards, guard_count));
            let condition = expr(m, "soft", 0, condition);
            let block = block_of(m, "soft", block);
            made_constraint(
                m.soft(block, &guards, condition, array(priority, count))
                    .index(),
            )
        })
    }
}

/// As crv_builder_dist for a soft constraint: it is discarded for the values that it
/// allows, never for its weights.
///
/// # Safety
///
/// As for crv_builder_dist, and `priority` points to `priority_count` numbers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_soft_dist(
    builder: *mut CrvBuilder,
    block: u32,
    guards: *const CrvExpr,
    guard_count: usize,
    value: CrvExpr,
    items: *const CrvDistItem,
    count: usize,
    priority: *const u32,
    priority_count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder, the guards and the arrays.
    unsafe {
        build(builder, |m| {
            let items = array(items, count).iter().enumerate();
            let items: Vec<DistItem> = items
                .map(|(position, item)| dist_item(m, position, item))
                .collect();
            let guards = exprs(m, "soft_dist", array(guards, guard_count));
            let value = expr(m, "soft_dist", 0, value);
            let block = block_of(m, "soft_dist", block);
            let priority = array(priority, priority_count);
            made_constraint(m.soft_dist(block, &guards, value, &items, priority).index())
        })
    }
}

/// `disable soft` (18.5.13.2): while `block` is enabled and each of the `guards`, as
/// for crv_builder_dist, is 1, discards every soft constraint weaker than the priority that reads one of the
/// variables, or a part of it, after its `soft`. Returns the number of the
/// constraint. A variable without a value makes the call fail, unless a guard
/// that depends on no random variable is 0.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guards`
/// points to `guard_count` expressions, `operands` to `count` variables and
/// `priority` to `priority_count` numbers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_disable_soft(
    builder: *mut CrvBuilder,
    block: u32,
    guards: *const CrvExpr,
    guard_count: usize,
    operands: *const CrvVariable,
    count: usize,
    priority: *const u32,
    priority_count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder, the guards and the arrays.
    unsafe {
        build(builder, |m| {
            let guards = exprs(m, "disable_soft", array(guards, guard_count));
            let operands = variables(m, "disable_soft", array(operands, count));
            let block = block_of(m, "disable_soft", block);
            let priority = array(priority, priority_count);
            made_constraint(m.disable_soft(block, &guards, &operands, priority).index())
        })
    }
}

/// `solve before` (18.5.9): while the block is enabled, the variables of `before` are
/// solved before those of `after`. This changes how likely each solution is, never
/// which values are solutions. An ordering counts between the variables that are
/// random in the call, and a call in which those that count are circular fails with
/// CRV_STATUS_CIRCULAR_ORDER.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `before`
/// and `after` point to as many variables as their counts say.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_solve_before(
    builder: *mut CrvBuilder,
    block: u32,
    before: *const CrvVariable,
    before_count: usize,
    after: *const CrvVariable,
    after_count: usize,
) {
    // SAFETY: the caller's guarantee about the builder and the arrays.
    unsafe {
        build(builder, |m| {
            let before = variables(m, "solve_before", array(before, before_count));
            let after = variables(m, "solve_before", array(after, after_count));
            let block = block_of(m, "solve_before", block);
            m.solve_before(block, &before, &after);
        })
    }
}

/// Applies a crv_unary.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_unary(
    builder: *mut CrvBuilder,
    operator: u32,
    value: CrvExpr,
) -> CrvExpr {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let Some((_, apply)) = UNARY.iter().find(|row| row.0 as u32 == operator) else {
                unknown("unary", operator);
            };
            let value = expr(m, "unary", 0, value);
            made(apply(m, value))
        })
    }
}

/// Applies a crv_binary.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_binary(
    builder: *mut CrvBuilder,
    operator: u32,
    left: CrvExpr,
    right: CrvExpr,
) -> CrvExpr {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let Some((_, apply)) = BINARY.iter().find(|row| row.0 as u32 == operator) else {
                unknown("binary", operator);
            };
            let left = expr(m, "binary", 0, left);
            let right = expr(m, "binary", 1, right);
            made(apply(m, left, right))
        })
    }
}

/// Applies a crv_resize, which gives `value` the width `width_bits`.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_resize(
    builder: *mut CrvBuilder,
    operator: u32,
    value: CrvExpr,
    width_bits: u32,
) -> CrvExpr {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let Some((_, apply)) = RESIZE.iter().find(|row| row.0 as u32 == operator) else {
                unknown("resize", operator);
            };
            let value = expr(m, "resize", 0, value);
            let width = width("resize", width_bits);
            made(apply(m, value, width))
        })
    }
}

/// `then` if the Boolean `condition` is 1 and `otherwise` if it is 0.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_select(
    builder: *mut CrvBuilder,
    condition: CrvExpr,
    then: CrvExpr,
    otherwise: CrvExpr,
) -> CrvExpr {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let condition = expr(m, "select", 0, condition);
            let then = expr(m, "select", 1, then);
            let otherwise = expr(m, "select", 2, otherwise);
            made(m.select(condition, then, otherwise))
        })
    }
}

/// Whether `value` is from `low` to `high`, compared as signed numbers if
/// `is_signed`: a member of a set that is a range. Strict, so that an undefined
/// operand or an error in one is one of the result.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_in_range(
    builder: *mut CrvBuilder,
    value: CrvExpr,
    low: CrvExpr,
    high: CrvExpr,
    is_signed: bool,
) -> CrvExpr {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let value = expr(m, "in_range", 0, value);
            let low = expr(m, "in_range", 1, low);
            let high = expr(m, "in_range", 2, high);
            made(m.in_range(value, low, high, is_signed))
        })
    }
}

/// Whether any of the Booleans `members` holds, one for each member of a set: their
/// bit-wise or, which is strict, so that an error in one member is one of the set also
/// where another matches. There has to be a member.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `members`
/// points to `count` expressions.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_any_of(
    builder: *mut CrvBuilder,
    members: *const CrvExpr,
    count: usize,
) -> CrvExpr {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let members = exprs(m, "any_of", array(members, count));
            let any = m.any_of(members);
            made(any.expect("`any_of`: there is no member"))
        })
    }
}

/// Whether `value` is in one of the unsigned ranges.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `ranges` points to `count` ranges.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_inside(
    builder: *mut CrvBuilder,
    value: CrvExpr,
    ranges: *const CrvRange,
    count: usize,
) -> CrvExpr {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let ranges = unsigned_ranges(array(ranges, count));
            let value = expr(m, "inside", 0, value);
            made(m.inside(value, &ranges))
        })
    }
}

/// Whether `value`, read as a signed number, is in one of the signed ranges.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `ranges` points to `count` ranges.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_inside_signed(
    builder: *mut CrvBuilder,
    value: CrvExpr,
    ranges: *const CrvSignedRange,
    count: usize,
) -> CrvExpr {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let ranges = array(ranges, count).iter();
            let ranges: Vec<_> = ranges.map(|range| range.first..=range.last).collect();
            let value = expr(m, "inside_signed", 0, value);
            made(m.inside_signed(value, &ranges))
        })
    }
}

/// `value` where each of the `count` Booleans `conditions` is 1, and else undefined: the
/// value at an index that may name none. The conditions are combined with the strict
/// bit-wise and, so that an error in one is one of the result whatever the others are; a
/// condition that depends on random values excludes those that make it 0.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `conditions` points to `count` expressions.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_defined_where(
    builder: *mut CrvBuilder,
    conditions: *const CrvExpr,
    count: usize,
    value: CrvExpr,
) -> CrvExpr {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let conditions = exprs(m, "defined_where", array(conditions, count));
            let value = expr(m, "defined_where", count, value);
            made(m.defined_where(&conditions, value))
        })
    }
}

/// The entry of `width_bits` bits at the unsigned `index`.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `entries` points to `count` values.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_table(
    builder: *mut CrvBuilder,
    index: CrvExpr,
    width_bits: u32,
    entries: *const u64,
    count: usize,
) -> CrvExpr {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let entries = array(entries, count);
            let index = expr(m, "table", 0, index);
            let width = width("table", width_bits);
            made(m.table(index, width, entries))
        })
    }
}

/// The number of ones in `value`, as `width_bits` bits.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_count_ones(
    builder: *mut CrvBuilder,
    value: CrvExpr,
    width_bits: u32,
) -> CrvExpr {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let value = expr(m, "count_ones", 0, value);
            let width = width("count_ones", width_bits);
            made(m.count_ones(value, width))
        })
    }
}

/// Whether the operands are pairwise different.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `operands` points to `count` expressions.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_unique(
    builder: *mut CrvBuilder,
    operands: *const CrvExpr,
    count: usize,
) -> CrvExpr {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let operands = exprs(m, "unique", array(operands, count));
            made(m.unique(&operands))
        })
    }
}

/// The sum of the operands, each of `width_bits` bits.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `operands` points to `count` expressions.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_sum(
    builder: *mut CrvBuilder,
    width_bits: u32,
    operands: *const CrvExpr,
    count: usize,
) -> CrvExpr {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let operands = exprs(m, "sum", array(operands, count));
            let width = width("sum", width_bits);
            made(m.sum(width, &operands))
        })
    }
}

/// How a list combines its members (crv_builder_list).
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvListOperation {
    /// The sum of the members.
    Sum,
    /// Their product.
    Product,
    /// Their bitwise and.
    And,
    /// Their bitwise or.
    Or,
    /// Their bitwise exclusive or.
    Xor,
    /// Whether the operands and members are pairwise different.
    Unique,
    /// Whether a member equals the operand.
    Contains,
    /// The member at the position that the operand gives, from 0, each with one output.
    /// One whose value is an error cannot be selected.
    Element,
}

/// A list of a model.
#[repr(C)]
#[derive(Default)]
pub struct CrvList {
    /// The number of the list, from 0 in the order the lists were made, by which
    /// crv_part::member_list refers to it.
    pub index: u32,
    /// What its members give, as an operand.
    pub expr: CrvExpr,
}

/// A list: a crv_list_operation on the members that the parts of a call give it, the
/// outputs of those with crv_part::member, with a result of `width_bits` bits. The
/// result is an error unless the Boolean `present` is 1: it says that what the members
/// stand for is there. `crv::ModelBuilder::list` says what each operation takes and
/// gives.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `operands` points to `count` expressions.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_list(
    builder: *mut CrvBuilder,
    operation: u32,
    width_bits: u32,
    present: CrvExpr,
    operands: *const CrvExpr,
    count: usize,
) -> CrvList {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let operation = list_operation("list", operation);
            let present = expr(m, "list", 0, present);
            let operands = exprs(m, "list", array(operands, count));
            let width = width("list", width_bits);
            let list = m.list(operation, width, present, &operands);
            CrvList {
                // There are no more lists than expressions.
                index: list.index() as u32,
                expr: made(list.expr()),
            }
        })
    }
}

/// crv_builder_list on the members of list `other`, a crv_list::index: each part that is
/// a member of that list is one of this list too, so that several constraints over one
/// array take its members once.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
/// `operands` points to `count` expressions.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_list_over(
    builder: *mut CrvBuilder,
    other: u32,
    operation: u32,
    width_bits: u32,
    present: CrvExpr,
    operands: *const CrvExpr,
    count: usize,
) -> CrvList {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let other = m.list_at(other);
            let other = other.unwrap_or_else(|| panic!("`list_over`: no list has that index"));
            let operation = list_operation("list_over", operation);
            let present = expr(m, "list_over", 0, present);
            let operands = exprs(m, "list_over", array(operands, count));
            let width = width("list_over", width_bits);
            let list = m.list_over(other, operation, width, present, &operands);
            CrvList {
                // There are no more lists than expressions.
                index: list.index() as u32,
                expr: made(list.expr()),
            }
        })
    }
}

/// Makes `value` an output of the model, what a part with it gives to a list, after
/// the outputs made before. Returns its number, from 0.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_output(builder: *mut CrvBuilder, value: CrvExpr) -> u32 {
    // SAFETY: the caller's guarantee about the builder.
    unsafe {
        build(builder, |m| {
            let value = expr(m, "output", 0, value);
            m.output(value) as u32
        })
    }
}

/// Finishes the model and leaves the builder empty. Returns true and the bytes of the
/// model in `out`, or false and why the builder cannot be used. The caller frees `out`
/// with crv_bytes_free in both cases.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `out`
/// points to memory for a crv_bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_finish(builder: *mut CrvBuilder, out: *mut CrvBytes) -> bool {
    // SAFETY: the caller's guarantee.
    let finished = unsafe {
        enter(builder, |handle| {
            mem::take(handle).model.finish().to_bytes()
        })
    };
    let ok = finished.is_some();
    let bytes = finished.unwrap_or_else(|| {
        // SAFETY: the caller's guarantee. A null or broken builder has an error.
        let error = unsafe { CStr::from_ptr(crv_builder_error(builder)) };
        error.to_bytes().to_vec()
    });
    // SAFETY: the caller gives memory for the bytes, which may be uninitialized.
    unsafe { out.write(CrvBytes::new(bytes)) };
    ok
}

#[cfg(test)]
mod tests;
