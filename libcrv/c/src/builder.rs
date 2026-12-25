// SPDX-License-Identifier: MIT

//! Making a model.
//!
//! Every function that takes a builder accepts null and then does nothing. After an
//! error the functions still accept calls and return numbers, and crv_builder_finish
//! reports the first error; so a caller has one check to make.

use std::mem;
use std::ops::RangeInclusive;

use crv::{Expr, ModelBuilder, Width};

use crate::{CrvBytes, array, guard};

/// Makes a model. One thread at a time may use it.
#[derive(Default)]
pub struct CrvBuilder {
    model: ModelBuilder,
    /// The first argument that could not be converted, if it came before every error
    /// that `model` has recorded.
    invalid: Option<String>,
    /// The message of a panic, after which the builder is not used.
    panic: Option<String>,
}

/// A new variable.
#[repr(C)]
#[derive(Default)]
pub struct CrvVariable {
    /// The position of its value in the values of a call, from 0.
    pub index: u32,
    /// The number of the expression that reads it.
    pub expr: u32,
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

/// Converts arguments and calls the builder, unless it is null or has panicked. The
/// result is 0 if nothing was made.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
unsafe fn build<T: Default>(
    builder: *mut CrvBuilder,
    call: impl FnOnce(&mut ModelBuilder) -> Result<T, String>,
) -> T {
    // SAFETY: the caller's guarantee.
    let Some(handle) = (unsafe { builder.as_mut() }) else {
        return T::default();
    };
    if handle.panic.is_some() {
        return T::default();
    }
    match guard(|| call(&mut handle.model)) {
        Ok(Ok(made)) => return made,
        Ok(Err(invalid)) => {
            if handle.model.error().is_none() {
                handle.invalid.get_or_insert(invalid);
            }
        }
        Err(panic) => handle.panic = Some(panic),
    }
    T::default()
}

fn width(bits: u32) -> Result<Width, String> {
    Width::new(bits).ok_or_else(|| format!("width {bits} is not from 1 to 64"))
}

fn expr(model: &ModelBuilder, number: u32) -> Result<Expr, String> {
    let expr = model.expression(number);
    expr.ok_or_else(|| format!("no expression has the number {number}"))
}

fn exprs(model: &ModelBuilder, numbers: &[u32]) -> Result<Vec<Expr>, String> {
    numbers.iter().map(|&number| expr(model, number)).collect()
}

fn unknown(operator: u32) -> String {
    format!("no operator has the number {operator}")
}

fn unsigned_ranges(ranges: &[CrvRange]) -> Vec<RangeInclusive<u64>> {
    ranges
        .iter()
        .map(|range| range.first..=range.last)
        .collect()
}

fn made_variable(variable: crv::Variable) -> CrvVariable {
    CrvVariable {
        // There are no more variables than expressions, which have 32-bit numbers.
        index: variable.index() as u32,
        expr: variable.expr().number(),
    }
}

/// A new builder with nothing in it, or null if the library failed.
#[unsafe(no_mangle)]
pub extern "C" fn crv_builder_new() -> *mut CrvBuilder {
    let builder = guard(|| Box::into_raw(Box::default()));
    builder.unwrap_or(std::ptr::null_mut())
}

/// Frees a builder. Null is allowed.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_free(builder: *mut CrvBuilder) {
    if !builder.is_null() {
        // SAFETY: the pointer is from `Box::into_raw`, and the caller frees it once.
        let owned = unsafe { Box::from_raw(builder) };
        // There is nobody to report a panic to.
        let _ = guard(|| drop(owned));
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
            Ok(made_variable(m.variable(width(width_bits)?)))
        })
    }
}

/// A new variable that takes only the values of the ranges while it is random.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `ranges`
/// points to `count` ranges.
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
            Ok(made_variable(m.variable_in(width(width_bits)?, &ranges)))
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
) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            Ok(m.constant(width(width_bits)?, value).number())
        })
    }
}

/// Requires the Boolean `condition` to hold, and returns the number of the constraint.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_constraint(builder: *mut CrvBuilder, condition: u32) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let condition = expr(m, condition)?;
            let constraint = m.constraint(condition).index();
            Ok(u32::try_from(constraint).expect("too many constraints"))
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
    value: u32,
) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let row = UNARY.iter().find(|row| row.0 as u32 == operator);
            let (_, apply) = row.ok_or_else(|| unknown(operator))?;
            let value = expr(m, value)?;
            Ok(apply(m, value).number())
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
    left: u32,
    right: u32,
) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let row = BINARY.iter().find(|row| row.0 as u32 == operator);
            let (_, apply) = row.ok_or_else(|| unknown(operator))?;
            let (left, right) = (expr(m, left)?, expr(m, right)?);
            Ok(apply(m, left, right).number())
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
    value: u32,
    width_bits: u32,
) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let row = RESIZE.iter().find(|row| row.0 as u32 == operator);
            let (_, apply) = row.ok_or_else(|| unknown(operator))?;
            let value = expr(m, value)?;
            Ok(apply(m, value, width(width_bits)?).number())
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
    condition: u32,
    then: u32,
    otherwise: u32,
) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let condition = expr(m, condition)?;
            let (then, otherwise) = (expr(m, then)?, expr(m, otherwise)?);
            Ok(m.select(condition, then, otherwise).number())
        })
    }
}

/// Whether `value` is in one of the unsigned ranges.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `ranges`
/// points to `count` ranges.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_inside(
    builder: *mut CrvBuilder,
    value: u32,
    ranges: *const CrvRange,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let ranges = unsigned_ranges(array(ranges, count));
            let value = expr(m, value)?;
            Ok(m.inside(value, &ranges).number())
        })
    }
}

/// Whether `value`, read as a signed number, is in one of the signed ranges.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `ranges`
/// points to `count` ranges.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_inside_signed(
    builder: *mut CrvBuilder,
    value: u32,
    ranges: *const CrvSignedRange,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let ranges = array(ranges, count).iter();
            let ranges: Vec<_> = ranges.map(|range| range.first..=range.last).collect();
            let value = expr(m, value)?;
            Ok(m.inside_signed(value, &ranges).number())
        })
    }
}

/// The entry of `width` bits at the unsigned `index`.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `entries`
/// points to `count` values.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_table(
    builder: *mut CrvBuilder,
    index: u32,
    width_bits: u32,
    entries: *const u64,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let entries = array(entries, count);
            let index = expr(m, index)?;
            Ok(m.table(index, width(width_bits)?, entries).number())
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
    value: u32,
    width_bits: u32,
) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe {
        build(builder, |m| {
            let value = expr(m, value)?;
            Ok(m.count_ones(value, width(width_bits)?).number())
        })
    }
}

/// Whether the operands are pairwise different.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `operands`
/// points to `count` numbers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_unique(
    builder: *mut CrvBuilder,
    operands: *const u32,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let operands = exprs(m, array(operands, count))?;
            Ok(m.unique(&operands).number())
        })
    }
}

/// The sum of the operands, each of `width` bits.
///
/// # Safety
///
/// `builder` is null or from crv_builder_new, not yet freed and not in use. `operands`
/// points to `count` numbers.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_builder_sum(
    builder: *mut CrvBuilder,
    width_bits: u32,
    operands: *const u32,
    count: usize,
) -> u32 {
    // SAFETY: the caller's guarantee about the builder and the array.
    unsafe {
        build(builder, |m| {
            let operands = exprs(m, array(operands, count))?;
            Ok(m.sum(width(width_bits)?, &operands).number())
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
    let finished = match unsafe { builder.as_mut() } {
        None => Err("there is no builder".to_owned()),
        Some(CrvBuilder {
            panic: Some(panic), ..
        }) => Err(panic.clone()),
        Some(handle) => guard(|| {
            let CrvBuilder { model, invalid, .. } = mem::take(handle);
            match invalid {
                Some(invalid) => Err(invalid),
                None => match model.finish() {
                    Ok(model) => Ok(model.to_bytes()),
                    Err(error) => Err(error.to_string()),
                },
            }
        })
        .unwrap_or_else(|panic| {
            handle.panic = Some(panic.clone());
            Err(panic)
        }),
    };
    let ok = finished.is_ok();
    let bytes = finished.unwrap_or_else(String::into_bytes);
    // SAFETY: the caller gives memory for the bytes, which may be uninitialized.
    unsafe { out.write(CrvBytes::new(bytes)) };
    ok
}
