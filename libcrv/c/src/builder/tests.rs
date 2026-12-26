// SPDX-License-Identifier: MIT

//! Each function of the C interface makes the model that the method of
//! [`ModelBuilder`] makes. A model has one byte string, so the bytes are compared.

// `inside` takes a list of ranges, and a list of one range is meant as written.
#![allow(clippy::single_range_in_vec_init)]

use super::*;
use crate::crv_bytes_free;

/// Frees the builder and returns the bytes of its model.
fn finished(builder: *mut CrvBuilder) -> Vec<u8> {
    let mut out = CrvBytes::new(Vec::new());
    // SAFETY: `out` is owned empty bytes, which may be overwritten.
    let ok = unsafe { crv_builder_finish(builder, &mut out) };
    // SAFETY: `finish` returned these bytes, which are freed below.
    let bytes = unsafe { array(out.data, out.length) }.to_vec();
    // SAFETY: freed once.
    unsafe { crv_bytes_free(out) };
    assert!(ok, "{}", String::from_utf8_lossy(&bytes));
    bytes
}

/// Makes a variable of each width on both sides, applies the two functions to them,
/// and compares the numbers that these return and the bytes of the models.
#[track_caller]
fn same(
    widths: &[u32],
    c: impl FnOnce(*mut CrvBuilder, &[CrvExpr]) -> u32,
    rust: impl FnOnce(&mut ModelBuilder, &[Expr]) -> u32,
) {
    let builder = crv_builder_new();
    let mut model = ModelBuilder::new();
    let (mut c_variables, mut variables) = (Vec::new(), Vec::new());
    for &bits in widths {
        // SAFETY: the builder is from `new` and in use only here.
        c_variables.push(unsafe { crv_builder_variable(builder, bits) }.expr);
        variables.push(model.variable(Width::new(bits).unwrap()).expr());
    }
    let number = c(builder, &c_variables);
    assert_eq!(number, rust(&mut model, &variables));
    assert!(finished(builder) == model.finish().to_bytes());
    // SAFETY: freed once.
    unsafe { crv_builder_free(builder) };
}

fn width_of(bits: u32) -> Width {
    Width::new(bits).unwrap()
}

#[test]
fn operators_with_a_number() {
    use CrvBinary::*;
    let unary: [(CrvUnary, Unary, u32); 2] = [
        (CrvUnary::Not, ModelBuilder::not, 4),
        (CrvUnary::LogicalNot, ModelBuilder::logical_not, 1),
    ];
    for (operator, method, bits) in unary {
        same(
            &[bits],
            // SAFETY: `same` passes a live builder.
            |b, x| unsafe { crv_builder_unary(b, operator as u32, x[0]) }.number,
            |m, x| method(m, x[0]).number(),
        );
    }
    let binary: [(CrvBinary, Binary, [u32; 2]); 24] = [
        (Add, ModelBuilder::add, [4, 4]),
        (Subtract, ModelBuilder::subtract, [4, 4]),
        (Multiply, ModelBuilder::multiply, [4, 4]),
        (DivideUnsigned, ModelBuilder::divide_unsigned, [4, 4]),
        (RemainderUnsigned, ModelBuilder::remainder_unsigned, [4, 4]),
        (DivideSigned, ModelBuilder::divide_signed, [4, 4]),
        (RemainderSigned, ModelBuilder::remainder_signed, [4, 4]),
        (And, ModelBuilder::and, [4, 4]),
        (Or, ModelBuilder::or, [4, 4]),
        (Xor, ModelBuilder::xor, [4, 4]),
        (ShiftLeft, ModelBuilder::shift_left, [4, 8]),
        (ShiftRight, ModelBuilder::shift_right, [4, 8]),
        (ShiftRightSigned, ModelBuilder::shift_right_signed, [4, 8]),
        (Concat, ModelBuilder::concat, [4, 8]),
        (Equal, ModelBuilder::equal, [4, 4]),
        (NotEqual, ModelBuilder::not_equal, [4, 4]),
        (Less, ModelBuilder::less, [4, 4]),
        (LessSigned, ModelBuilder::less_signed, [4, 4]),
        (LessEqual, ModelBuilder::less_equal, [4, 4]),
        (LessEqualSigned, ModelBuilder::less_equal_signed, [4, 4]),
        (LogicalAnd, ModelBuilder::logical_and, [1, 1]),
        (LogicalOr, ModelBuilder::logical_or, [1, 1]),
        (Implies, ModelBuilder::implies, [1, 1]),
        (Equivalent, ModelBuilder::equivalent, [1, 1]),
    ];
    for (operator, method, widths) in binary {
        same(
            &widths,
            // SAFETY: `same` passes a live builder.
            |b, x| unsafe { crv_builder_binary(b, operator as u32, x[0], x[1]) }.number,
            |m, x| method(m, x[0], x[1]).number(),
        );
    }
    let resize: [(CrvResize, Resize, u32); 3] = [
        (CrvResize::ZeroExtend, ModelBuilder::zero_extend, 6),
        (CrvResize::SignExtend, ModelBuilder::sign_extend, 6),
        (CrvResize::Truncate, ModelBuilder::truncate, 2),
    ];
    for (operator, method, to) in resize {
        same(
            &[4],
            // SAFETY: `same` passes a live builder.
            |b, x| unsafe { crv_builder_resize(b, operator as u32, x[0], to) }.number,
            |m, x| method(m, x[0], width_of(to)).number(),
        );
    }
}

// SAFETY of the calls below: `same` passes a live builder, and each array is given
// with its length.

#[test]
fn variables_and_constants() {
    let ranges = [
        CrvRange { first: 3, last: 9 },
        CrvRange {
            first: 12,
            last: 12,
        },
    ];
    same(
        &[4],
        |b, _| {
            // SAFETY: as above.
            let made = unsafe { crv_builder_variable_in(b, 8, ranges.as_ptr(), ranges.len()) };
            assert_eq!(made.index, 1);
            made.expr.number
        },
        |m, _| {
            m.variable_in(width_of(8), &[3..=9, 12..=12])
                .expr()
                .number()
        },
    );
    same(
        &[],
        // SAFETY: as above.
        |b, _| unsafe { crv_builder_constant(b, 8, 201) }.number,
        |m, _| m.constant(width_of(8), 201).number(),
    );
}

#[test]
fn blocks_and_constraints() {
    same(
        &[1, 1],
        // SAFETY: as above.
        |b, x| unsafe {
            assert_eq!(crv_builder_block(b), 0);
            let second = crv_builder_block(b);
            assert_eq!(crv_builder_constraint(b, second, x[0]), 0);
            crv_builder_constraint(b, 0, x[1])
        },
        |m, x| {
            let first = m.block();
            let second = m.block();
            m.constraint(second, x[0]);
            m.constraint(first, x[1]).index() as u32
        },
    );
}

#[test]
fn operations_with_their_own_function() {
    same(
        &[1, 4, 4],
        // SAFETY: as above.
        |b, x| unsafe { crv_builder_select(b, x[0], x[1], x[2]) }.number,
        |m, x| m.select(x[0], x[1], x[2]).number(),
    );
    same(
        &[4],
        |b, x| {
            let ranges = [
                CrvRange { first: 0, last: 1 },
                CrvRange {
                    first: 10,
                    last: 12,
                },
            ];
            // SAFETY: as above.
            unsafe { crv_builder_inside(b, x[0], ranges.as_ptr(), ranges.len()) }.number
        },
        |m, x| m.inside(x[0], &[0..=1, 10..=12]).number(),
    );
    same(
        &[4],
        |b, x| {
            let ranges = [CrvSignedRange {
                first: -6,
                last: -4,
            }];
            // SAFETY: as above.
            unsafe { crv_builder_inside_signed(b, x[0], ranges.as_ptr(), ranges.len()) }.number
        },
        |m, x| m.inside_signed(x[0], &[-6..=-4]).number(),
    );
    let entries = [5, 6, 7, 8];
    same(
        &[2],
        // SAFETY: as above.
        |b, x| unsafe { crv_builder_table(b, x[0], 4, entries.as_ptr(), entries.len()) }.number,
        |m, x| m.table(x[0], width_of(4), &entries).number(),
    );
    same(
        &[4],
        // SAFETY: as above.
        |b, x| unsafe { crv_builder_count_ones(b, x[0], 3) }.number,
        |m, x| m.count_ones(x[0], width_of(3)).number(),
    );
    same(
        &[4, 4, 4],
        // SAFETY: as above.
        |b, x| unsafe { crv_builder_unique(b, x.as_ptr(), x.len()) }.number,
        |m, x| m.unique(x).number(),
    );
    same(
        &[4, 4, 4],
        // SAFETY: as above.
        |b, x| unsafe { crv_builder_sum(b, 4, x.as_ptr(), x.len()) }.number,
        |m, x| m.sum(width_of(4), x).number(),
    );
}

#[test]
fn a_finished_builder_is_empty() {
    let builder = crv_builder_new();
    // SAFETY: the builder is live until the end.
    unsafe { crv_builder_variable(builder, 8) };
    let first = finished(builder);
    // SAFETY: as above.
    assert_eq!(unsafe { crv_builder_variable(builder, 8) }.index, 0);
    assert!(finished(builder) == first);
    assert!(finished(builder) == ModelBuilder::new().finish().to_bytes());
    // SAFETY: freed once.
    unsafe { crv_builder_free(builder) };
}
