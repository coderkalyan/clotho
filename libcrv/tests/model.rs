// SPDX-License-Identifier: MIT

//! Behavior of the public model: the expression graph, its builder and its evaluator.
//! Operator definitions here use 128-bit integers and are reduced modulo 2^width at the
//! end, so they share no technique with the evaluator.

// `inside` takes a list of ranges, and a list of one range is meant as written.
#![allow(clippy::single_range_in_vec_init)]

use std::collections::{BTreeSet, HashMap};
use std::ops::RangeInclusive;
use std::panic::{AssertUnwindSafe, catch_unwind};

use crv::{DistItem, DistRange, Expr, Model, ModelBuilder, Per, Width};

type Binary = fn(&mut ModelBuilder, Expr, Expr) -> Expr;
type Resize = fn(&mut ModelBuilder, Expr, Width) -> Expr;
type General = fn(&mut ModelBuilder, &[Expr], Width) -> Expr;
/// Operand widths and result width for two width parameters, or `None` if not allowed.
type Shape = fn(u32, u32) -> Option<(Vec<u32>, u32)>;
type Definition = fn(&Args) -> Option<u128>;
type Foreign = fn(&mut ModelBuilder, Expr, Expr);
type Build = Box<dyn Fn(&mut ModelBuilder) -> Expr>;
type Case = (&'static str, &'static [u32], General);

#[derive(Clone, Copy)]
enum Call {
    Two(Binary),
    To(Resize),
    Any(General),
}
use Call::{Any, To, Two};

/// The operands of one evaluation: the first two, unsigned and two's complement, all of
/// them, and their widths.
struct Args<'a> {
    a: u128,
    b: u128,
    sa: i128,
    sb: i128,
    all: &'a [u64],
    bits: &'a [u32],
}

const SAME: Shape = |w, _| Some((vec![w, w], w));
const COMPARE: Shape = |w, _| Some((vec![w, w], 1));
const UNARY: Shape = |w, _| Some((vec![w], w));
const BOOLS: Shape = |_, _| Some((vec![1, 1], 1));
const BOOL: Shape = |_, _| Some((vec![1], 1));
const SHIFT: Shape = |w, k| Some((vec![w, k], w));
const EXTEND: Shape = |w, k| (w + k - 1 <= 64).then(|| (vec![w], w + k - 1));
const TRUNCATE: Shape = |w, k| (k <= w).then(|| (vec![w], k));
const CONCAT: Shape = |w, k| (w + k <= 64).then(|| (vec![w, k], w + k));
const RESULT: Shape = |w, k| Some((vec![w], k));
const SELECT: Shape = |w, _| Some((vec![1, w, w], w));
const ONE: Shape = |w, _| Some((vec![w], 1));
const THREE: Shape = |w, _| Some((vec![w, w, w], 1));
const SUM: Shape = |w, _| Some((vec![w, w, w], w));
const TABLE: Shape = |w, k| (w >= 2).then(|| (vec![k], w));
const NONE: Shape = |w, _| Some((vec![], w));
const NO_OPERANDS: Shape = |_, _| Some((vec![], 1));

fn truth(value: bool) -> Option<u128> {
    Some(u128::from(value))
}

/// Every operator, with its definition and the widths it is defined for.
// One line per operator reads better as a table.
#[rustfmt::skip]
const OPERATORS: &[(&str, Call, Shape, Definition)] = &[
    ("add", Two(ModelBuilder::add), SAME, |x| Some(x.a + x.b)),
    ("subtract", Two(ModelBuilder::subtract), SAME, |x| Some(x.a.wrapping_sub(x.b))),
    ("multiply", Two(ModelBuilder::multiply), SAME, |x| Some(x.a.wrapping_mul(x.b))),
    ("divide_unsigned", Two(ModelBuilder::divide_unsigned), SAME, |x| x.a.checked_div(x.b)),
    ("remainder_unsigned", Two(ModelBuilder::remainder_unsigned), SAME, |x| x.a.checked_rem(x.b)),
    ("divide_signed", Two(ModelBuilder::divide_signed), SAME,
        |x| x.sa.checked_div(x.sb).map(|q| q as u128)),
    ("remainder_signed", Two(ModelBuilder::remainder_signed), SAME,
        |x| x.sa.checked_rem(x.sb).map(|r| r as u128)),
    ("and", Two(ModelBuilder::and), SAME, |x| Some(x.a & x.b)),
    ("or", Two(ModelBuilder::or), SAME, |x| Some(x.a | x.b)),
    ("xor", Two(ModelBuilder::xor), SAME, |x| Some(x.a ^ x.b)),
    ("not", Any(|m, x, _| m.not(x[0])), UNARY, |x| Some(!x.a)),
    // A shift by 64 places already clears every result bit.
    ("shift_left", Two(ModelBuilder::shift_left), SHIFT, |x| Some(x.a << x.b.min(64))),
    ("shift_right", Two(ModelBuilder::shift_right), SHIFT, |x| Some(x.a >> x.b.min(127))),
    ("shift_right_signed", Two(ModelBuilder::shift_right_signed), SHIFT,
        |x| Some((x.sa >> x.b.min(127)) as u128)),
    ("zero_extend", To(ModelBuilder::zero_extend), EXTEND, |x| Some(x.a)),
    ("sign_extend", To(ModelBuilder::sign_extend), EXTEND, |x| Some(x.sa as u128)),
    ("truncate", To(ModelBuilder::truncate), TRUNCATE, |x| Some(x.a)),
    ("concat", Two(ModelBuilder::concat), CONCAT, |x| Some((x.a << x.bits[1]) + x.b)),
    ("equal", Two(ModelBuilder::equal), COMPARE, |x| truth(x.a == x.b)),
    ("not_equal", Two(ModelBuilder::not_equal), COMPARE, |x| truth(x.a != x.b)),
    ("less", Two(ModelBuilder::less), COMPARE, |x| truth(x.a < x.b)),
    ("less_equal", Two(ModelBuilder::less_equal), COMPARE, |x| truth(x.a <= x.b)),
    ("less_signed", Two(ModelBuilder::less_signed), COMPARE, |x| truth(x.sa < x.sb)),
    ("less_equal_signed", Two(ModelBuilder::less_equal_signed), COMPARE, |x| truth(x.sa <= x.sb)),
    ("logical_and", Two(ModelBuilder::logical_and), BOOLS, |x| truth(x.a == 1 && x.b == 1)),
    ("logical_or", Two(ModelBuilder::logical_or), BOOLS, |x| truth(x.a == 1 || x.b == 1)),
    ("implies", Two(ModelBuilder::implies), BOOLS, |x| truth(x.a == 0 || x.b == 1)),
    ("equivalent", Two(ModelBuilder::equivalent), BOOLS, |x| truth(x.a == x.b)),
    ("logical_not", Any(|m, x, _| m.logical_not(x[0])), BOOL, |x| truth(x.a == 0)),
    ("select", Any(|m, x, _| m.select(x[0], x[1], x[2])), SELECT,
        |x| Some(u128::from(x.all[if x.a == 1 { 1 } else { 2 }]))),
    ("inside no ranges", Any(|m, x, _| m.inside(x[0], &[])), ONE, |_| truth(false)),
    ("inside one value", Any(|m, x, _| m.inside(x[0], &[1..=1])), ONE, |x| truth(x.a == 1)),
    ("table", Any(|m, x, to| m.table(x[0], to, &[3, 1, 2])), TABLE,
        |x| [3, 1, 2].get(x.a.min(3) as usize).copied()),
    ("table, other entries", Any(|m, x, to| m.table(x[0], to, &[3, 1, 1])), TABLE,
        |x| [3, 1, 1].get(x.a.min(3) as usize).copied()),
    ("count_ones", To(ModelBuilder::count_ones), RESULT, |x| Some(x.a.count_ones().into())),
    ("unique of none", Any(|m, _, _| m.unique(&[])), NO_OPERANDS, |_| truth(true)),
    ("sum of none", Any(|m, _, to| m.sum(to, &[])), NONE, |_| Some(0)),
    ("unique of one", Any(|m, x, _| m.unique(x)), ONE, |_| truth(true)),
    ("unique", Any(|m, x, _| m.unique(x)), THREE, 
        |x| truth(x.all.iter().collect::<BTreeSet<_>>().len() == x.all.len())),
    ("unique with a repeat", Any(|m, x, _| m.unique(&[x[0], x[0]])), ONE, |_| truth(false)),
    ("sum", Any(|m, x, to| m.sum(to, x)), SUM,
        |x| Some(x.all.iter().map(|&value| u128::from(value)).sum())),
    ("sum with a repeat", Any(|m, x, to| m.sum(to, &[x[0], x[1], x[0]])), SAME,
        |x| Some(2 * x.a + x.b)),
    ("constant", Any(|m, _, to| m.constant(to, u64::MAX >> (64 - to.bits()))), NONE, |_| Some(u128::MAX)),
];

const COMMUTATIVE: [&str; 10] = [
    "add",
    "multiply",
    "and",
    "or",
    "xor",
    "equal",
    "not_equal",
    "logical_and",
    "logical_or",
    "equivalent",
];

fn width(bits: u32) -> Width {
    Width::new(bits).unwrap()
}

fn apply(builder: &mut ModelBuilder, call: Call, operands: &[Expr], to: Width) -> Expr {
    match call {
        Two(method) => method(builder, operands[0], operands[1]),
        To(method) => method(builder, operands[0], to),
        Any(method) => method(builder, operands, to),
    }
}

/// An expression over variables, observed only through `accepts`, by three models:
/// `result == expected` for a further variable `expected`, `result == result` (which holds exactly when the result is
/// defined) and `!(result == result)` (which holds for no result).
struct Probe {
    label: String,
    models: [Model; 3],
}

impl Probe {
    fn new(
        label: String,
        bits: &[u32],
        result_bits: u32,
        result: impl Fn(&mut ModelBuilder, &[Expr]) -> Expr,
    ) -> Self {
        let models = [0, 1, 2].map(|observation| {
            let mut m = ModelBuilder::new();
            let variables = variables(&mut m, bits);
            let result = result(&mut m, &variables);
            assert_eq!(m.width(result), width(result_bits), "{label}");
            let other = match observation {
                0 => m.variable(width(result_bits)).expr(),
                _ => result,
            };
            let mut constraint = m.equal(result, other);
            if observation == 2 {
                constraint = m.logical_not(constraint);
            }
            let block = m.block();
            m.constraint(block, constraint);
            m.finish()
        });
        Self { label, models }
    }

    /// Asserts the value for these variables; `None` means undefined.
    #[track_caller]
    fn check(&self, variables: &[u64], expected: Option<u64>) {
        let (label, [is_expected, is_defined, differs]) = (&self.label, &self.models);
        if let Some(value) = expected {
            let gives = |value| is_expected.accepts(&[variables, &[value]].concat());
            let holds = gives(value) && !gives(value ^ 1);
            assert!(holds, "{label}: {variables:?} do not give {value}");
        } else {
            let holds = is_defined.accepts(variables) || differs.accepts(variables);
            assert!(!holds, "{label}: {variables:?} give a defined result");
        }
    }
}

fn variables(m: &mut ModelBuilder, bits: &[u32]) -> Vec<Expr> {
    bits.iter()
        .map(|&bits| m.variable(width(bits)).expr())
        .collect()
}

/// Every combination of one value from each list.
fn product(lists: &[Vec<u64>]) -> Vec<Vec<u64>> {
    lists.iter().fold(vec![vec![]], |rows, list| {
        rows.iter()
            .flat_map(|row| list.iter().map(|&value| [&row[..], &[value]].concat()))
            .collect()
    })
}
/// The largest unsigned value of `bits` bits.
fn largest(bits: u32) -> u64 {
    u64::MAX >> (64 - bits)
}

fn every_value(bits: u32) -> Vec<u64> {
    (0..1 << bits).collect()
}

/// The values of a width where wrapping, sign and shift amounts change behavior.
fn corner_values(bits: u32) -> Vec<u64> {
    let max = largest(bits);
    let half = max / 2 + 1;
    let all = [
        0,
        1,
        2,
        63,
        64,
        65,
        1 << 32,
        (1 << 32) + 1,
        half - 1,
        half,
        half + 1,
        max - 1,
        max,
    ];
    all.into_iter()
        .filter(|&v| v <= max)
        .collect::<BTreeSet<_>>()
        .into_iter()
        .collect()
}

fn expected(define: Definition, all: &[u64], bits: &[u32], to: u32) -> Option<u64> {
    let get = |i: usize| all.get(i).map_or(0, |&value| u128::from(value));
    let signed = |i: usize| match bits.get(i) {
        Some(&bits) if get(i) >> (bits - 1) == 1 => get(i) as i128 - (1 << bits),
        _ => get(i) as i128,
    };
    let args = Args {
        a: get(0),
        b: get(1),
        sa: signed(0),
        sb: signed(1),
        all,
        bits,
    };
    define(&args).map(|value| (value & u128::from(largest(to))) as u64)
}

/// Checks every operator at every shape that the parameter pairs give.
fn check_operators(parameters: &[(u32, u32)], values: fn(u32) -> Vec<u64>) {
    for &(name, call, shape, define) in OPERATORS {
        let shapes: BTreeSet<_> = parameters
            .iter()
            .filter_map(|&(w, k)| shape(w, k))
            .collect();
        for (bits, to) in shapes {
            let label = format!("{name}, operand widths {bits:?}, result width {to}");
            let probe = Probe::new(label, &bits, to, |m, x| apply(m, call, x, width(to)));
            let lists: Vec<_> = bits.iter().map(|&bits| values(bits)).collect();
            for operands in product(&lists) {
                probe.check(&operands, expected(define, &operands, &bits, to));
            }
        }
    }
}

/// Every operator equals its definition for all operand values at widths 1 to 4.
#[test]
fn operators_match_their_definitions() {
    let pairs: Vec<(u32, u32)> = (1..=4).flat_map(|w| (1..=4).map(move |k| (w, k))).collect();
    check_operators(&pairs, every_value);
}

/// Operators use all 64 bits, wrap at 2^64 and compare shift amounts in full.
#[test]
fn operators_match_their_definitions_at_wide_widths() {
    let pairs = [
        (64, 64),
        (64, 1),
        (1, 64),
        (32, 32),
        (64, 6),
        (64, 7),
        (63, 1),
    ];
    check_operators(&pairs, corner_values);
}

/// The value of an operator that ignores an undefined operand which cannot change the
/// result: `&&`, `||`, `->`, `?:` and `unique` of one (Figure 18-3, 11.4.11, 18.5.4).
fn lazy(name: &str, x: &[Option<u64>]) -> Option<Option<u64>> {
    let or = |a: Option<u64>, b: Option<u64>| match (a, b) {
        (Some(1), _) | (_, Some(1)) => Some(1),
        _ => a.and(b).map(|_| 0),
    };
    let not = |a: Option<u64>| a.map(|a| a ^ 1);
    match name {
        "logical_and" => Some(not(or(not(x[0]), not(x[1])))),
        "logical_or" => Some(or(x[0], x[1])),
        // An undefined condition is never hidden (18.5.12).
        "implies" => Some(x[0].and_then(|c| if c == 1 { x[1] } else { Some(1) })),
        "select" => Some(x[0].and_then(|c| if c == 1 { x[1] } else { x[2] })),
        // A group of fewer than two has no effect (18.5.4).
        "unique of one" => Some(Some(1)),
        _ => None,
    }
}

/// An operator is undefined if any operand is, except for the lazy ones.
#[test]
fn undefined_operands_propagate() {
    for &(name, call, shape, define) in OPERATORS {
        for (w, k) in [(1, 1), (3, 2)] {
            let Some((bits, to)) = shape(w, k) else {
                continue;
            };
            // Each operand is a value divided by a one-or-zero divisor of its width.
            let doubled: Vec<u32> = bits.iter().flat_map(|&bits| [bits, bits]).collect();
            let label = format!("{name} of possibly undefined operands, widths {bits:?}");
            let probe = Probe::new(label, &doubled, to, |m, x| {
                let divide = |pair: &[Expr]| m.divide_unsigned(pair[0], pair[1]);
                let operands: Vec<Expr> = x.chunks(2).map(divide).collect();
                apply(m, call, &operands, width(to))
            });
            // The value one past the largest stands for an undefined operand.
            let lists: Vec<_> = bits.iter().map(|&b| (0..=1 << b).collect()).collect();
            for row in product(&lists) {
                let operands: Vec<Option<u64>> = (row.iter().zip(&bits))
                    .map(|(&value, &bits)| (value >> bits == 0).then_some(value))
                    .collect();
                let strict = || {
                    let values = operands.iter().copied().collect::<Option<Vec<_>>>()?;
                    expected(define, &values, &bits, to)
                };
                let variables: Vec<u64> = (operands.iter())
                    .flat_map(|operand| operand.map_or([1, 0], |value| [value, 1]))
                    .collect();
                probe.check(&variables, lazy(name, &operands).unwrap_or_else(strict));
            }
        }
    }
}

/// `inside` is membership in the union of its ranges; one with low > high is empty.
#[test]
fn inside_matches_its_definition() {
    let ranges = product(&[every_value(3), every_value(3)]);
    for first in &ranges {
        for second in &ranges {
            let list = [first[0]..=first[1], second[0]..=second[1]];
            let probe = Probe::new(format!("inside {list:?}"), &[3], 1, |m, x| {
                m.inside(x[0], &list)
            });
            for value in every_value(3) {
                let member = list.iter().any(|range| range.contains(&value));
                probe.check(&[value], Some(u64::from(member)));
            }
        }
    }
    let max = u64::MAX;
    let list = [max - 1..=max, 0..=0];
    let probe = Probe::new(format!("inside {list:?}"), &[64], 1, |m, x| {
        m.inside(x[0], &list)
    });
    for (value, member) in [(0, 1), (1, 0), (max - 2, 0), (max - 1, 1), (max, 1)] {
        probe.check(&[value], Some(member));
    }
    let list = [0..=max, 5..=5];
    let probe = Probe::new(format!("inside {list:?}"), &[64], 1, |m, x| {
        m.inside(x[0], &list)
    });
    for value in [0, 5, max] {
        probe.check(&[value], Some(1));
    }
    // Several ranges, out of order, that overlap, touch and contain one another.
    let list = [12..=13, 0..=9, 2..=3, 5..=6, 15..=15];
    let probe = Probe::new(format!("inside {list:?}"), &[4], 1, |m, x| {
        m.inside(x[0], &list)
    });
    for value in every_value(4) {
        probe.check(&[value], Some(u64::from(![10, 11, 14].contains(&value))));
    }
    // The bounds of an empty range need not fit.
    let list = [RangeInclusive::new(100, 3)];
    Probe::new("inside 100..=3".into(), &[4], 1, |m, x| {
        m.inside(x[0], &list)
    })
    .check(&[3], Some(0));
}

/// `inside_signed` is membership of the two's complement value; a range that crosses 0
/// is one set, and one with start above end is empty (11.4.13).
#[test]
fn inside_signed_matches_its_definition() {
    let ends: Vec<i64> = (-4..4).collect();
    let ranges: Vec<RangeInclusive<i64>> = (ends.iter())
        .flat_map(|&start| ends.iter().map(move |&end| start..=end))
        .collect();
    for first in &ranges {
        for second in &ranges {
            let list = [first.clone(), second.clone()];
            let probe = Probe::new(format!("inside_signed {list:?}"), &[3], 1, |m, x| {
                m.inside_signed(x[0], &list)
            });
            for value in every_value(3) {
                let number = value as i64 - if value < 4 { 0 } else { 8 };
                let member = list.iter().any(|range| range.contains(&number));
                probe.check(&[value], Some(u64::from(member)));
            }
        }
    }
    let list = [i64::MIN..=i64::MIN, -1..=-1, i64::MAX..=i64::MAX];
    let probe = Probe::new(format!("inside_signed {list:?}"), &[64], 1, |m, x| {
        m.inside_signed(x[0], &list)
    });
    let (min, max) = (1 << 63, u64::MAX);
    for (value, member) in [
        (min, 1),
        (min + 1, 0),
        (max, 1),
        (max - 1, 0),
        (min - 1, 1),
        (0, 0),
    ] {
        probe.check(&[value], Some(member));
    }
    // The bounds of an empty range need not fit.
    let list = [RangeInclusive::new(100, -100)];
    Probe::new("inside_signed 100..=-100".into(), &[4], 1, |m, x| {
        m.inside_signed(x[0], &list)
    })
    .check(&[4], Some(0));

    let mut m = ModelBuilder::new();
    let x = m.variable(width(4)).expr();
    let crossing = m.inside_signed(x, &[-2..=1]);
    assert_eq!(
        crossing,
        m.inside(x, &[0..=1, 14..=15]),
        "a range that crosses 0"
    );
    let extremes = m.inside_signed(x, &[-8..=-8, 7..=7]);
    assert_eq!(
        extremes,
        m.inside(x, &[7..=8]),
        "touching as unsigned values"
    );
}

/// A repeated request returns the same expression and different requests do not.
#[test]
fn equal_nodes_are_shared() {
    let mut m = ModelBuilder::new();
    let mut leaves: HashMap<(usize, u32), Expr> = HashMap::new();
    let mut seen: Vec<(&str, Expr)> = Vec::new();
    // `unique` of one is the same constant as of none, checked below.
    for &(name, call, shape, _) in OPERATORS.iter().filter(|row| row.0 != "unique of one") {
        let (bits, to) = shape(3, 2).unwrap();
        let operands: Vec<Expr> = (bits.iter().enumerate())
            .map(|(i, &b)| {
                *leaves
                    .entry((i, b))
                    .or_insert_with(|| m.variable(width(b)).expr())
            })
            .collect();
        let first = apply(&mut m, call, &operands, width(to));
        assert_eq!(
            apply(&mut m, call, &operands, width(to)),
            first,
            "{name} is not shared"
        );
        for &(other, expression) in &seen {
            assert_ne!(first, expression, "{name} and {other} share an expression");
        }
        seen.push((name, first));
    }
    let x = m.variable(width(8)).expr();
    let [table, one] = [m.table(x, width(4), &[1]), m.constant(width(8), 1)];
    assert_ne!(
        m.table(x, width(5), &[1]),
        table,
        "tables of different widths"
    );
    assert_eq!(m.constant(width(8), 1), one);
    assert_ne!(
        m.constant(width(9), 1),
        one,
        "constants of different widths"
    );
    assert_ne!(m.variable(width(8)).expr(), x, "variables are always new");
    let resizes: [(&str, Resize, [u32; 2]); 4] = [
        ("zero_extend", ModelBuilder::zero_extend, [9, 10]),
        ("sign_extend", ModelBuilder::sign_extend, [9, 10]),
        ("truncate", ModelBuilder::truncate, [3, 4]),
        ("count_ones", ModelBuilder::count_ones, [4, 5]),
    ];
    for (name, method, widths) in resizes {
        let [first, second] = widths.map(|bits| method(&mut m, x, width(bits)));
        assert_ne!(first, second, "{name} to {widths:?}");
        assert_eq!(
            [first, second].map(|e| m.width(e)),
            widths.map(width),
            "{name}"
        );
    }
    let y = m.variable(width(8)).expr();
    assert_eq!(m.sum(width(8), &[x, y]), m.add(x, y), "sum of two");
    assert_eq!(m.sum(width(8), &[x]), x, "sum of one");
    let [p, q] = [(); 2].map(|()| m.variable(width(1)).expr());
    assert_eq!(m.equivalent(p, q), m.equal(p, q), "equivalent is equal");
    assert_eq!(m.logical_not(p), m.not(p), "logical_not is not");
    let holds = m.constant(Width::BOOLEAN, 1);
    assert_eq!(
        [m.unique(&[]), m.unique(&[x])],
        [holds; 2],
        "unique of fewer than two"
    );

    // Only commutative operators, `sum` and `unique` ignore the order of operands.
    let mut m = ModelBuilder::new();
    let [a, b, c] = [(); 3].map(|()| m.variable(width(1)).expr());
    for &(name, call, ..) in OPERATORS {
        let Two(method) = call else { continue };
        let same = method(&mut m, a, b) == method(&mut m, b, a);
        assert_eq!(
            same,
            COMMUTATIVE.contains(&name),
            "swapped operands of {name}"
        );
    }
    let bit = width(1);
    for order in [[a, c, b], [b, a, c], [c, b, a]] {
        assert_eq!(
            m.sum(bit, &order),
            m.sum(bit, &[a, b, c]),
            "sum of {order:?}"
        );
        assert_eq!(
            m.unique(&order),
            m.unique(&[a, b, c]),
            "unique of {order:?}"
        );
    }
    assert_ne!(
        m.sum(bit, &[a, a, b]),
        m.sum(bit, &[a, b]),
        "sum keeps duplicates"
    );
    assert_ne!(
        m.unique(&[a, a, b]),
        m.unique(&[a, b]),
        "unique keeps duplicates"
    );
}

/// `inside` is shared between equal sets; nothing else is simplified except that a
/// change to the operand's own width returns the operand.
#[test]
fn simplification_is_limited() {
    let mut m = ModelBuilder::new();
    let x = m.variable(width(4)).expr();
    let apart = m.inside(x, &[1..=2, 5..=9]);
    assert_eq!(m.inside(x, &[5..=9, 1..=2]), apart, "reordered ranges");
    let joined = m.inside(x, &[1..=9]);
    for list in [
        [1..=4, 5..=9],
        [5..=9, 1..=4],
        [1..=6, 4..=9],
        [1..=9, 3..=5],
    ] {
        assert_eq!(m.inside(x, &list), joined, "{list:?}");
    }
    assert_ne!(apart, joined, "ranges with a gap between them");
    for method in [
        ModelBuilder::zero_extend,
        ModelBuilder::sign_extend,
        ModelBuilder::truncate,
    ] {
        assert_eq!(method(&mut m, x, width(4)), x, "same width");
    }
    let zero = m.constant(width(4), 0);
    assert_ne!(m.add(x, zero), x);
    assert_ne!(m.subtract(x, x), zero);
    let inverted = m.not(x);
    assert_ne!(m.not(inverted), x);
}

/// A variable's index is its position in the values, counted from 0 in creation order,
/// and constraints are numbered in creation order.
#[test]
fn creation_order_is_kept() {
    let mut m = ModelBuilder::new();
    let one = m.constant(width(8), 1);
    let x = m.variable(width(8));
    let two = m.constant(width(8), 2);
    let y = m.variable(width(4));
    assert_eq!([x.index(), y.index()], [0, 1]);
    assert_eq!([x, y].map(|v| m.width(v.expr())), [width(8), width(4)]);
    let wide = m.zero_extend(y.expr(), width(8));
    let (first, second) = (m.equal(wide, two), m.equal(x.expr(), one));
    let blocks = [m.block(), m.block()];
    assert_eq!(blocks.map(|block| block.index()), [0, 1]);
    assert_eq!([0, 1].map(|number| m.block_id(number)), blocks.map(Some));
    assert_eq!(m.block_id(2), None);
    let ids = [first, second, first].map(|constraint| m.constraint(blocks[1], constraint));
    assert_eq!(ids.map(|id| id.index()), [0, 1, 2]);
    let model = m.finish();
    assert!(model.accepts(&[1, 2]));
    assert!(!model.accepts(&[2, 2]) && !model.accepts(&[1, 1]));
}

/// Evaluation does not recurse, so a very deep graph evaluates on a small stack.
#[test]
fn deep_graphs_evaluate() {
    let mut m = ModelBuilder::new();
    let (x, one) = (m.variable(width(32)).expr(), m.constant(width(32), 1));
    let chain = (0..100_000).fold(x, |sum, _| m.add(sum, one));
    let total = m.constant(width(32), 100_000);
    let constraint = m.equal(chain, total);
    let block = m.block();
    m.constraint(block, constraint);
    let model = m.finish();
    assert!(model.accepts(&[0]) && !model.accepts(&[1]));
}

/// A width is from 1 to 64 bits, and without constraints every value is accepted, even
/// beside unused undefined expressions.
#[test]
fn a_model_without_constraints_accepts_everything() {
    assert!((1..=64).all(|bits| Width::new(bits).is_some()));
    assert!(Width::new(0).or(Width::new(65)).is_none());
    let empty = ModelBuilder::new().finish();
    assert!(empty.accepts(&[]));
    let mut m = ModelBuilder::new();
    let (long, zero) = (m.variable(width(64)).expr(), m.constant(width(64), 0));
    m.variable(width(1));
    m.divide_unsigned(long, zero);
    let model = m.finish();
    assert!(model.accepts(&[u64::MAX, 0]) && model.accepts(&[0, 1]));
}

/// The message `action` panics with, or `None` if it returns.
fn panic_message(action: impl FnOnce()) -> Option<String> {
    let payload = catch_unwind(AssertUnwindSafe(action)).err()?;
    Some(match payload.downcast::<String>() {
        Ok(message) => *message,
        Err(payload) => payload.downcast_ref::<&str>()?.to_string(),
    })
}

/// A wrong operand panics, with the method, the position of the operand and the widths or
/// values in the message.
#[test]
#[rustfmt::skip]
fn wrong_operands_panic() {
    // The message, the widths of the variables given, and the call.
    let cases: [Case; 32] = [
        ("`logical_and`, operand 0: width 13 where 1 is required", &[13, 1],
            |m, x, _| m.logical_and(x[0], x[1])),
        ("`logical_and`, operand 1: width 13 where 1 is required", &[1, 13],
            |m, x, _| m.logical_and(x[0], x[1])),
        ("`logical_or`, operand 0: width 13 where 1 is required", &[13, 13],
            |m, x, _| m.logical_or(x[0], x[1])),
        ("`implies`, operand 0: width 13 where 1 is required", &[13, 13],
            |m, x, _| m.implies(x[0], x[1])),
        ("`equivalent`, operand 0: width 13 where 1 is required", &[13, 13],
            |m, x, _| m.equivalent(x[0], x[1])),
        ("`logical_not`, operand 0: width 13 where 1 is required", &[13],
            |m, x, _| m.logical_not(x[0])),
        ("`select`, operand 0: width 13 where 1 is required", &[13],
            |m, x, _| m.select(x[0], x[0], x[0])),
        ("`select`, operand 2: width 29 where 13 is required", &[1, 13, 29],
            |m, x, _| m.select(x[0], x[1], x[2])),
        ("`constraint`, operand 0: width 13 where 1 is required", &[13],
            |m, x, _| { let block = m.block(); m.constraint(block, x[0]); x[0] }),
        ("`disable_soft`, operand 0: width 13 where 1 is required", &[13],
            |m, x, _| { let block = m.block(); m.disable_soft(block, Some(x[0]), &[]); x[0] }),
        ("`dist`, operand 0: the list of values is empty", &[13],
            |m, x, _| { let block = m.block(); m.dist(block, None, x[0], &[]); x[0] }),
        ("`dist`, operand 0: there can be one default, which weighs its whole range", &[13],
            |m, x, _| {
                let block = m.block();
                let item = DistItem { range: DistRange::Default, weight: x[0], per: Per::Range };
                m.dist(block, None, x[0], &[item, item]);
                x[0]
            }),
        ("`dist`, operand 0: width 29 where 13 is required", &[13, 29],
            |m, x, _| {
                let block = m.block();
                let range = DistRange::Values { low: x[0], high: x[1] };
                m.dist(block, None, x[0], &[DistItem { range, weight: x[0], per: Per::Value }]);
                x[0]
            }),
        ("`sum`, operand 0: width 29 where 13 is required", &[29], |m, x, to| m.sum(to, x)),
        ("`sum`, operand 0: width 29 where 13 is required", &[29],
            |m, x, to| m.sum(to, &[x[0], x[0]])),
        ("`unique`, operand 2: width 29 where 13 is required", &[13, 29],
            |m, x, _| m.unique(&[x[0], x[0], x[1]])),
        ("`sum`, operand 1: width 29 where 13 is required", &[13, 29], |m, x, to| m.sum(to, x)),
        // Positions are those of the call, not of the order the operands were made.
        ("`add`, operand 1: width 13 where 29 is required", &[13, 29],
            |m, x, _| m.add(x[1], x[0])),
        ("`sum`, operand 1: width 13 where 29 is required", &[13, 29],
            |m, x, _| m.sum(width(29), &[x[1], x[0]])),
        ("`table`, operand 1: the table has no entries", &[13],
            |m, x, to| m.table(x[0], to, &[])),
        ("`table`, operand 1: 8192 does not fit width 13", &[13],
            |m, x, to| m.table(x[0], to, &[0, 1 << 13])),
        ("`variable_in`, operand 0: the list of values is empty", &[],
            |m, _, to| m.variable_in(to, &[RangeInclusive::new(1, 0)]).expr()),
        ("`variable_in`, operand 1: 8192 does not fit width 13", &[],
            |m, _, to| m.variable_in(to, &[1..=2, 0..=1 << 13]).expr()),
        ("`constant`, operand 0: 8192 does not fit width 13", &[],
            |m, _, to| m.constant(to, 1 << 13)),
        ("`inside`, operand 1: 8192 does not fit width 13", &[13],
            |m, x, _| m.inside(x[0], &[1..=2, 0..=1 << 13])),
        ("`inside_signed`, operand 1: 4096 does not fit signed width 13", &[13],
            |m, x, _| m.inside_signed(x[0], &[-2..=1, 0..=4096])),
        ("`inside_signed`, operand 0: -4097 does not fit signed width 13", &[13],
            |m, x, _| m.inside_signed(x[0], &[-4097..=0])),
        ("`zero_extend`, operand 0: width 29 cannot be changed to 13 by this operator", &[29],
            |m, x, to| m.zero_extend(x[0], to)),
        ("`sign_extend`, operand 0: width 29 cannot be changed to 13 by this operator", &[29],
            |m, x, to| m.sign_extend(x[0], to)),
        ("`truncate`, operand 0: width 13 cannot be changed to 29 by this operator", &[13],
            |m, x, _| m.truncate(x[0], width(29))),
        ("`concat`, operand 1: widths 40 and 29 give more than 64 bits", &[40, 29],
            |m, x, _| m.concat(x[0], x[1])),
        ("`concat`, operand 1: widths 64 and 1 give more than 64 bits", &[64, 1],
            |m, x, _| m.concat(x[0], x[1])),
    ];
    // Every operator that requires equal widths.
    let binary = OPERATORS.iter().filter_map(|&(name, call, shape, _)| {
        let Two(method) = call else { return None };
        let message = format!("`{name}`, operand 1: width 29 where 13 is required");
        let build = move |m: &mut ModelBuilder| {
            let [a, b] = [13, 29].map(|bits| m.variable(width(bits)).expr());
            method(m, a, b)
        };
        (shape(2, 3)?.0 == [2, 2]).then(|| (message, Box::new(build) as Build))
    });
    let cases = cases.into_iter().map(|(message, bits, call)| {
        let build = move |m: &mut ModelBuilder| {
            let x = variables(m, bits);
            call(m, &x, width(13))
        };
        (message.to_string(), Box::new(build) as Build)
    });
    for (message, build) in binary.chain(cases) {
        let mut m = ModelBuilder::new();
        let got = panic_message(|| _ = build(&mut m));
        assert_eq!(got.as_ref(), Some(&message));
    }
}

/// An out-of-range expression of another builder, a slice of the wrong length and a
/// value wider than its declaration panic.
#[test]
fn misuse_panics() {
    let mut larger = ModelBuilder::new();
    let foreign = [(); 9].map(|()| larger.variable(width(1)).expr())[8];
    let uses: [(&str, Foreign); 12] = [
        ("width", |m, _, x| _ = m.width(x)),
        ("not", |m, _, x| _ = m.not(x)),
        ("add", |m, own, x| _ = m.add(own, x)),
        ("shift_left", |m, own, x| _ = m.shift_left(own, x)),
        ("select", |m, own, x| _ = m.select(own, own, x)),
        ("sum", |m, own, x| _ = m.sum(width(1), &[own, x])),
        ("unique", |m, _, x| _ = m.unique(&[x])),
        ("inside", |m, _, x| _ = m.inside(x, &[])),
        ("inside_signed", |m, _, x| _ = m.inside_signed(x, &[])),
        ("table", |m, _, x| _ = m.table(x, width(1), &[0])),
        ("count_ones", |m, _, x| _ = m.count_ones(x, width(1))),
        ("constraint", |m, _, x| {
            let block = m.block();
            m.constraint(block, x);
        }),
    ];
    for (name, use_foreign) in uses {
        let action = || {
            let mut m = ModelBuilder::new();
            let own = m.variable(width(1)).expr();
            use_foreign(&mut m, own, foreign);
        };
        assert!(
            panic_message(action).is_some(),
            "ModelBuilder::{name} takes a foreign expression"
        );
    }
    let other = larger.block();
    let action = || {
        let mut m = ModelBuilder::new();
        let always = m.constant(width(1), 1);
        m.constraint(other, always);
    };
    assert!(
        panic_message(action).is_some(),
        "a block of another builder"
    );
    let mut m = ModelBuilder::new();
    m.variable(width(4));
    m.variable(width(8));
    let never = m.constant(width(1), 0);
    let block = m.block();
    m.constraint(block, never);
    let model = m.finish();
    let wrong: [&[u64]; 6] = [&[], &[0], &[0, 0, 0], &[16, 0], &[0, 256], &[0, u64::MAX]];
    for values in wrong {
        let action = || _ = model.accepts(values);
        assert!(
            panic_message(action).is_some(),
            "accepts({values:?}) does not panic"
        );
    }
}
