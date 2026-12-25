// SPDX-License-Identifier: MIT

//! Making a model.
//!
//! Every function that takes a builder accepts null and then does nothing. After an
//! error the functions still accept calls and return numbers, and crv_builder_finish
//! reports the first error; so a caller has one check to make. A caller that has to
//! locate an error asks crv_builder_error after each call.

use std::ffi::{CStr, CString, c_char};
use std::mem;
use std::ops::RangeInclusive;
use std::ptr;

use crv::{BlockId, DistItem, DistRange, Expr, ModelBuilder, OperandError, Per, Width};

use crate::{CrvBytes, Handle, array, c_string, enter, free, give, guard};

/// Makes a model. One thread at a time may use it.
#[derive(Default)]
pub struct CrvBuilder {
    model: ModelBuilder,
    /// The text of the first error, made when it is first asked for. It does not
    /// change until the builder is emptied.
    error: Option<CString>,
    /// The message of a panic, after which the builder is not used.
    panic: Option<CString>,
}

impl Handle for CrvBuilder {
    fn panic(&mut self) -> &mut Option<CString> {
        &mut self.panic
    }
}

impl CrvBuilder {
    /// The first error: a wrong argument, or else the panic that broke the builder.
    fn first_error(&mut self) -> Option<&CStr> {
        if self.error.is_none() {
            let wrong = self.model.error();
            let wrong = wrong.map(|error| c_string(error.to_string()));
            self.error = wrong.or_else(|| self.panic.clone());
        }
        self.error.as_deref()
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

/// What the weight of a CrvDistItem is given to.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvDistKind {
    /// `:=`: the range weighs the weight times its number of values.
    PerValue,
    /// `:/`: the range weighs the weight.
    PerRange,
    /// `default :/`: every value that no other item lists weighs the weight together.
    /// The bounds of the item are ignored.
    Default,
}

/// One item of a distribution.
#[repr(C)]
pub struct CrvDistItem {
    /// A CrvDistKind.
    pub kind: u32,
    /// The least value of the range, of the width of the expression.
    pub low: CrvExpr,
    /// The greatest value of the range.
    pub high: CrvExpr,
    /// The weight, read as unsigned.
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

// The conversions of arguments. A wrong one records an error of the model and gives
// something valid instead, so the call goes on.

fn width(model: &mut ModelBuilder, operator: &'static str, bits: u32) -> Width {
    Width::new(bits).unwrap_or_else(|| {
        model.fail(operator, 0, OperandError::NotAWidth(bits));
        Width::BOOLEAN
    })
}

fn expr(model: &mut ModelBuilder, operator: &'static str, position: usize, expr: CrvExpr) -> Expr {
    model.expression(expr.number).unwrap_or_else(|| {
        let problem = OperandError::NoExpression(expr.number);
        model.fail(operator, position, problem)
    })
}

fn exprs(model: &mut ModelBuilder, operator: &'static str, operands: &[CrvExpr]) -> Vec<Expr> {
    let operands = operands.iter().enumerate();
    operands
        .map(|(position, &operand)| expr(model, operator, position, operand))
        .collect()
}

/// Makes the distribution of crv_builder_dist.
fn distribution(
    model: &mut ModelBuilder,
    soft: bool,
    signed: bool,
    block: u32,
    guard: Option<&CrvExpr>,
    value: CrvExpr,
    items: &[CrvDistItem],
) -> u32 {
    let name = match (soft, signed) {
        (false, false) => "dist",
        (false, true) => "dist_signed",
        (true, false) => "soft_dist",
        (true, true) => "soft_dist_signed",
    };
    let guard = guard.map(|&guard| expr(model, name, 0, guard));
    let value = expr(model, name, 0, value);
    let mut converted = Vec::with_capacity(items.len());
    for (position, item) in items.iter().enumerate() {
        const PER_VALUE: u32 = CrvDistKind::PerValue as u32;
        const PER_RANGE: u32 = CrvDistKind::PerRange as u32;
        const DEFAULT: u32 = CrvDistKind::Default as u32;
        let (per, bounds) = match item.kind {
            PER_VALUE => (Per::Value, true),
            PER_RANGE => (Per::Range, true),
            DEFAULT => (Per::Range, false),
            kind => {
                model.fail(name, position, OperandError::NoOperator(kind));
                return 0;
            }
        };
        let range = if bounds {
            DistRange::Values {
                low: expr(model, name, position, item.low),
                high: expr(model, name, position, item.high),
            }
        } else {
            DistRange::Default
        };
        converted.push(DistItem {
            range,
            weight: expr(model, name, position, item.weight),
            per,
        });
    }
    let Some(block) = model.block_id(block) else {
        model.fail(name, 0, OperandError::NoBlock(block));
        return 0;
    };
    let make = match (soft, signed) {
        (false, false) => ModelBuilder::dist,
        (false, true) => ModelBuilder::dist_signed,
        (true, false) => ModelBuilder::soft_dist,
        (true, true) => ModelBuilder::soft_dist_signed,
    };
    let constraint = make(model, block, guard, value, &converted);
    u32::try_from(constraint.index()).expect("too many constraints")
}

/// The variables with the indices of these, or `None` with the error recorded.
fn variables(
    model: &mut ModelBuilder,
    operator: &'static str,
    list: &[CrvVariable],
) -> Option<Vec<crv::Variable>> {
    let variables = list.iter().enumerate();
    variables
        .map(|(position, variable)| {
            let found = model.variable_at(variable.index);
            if found.is_none() {
                let problem = OperandError::NoVariable(variable.index);
                model.fail(operator, position, problem);
            }
            found
        })
        .collect()
}

/// The result of a call for an operator that does not exist.
fn unknown(model: &mut ModelBuilder, operator: &'static str, number: u32) -> CrvExpr {
    made(model.fail(operator, 0, OperandError::NoOperator(number)))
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

fn unsigned_ranges(ranges: &[CrvRange]) -> Vec<RangeInclusive<u64>> {
    ranges
        .iter()
        .map(|range| range.first..=range.last)
        .collect()
}

/// A new builder with nothing in it, or null if the library failed.
#[unsafe(no_mangle)]
pub extern "C" fn crv_builder_new() -> *mut CrvBuilder {
    give(|| Some(CrvBuilder::default()))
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

/// The first error since the builder was new or last finished, or null if there is
/// none. The text is valid until the builder is finished or freed.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_error(builder: *mut CrvBuilder) -> *const c_char {
    // SAFETY: the caller's guarantee.
    let Some(handle) = (unsafe { builder.as_mut() }) else {
        return c"there is no builder".as_ptr();
    };
    // Not through `enter`, as a broken builder has an error to give.
    let error = guard(|| handle.first_error().map(CStr::as_ptr));
    match error {
        Ok(error) => error.unwrap_or(ptr::null()),
        Err(_) => c"the error cannot be described".as_ptr(),
    }
}

/// A new variable of `width` bits.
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
            let width = width(m, "variable", width_bits);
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
            let width = width(m, "variable_in", width_bits);
            made_variable(m.variable_in(width, &ranges))
        })
    }
}

/// The constant `value` of `width` bits.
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
            let width = width(m, "constant", width_bits);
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
            let Some(block) = m.block_id(block) else {
                m.fail("constraint", 0, OperandError::NoBlock(block));
                return 0;
            };
            let constraint = m.constraint(block, condition).index();
            u32::try_from(constraint).expect("too many constraints")
        })
    }
}

/// Applies a CrvUnary.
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
                return unknown(m, "unary", operator);
            };
            let value = expr(m, "unary", 0, value);
            made(apply(m, value))
        })
    }
}

/// Applies a CrvBinary.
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
                return unknown(m, "binary", operator);
            };
            let left = expr(m, "binary", 0, left);
            let right = expr(m, "binary", 1, right);
            made(apply(m, left, right))
        })
    }
}

/// Applies a CrvResize, which gives `value` the width `width`.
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
                return unknown(m, "resize", operator);
            };
            let value = expr(m, "resize", 0, value);
            let width = width(m, "resize", width_bits);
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

/// The entry of `width` bits at the unsigned `index`.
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
            let width = width(m, "table", width_bits);
            made(m.table(index, width, entries))
        })
    }
}

/// The number of ones in `value`, as `width` bits.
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
            let width = width(m, "count_ones", width_bits);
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

/// The sum of the operands, each of `width` bits.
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
            let width = width(m, "sum", width_bits);
            made(m.sum(width, &operands))
        })
    }
}

/// While the block is enabled, the variables of `before` are solved before those of
/// `after` (`solve ... before`). This changes how likely each solution is, never which
/// values are solutions.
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
            let Some(block) = m.block_id(block) else {
                m.fail("solve_before", 0, OperandError::NoBlock(block));
                return;
            };
            if let (Some(before), Some(after)) = (before, after) {
                m.solve_before(block, &before, &after);
            }
        })
    }
}

/// `expr dist { items }`: while the block is enabled and `*guard`, if `guard` is not
/// null, is 1, `expr` has a value of an item with a weight above 0, and the weights
/// say how likely each value is. Returns the number of the constraint.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guard` is
/// null or points to an expression, and `items` points to `count` items.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_dist(
    builder: *mut CrvBuilder,
    block: u32,
    guard: *const CrvExpr,
    expr: CrvExpr,
    items: *const CrvDistItem,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder, the guard and the array.
    unsafe {
        build(builder, |m| {
            distribution(
                m,
                false,
                false,
                block,
                guard.as_ref(),
                expr,
                array(items, count),
            )
        })
    }
}

/// crv_builder_dist with the expression and the bounds read as two's complement
/// numbers.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guard` is
/// null or points to an expression, and `items` points to `count` items.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_dist_signed(
    builder: *mut CrvBuilder,
    block: u32,
    guard: *const CrvExpr,
    expr: CrvExpr,
    items: *const CrvDistItem,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder, the guard and the array.
    unsafe {
        build(builder, |m| {
            distribution(
                m,
                false,
                true,
                block,
                guard.as_ref(),
                expr,
                array(items, count),
            )
        })
    }
}

/// `soft guard -> condition`, or `soft condition` if `guard` is null: it holds unless it
/// contradicts the hard constraints or soft ones of higher priority, which are those
/// made later. Returns the number of the constraint.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guard` is
/// null or points to an expression.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_soft(
    builder: *mut CrvBuilder,
    block: u32,
    guard: *const CrvExpr,
    condition: CrvExpr,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder, the guard and the arrays.
    unsafe {
        build(builder, |m| {
            let guard = guard.as_ref().map(|&guard| self::expr(m, "soft", 0, guard));
            let condition = self::expr(m, "soft", 0, condition);
            let Some(block) = m.block_id(block) else {
                m.fail("soft", 0, OperandError::NoBlock(block));
                return 0;
            };
            let constraint = m.soft(block, guard, condition).index();
            u32::try_from(constraint).expect("too many constraints")
        })
    }
}

/// crv_builder_dist whose values are a soft constraint; the weights apply if it is kept.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guard` is
/// null or points to an expression, and `items` points to `count` items.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_soft_dist(
    builder: *mut CrvBuilder,
    block: u32,
    guard: *const CrvExpr,
    expr: CrvExpr,
    items: *const CrvDistItem,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder, the guard and the arrays.
    unsafe {
        build(builder, |m| {
            distribution(
                m,
                true,
                false,
                block,
                guard.as_ref(),
                expr,
                array(items, count),
            )
        })
    }
}

/// crv_builder_soft_dist with the expression and the bounds read as two's complement
/// numbers.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guard` is
/// null or points to an expression, and `items` points to `count` items.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_soft_dist_signed(
    builder: *mut CrvBuilder,
    block: u32,
    guard: *const CrvExpr,
    expr: CrvExpr,
    items: *const CrvDistItem,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder, the guard and the arrays.
    unsafe {
        build(builder, |m| {
            distribution(
                m,
                true,
                true,
                block,
                guard.as_ref(),
                expr,
                array(items, count),
            )
        })
    }
}

/// `disable soft` of each variable: while the block is enabled and `*guard`, if `guard` is
/// not null, is 1, the soft constraints made before that mention one of them are
/// discarded.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `guard` is
/// null or points to an expression, and `variables` points to `count` variables.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_disable_soft(
    builder: *mut CrvBuilder,
    block: u32,
    guard: *const CrvExpr,
    variables: *const CrvVariable,
    count: usize,
) {
    // SAFETY: the caller's guarantee about the builder, the guard and the arrays.
    unsafe {
        build(builder, |m| {
            let guard = guard
                .as_ref()
                .map(|&guard| expr(m, "disable_soft", 0, guard));
            let listed = self::variables(m, "disable_soft", array(variables, count));
            let Some(block) = m.block_id(block) else {
                m.fail("disable_soft", 0, OperandError::NoBlock(block));
                return;
            };
            if let Some(listed) = listed {
                m.disable_soft(block, guard, &listed);
            }
        })
    }
}

/// Finishes the model and leaves the builder empty. Returns true and the bytes of the
/// model in `out`, or false and the message of the first error. The caller frees
/// `out` with crv_bytes_free in both cases. A builder that the library failed in keeps
/// failing and can only be freed.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `out`
/// points to memory for a CrvBytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_finish(builder: *mut CrvBuilder, out: *mut CrvBytes) -> bool {
    // SAFETY: the caller's guarantee.
    let finished = unsafe {
        enter(builder, |handle| {
            let model = mem::take(handle).model.finish();
            model
                .map(|model| model.to_bytes())
                .map_err(|error| error.to_string())
        })
    };
    let finished = finished.unwrap_or_else(|| {
        // SAFETY: the caller's guarantee. A null or broken builder has an error.
        let error = unsafe { CStr::from_ptr(crv_builder_error(builder)) };
        Err(error.to_string_lossy().into_owned())
    });
    let ok = finished.is_ok();
    let bytes = finished.unwrap_or_else(String::into_bytes);
    // SAFETY: the caller gives memory for the bytes, which may be uninitialized.
    unsafe { out.write(CrvBytes::new(bytes)) };
    ok
}
