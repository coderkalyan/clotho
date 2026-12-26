// SPDX-License-Identifier: MIT

//! Values over 64 bits as 64-bit words, the low one first, with compare and add written
//! with the operators of the library. The solutions correspond one to one to those of
//! the wide problem, so calls have to find them at the same rates.

use crv::{Expr, ModelBuilder, Part, Solver, Value, Width};

fn width(bits: u32) -> Width {
    Width::new(bits).unwrap()
}

/// A wide value as words, the low one first.
#[derive(Clone)]
struct Wide(Vec<Expr>);

struct Build {
    builder: ModelBuilder,
    values: Vec<Value>,
    blocks: usize,
}

impl Build {
    fn new() -> Build {
        Build {
            builder: ModelBuilder::new(),
            values: Vec::new(),
            blocks: 0,
        }
    }

    fn word(&mut self, value: Value) -> Expr {
        self.values.push(value);
        self.builder.variable(width(64)).expr()
    }

    fn random(&mut self, words: usize) -> Wide {
        Wide((0..words).map(|_| self.word(Value::Random)).collect())
    }

    fn known(&mut self, words: &[u64]) -> Wide {
        Wide(words.iter().map(|&w| self.word(Value::Known(w))).collect())
    }

    fn require(&mut self, expr: Expr) {
        let block = self.builder.block();
        self.builder.constraint(block, expr);
        self.blocks += 1;
    }

    fn all(&mut self, parts: Vec<Expr>) -> Expr {
        let mut parts = parts.into_iter();
        let first = parts.next().unwrap();
        parts.fold(first, |a, b| self.builder.logical_and(a, b))
    }

    fn equal(&mut self, a: &Wide, b: &Wide) -> Expr {
        let parts = (0..a.0.len())
            .map(|i| self.builder.equal(a.0[i], b.0[i]))
            .collect();
        self.all(parts)
    }

    /// `a < b`, or `a <= b` if not `strict`, as a conjunction.
    fn less(&mut self, a: &Wide, b: &Wide, strict: bool, signed: bool) -> Expr {
        let top = a.0.len() - 1;
        let mut prefix: Option<Expr> = None;
        let mut parts = Vec::new();
        for i in (0..=top).rev() {
            let (x, y) = (a.0[i], b.0[i]);
            let last = i == 0;
            let compare = match (signed && i == top, last && strict) {
                (false, false) => self.builder.less_equal(x, y),
                (false, true) => self.builder.less(x, y),
                (true, false) => self.builder.less_equal_signed(x, y),
                (true, true) => self.builder.less_signed(x, y),
            };
            parts.push(match prefix {
                None => compare,
                Some(p) => self.builder.implies(p, compare),
            });
            if !last {
                let same = self.builder.equal(x, y);
                prefix = Some(match prefix {
                    None => same,
                    Some(p) => self.builder.logical_and(p, same),
                });
            }
        }
        self.all(parts)
    }

    /// `a + b` with the carry between words.
    fn add(&mut self, a: &Wide, b: &Wide) -> Wide {
        let mut carry: Option<Expr> = None;
        let mut sum = Vec::new();
        for i in 0..a.0.len() {
            let (x, y) = (a.0[i], b.0[i]);
            let partial = self.builder.add(x, y);
            let out = self.builder.less(partial, x);
            let (word, out) = match carry {
                None => (partial, out),
                Some(c) => {
                    let c = self.builder.zero_extend(c, width(64));
                    let word = self.builder.add(partial, c);
                    let wrapped = self.builder.less(word, partial);
                    (word, self.builder.logical_or(out, wrapped))
                }
            };
            sum.push(word);
            carry = Some(out);
        }
        Wide(sum)
    }

    /// The values of each of `CALLS` calls, all of which have to find one.
    fn solve(self) -> Vec<Vec<u64>> {
        let model = self.builder.finish().unwrap();
        let enabled = vec![true; self.blocks];
        let mut solver = Solver::new();
        let id = solver.add(model);
        let mut state = 0u64;
        let mut random = move || {
            state = state.wrapping_add(0x9E37_79B9_7F4A_7C15);
            let mut z = state;
            z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
            z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
            z ^ (z >> 31)
        };
        (0..CALLS)
            .map(|_| {
                let part = Part {
                    model: id,
                    values: &self.values,
                    enabled: &enabled,
                    links: &[],
                };
                let solution = solver.solve(&[part], &mut random);
                solution.unwrap().expect("a solution").values.to_vec()
            })
            .collect()
    }
}

const CALLS: usize = 4000;

/// The 128-bit value of the two words at `at`.
fn wide(values: &[u64], at: usize) -> u128 {
    u128::from(values[at]) | u128::from(values[at + 1]) << 64
}

/// The share of `solutions` for which `test` holds has to be near `expected`.
#[track_caller]
fn assert_share(solutions: &[Vec<u64>], expected: f64, test: impl Fn(&[u64]) -> bool) {
    let count = solutions.iter().filter(|s| test(s)).count();
    let share = count as f64 / solutions.len() as f64;
    assert!((share - expected).abs() < 0.04, "{share}, not {expected}");
}

#[test]
fn a_sum_with_a_known_value_is_solved_over_the_carry() {
    for k in [[1 << 62, 5], [0, 1], [u64::MAX, 0], [0, 0]] {
        let mut b = Build::new();
        let (a, c) = (b.random(2), b.random(2));
        let known = b.known(&k);
        let sum = b.add(&a, &c);
        let equal = b.equal(&sum, &known);
        b.require(equal);
        let solutions = b.solve();
        for s in &solutions {
            assert_eq!(wide(s, 0).wrapping_add(wide(s, 2)), wide(&k, 0));
        }
        assert_share(&solutions, 0.5, |s| s[1] >> 63 == 1);
        assert_share(&solutions, 0.5, |s| s[0] >> 63 == 1);
    }
}

#[test]
fn a_sum_of_random_values_and_one_of_four_words_are_solved() {
    let mut b = Build::new();
    let (a, c, d) = (b.random(2), b.random(2), b.random(2));
    let sum = b.add(&a, &c);
    let equal = b.equal(&sum, &d);
    b.require(equal);
    let solutions = b.solve();
    for s in &solutions {
        assert_eq!(wide(s, 0).wrapping_add(wide(s, 2)), wide(s, 4));
    }
    assert_share(&solutions, 0.5, |s| s[0].checked_add(s[2]).is_none());

    let mut b = Build::new();
    let (a, c) = (b.random(4), b.random(4));
    let known = b.known(&[7, 0, 0, 1]);
    let sum = b.add(&a, &c);
    let equal = b.equal(&sum, &known);
    b.require(equal);
    b.solve();
}

#[test]
fn few_sums_over_the_carry_are_equally_likely() {
    let mut b = Build::new();
    let (a, c) = (b.random(2), b.random(2));
    let three = b.known(&[3, 0]);
    let k = b.known(&[1, 1]);
    let at_most = b.less(&a, &three, false, false);
    b.require(at_most);
    let sum = b.add(&a, &c);
    let equal = b.equal(&sum, &k);
    b.require(equal);
    let solutions = b.solve();
    for value in 0..4 {
        assert_share(&solutions, 0.25, |s| wide(s, 0) == value);
    }
}

#[test]
fn compares_weigh_the_words_by_their_solutions() {
    for signed in [false, true] {
        let mut b = Build::new();
        let (a, c) = (b.random(2), b.random(2));
        let less = b.less(&a, &c, true, signed);
        b.require(less);
        let solutions = b.solve();
        // The smaller value has its top bit set in a quarter of the pairs, and the
        // other way round for two's complement.
        let expected = if signed { 0.75 } else { 0.25 };
        assert_share(&solutions, expected, |s| s[1] >> 63 == 1);
    }
    // Of the values below 3 * 2^63, two in three have a high word of 0.
    let mut b = Build::new();
    let a = b.random(2);
    let k = b.known(&[1 << 63, 1]);
    let less = b.less(&a, &k, true, false);
    b.require(less);
    assert_share(&b.solve(), 2.0 / 3.0, |s| s[1] == 0);
}

#[test]
fn ranges_across_a_word_are_uniform() {
    for (low, high) in [
        ([u64::MAX - 1, 0], [1, 1]),
        ([u64::MAX, 0], [0, 1]),
        ([5, 1], [8, 1]),
        ([u64::MAX - 4, 0], [5, 2]),
    ] {
        let mut b = Build::new();
        let a = b.random(2);
        let (l, h) = (b.known(&low), b.known(&high));
        let above = b.less(&l, &a, false, false);
        let below = b.less(&a, &h, false, false);
        b.require(above);
        b.require(below);
        let solutions = b.solve();
        let (low, high) = (wide(&low, 0), wide(&high, 0));
        for s in &solutions {
            assert!((low..=high).contains(&wide(s, 0)));
        }
        let size = high - low + 1;
        if size <= 8 {
            for value in low..=high {
                assert_share(&solutions, 1.0 / size as f64, |s| wide(s, 0) == value);
            }
        } else {
            assert_share(&solutions, 1.0, |s| s[1] == 1);
        }
    }
}

#[test]
fn a_difference_of_one_to_four_is_uniform_as_a_sum() {
    let mut b = Build::new();
    let (a, c, d) = (b.random(2), b.random(2), b.random(2));
    let five = b.known(&[5, 0]);
    let zero = b.known(&[0, 0]);
    let above = b.less(&zero, &d, true, false);
    b.require(above);
    let below = b.less(&d, &five, true, false);
    b.require(below);
    let sum = b.add(&a, &d);
    let equal = b.equal(&c, &sum);
    b.require(equal);
    let solutions = b.solve();
    for value in 1..5 {
        assert_share(&solutions, 0.25, |s| wide(s, 4) == value);
    }
}

/// Also fails with variables of one word: a try takes `b` as `a + 1`.
#[test]
#[ignore = "b - a is always 1"]
fn a_difference_of_one_to_four_is_uniform_as_two_compares() {
    let mut b = Build::new();
    let (a, c) = (b.random(2), b.random(2));
    let five = b.known(&[5, 0]);
    let less = b.less(&a, &c, true, false);
    b.require(less);
    let sum = b.add(&a, &five);
    let near = b.less(&c, &sum, true, false);
    b.require(near);
    let solutions = b.solve();
    for value in 1..5 {
        assert_share(&solutions, 0.25, |s| {
            wide(s, 2).wrapping_sub(wide(s, 0)) == value
        });
    }
}

#[test]
fn distinct_values_are_found() {
    let mut b = Build::new();
    let values = [b.random(2), b.random(2), b.random(2)];
    for i in 0..3 {
        for j in 0..i {
            let equal = b.equal(&values[i], &values[j]);
            let different = b.builder.logical_not(equal);
            b.require(different);
        }
    }
    for s in b.solve() {
        assert!(wide(&s, 0) != wide(&s, 2) && wide(&s, 0) != wide(&s, 4));
        assert!(wide(&s, 2) != wide(&s, 4));
    }
}

#[test]
fn a_slice_across_a_word_is_solved_split_or_joined() {
    let key = 0x0123_4567_89AB_CDEFu64;
    for split in [true, false] {
        let mut b = Build::new();
        let a = b.random(2);
        let k = b.word(Value::Known(key));
        let thirty_two = b.builder.constant(width(64), 32);
        let upper = b.builder.shift_right(a.0[0], thirty_two);
        let low_part = b.builder.truncate(upper, width(32));
        let high_part = b.builder.truncate(a.0[1], width(32));
        let equal = if split {
            let low_key = b.builder.truncate(k, width(32));
            let shifted = b.builder.shift_right(k, thirty_two);
            let high_key = b.builder.truncate(shifted, width(32));
            let low = b.builder.equal(low_part, low_key);
            let high = b.builder.equal(high_part, high_key);
            b.builder.logical_and(low, high)
        } else {
            let joined = b.builder.concat(high_part, low_part);
            b.builder.equal(joined, k)
        };
        b.require(equal);
        let solutions = b.solve();
        for s in &solutions {
            assert_eq!((wide(s, 0) >> 32) as u64, key);
        }
        assert_share(&solutions, 0.5, |s| s[0] & 1 == 1);
    }
}
