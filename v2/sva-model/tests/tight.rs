// SPDX-License-Identifier: MIT

//! Tight satisfaction against F.5.2. Each expected set of words is worked out
//! from the rule it cites and stated as a plain predicate on the word, then
//! checked on every word up to a length over an alphabet that includes ⊤ and
//! ⊥.

use sva_model::Letter::{Bottom, Top};
use sva_model::{Bool, Letter, Prop, Seq, Valuation, tight};

const A: Prop = Prop(0);
const B: Prop = Prop(1);
const C: Prop = Prop(2);
const D: Prop = Prop(3);

/// A set of atomic propositions as a bit mask.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Bits(u32);

impl Valuation for Bits {
    fn holds(&self, prop: Prop) -> bool {
        self.0 >> prop.0 & 1 == 1
    }
}

type Word = [Letter<Bits>];

/// Every word of at most `max_len` letters over Σ for `props` propositions.
fn words(props: u32, max_len: usize) -> Vec<Vec<Letter<Bits>>> {
    let mut alphabet = vec![Top, Bottom];
    alphabet.extend((0..1 << props).map(|bits| Letter::Valuation(Bits(bits))));

    let mut all = vec![vec![]];
    let mut longest = all.clone();
    for _ in 0..max_len {
        longest = longest
            .iter()
            .flat_map(|w| alphabet.iter().map(|l| [w.as_slice(), &[*l]].concat()))
            .collect();
        all.extend(longest.iter().cloned());
    }
    all
}

/// `r` is tightly satisfied by exactly the words `expected` accepts.
fn check(r: &Seq, props: u32, max_len: usize, expected: impl Fn(&Word) -> bool) {
    for w in words(props, max_len) {
        assert_eq!(
            tight(&w, r).holds(0, w.len()),
            expected(&w),
            "{r:?} on {w:?}"
        );
    }
}

/// A letter satisfies a proposition (F.5): ⊤ always, ⊥ never.
fn sat(letter: &Letter<Bits>, prop: Prop) -> bool {
    match letter {
        Top => true,
        Bottom => false,
        Letter::Valuation(bits) => bits.holds(prop),
    }
}

/// A letter of 2^P that contains the proposition.
fn has(letter: &Letter<Bits>, prop: Prop) -> bool {
    matches!(letter, Letter::Valuation(bits) if bits.holds(prop))
}

fn prop(prop: Prop) -> Seq {
    Seq::Bool(Bool::Prop(prop))
}

fn constant(value: bool) -> Seq {
    Seq::Bool(Bool::Const(value))
}

fn concat(r1: Seq, r2: Seq) -> Seq {
    Seq::Concat(Box::new(r1), Box::new(r2))
}

fn fusion(r1: Seq, r2: Seq) -> Seq {
    Seq::Fusion(Box::new(r1), Box::new(r2))
}

fn or(r1: Seq, r2: Seq) -> Seq {
    Seq::Or(Box::new(r1), Box::new(r2))
}

fn intersect(r1: Seq, r2: Seq) -> Seq {
    Seq::Intersect(Box::new(r1), Box::new(r2))
}

fn first_match(r: Seq) -> Seq {
    Seq::FirstMatch(Box::new(r))
}

fn repeat(r: Seq) -> Seq {
    Seq::Repeat(Box::new(r))
}

#[test]
fn a_boolean_is_one_letter_that_satisfies_it() {
    check(&prop(A), 2, 4, |w| w.len() == 1 && sat(&w[0], A));
}

#[test]
fn top_satisfies_every_boolean_and_bottom_none() {
    // F.5: ⊤ ⊨ b and ⊥ ⊭ b for any b, so ⊤ satisfies `0` and ⊥ does not
    // satisfy `1`.
    check(&constant(false), 2, 4, |w| w == [Top]);
    check(&constant(true), 2, 4, |w| w.len() == 1 && w[0] != Bottom);

    let not_a = Seq::Bool(Bool::Not(Box::new(Bool::Prop(A))));
    check(&not_a, 2, 4, |w| {
        w.len() == 1 && w[0] != Bottom && !has(&w[0], A)
    });
}

#[test]
fn boolean_connectives_are_read_in_the_valuation() {
    let a_and_b = Seq::Bool(Bool::And(Box::new(Bool::Prop(A)), Box::new(Bool::Prop(B))));
    check(&a_and_b, 2, 4, |w| {
        w.len() == 1 && sat(&w[0], A) && sat(&w[0], B)
    });

    let a_or_b = Seq::Bool(Bool::Or(Box::new(Bool::Prop(A)), Box::new(Bool::Prop(B))));
    check(&a_or_b, 2, 4, |w| {
        w.len() == 1 && (sat(&w[0], A) || sat(&w[0], B))
    });
}

#[test]
fn concatenation_splits_the_word_in_two() {
    check(&concat(prop(A), prop(B)), 2, 4, |w| {
        w.len() == 2 && sat(&w[0], A) && sat(&w[1], B)
    });
}

#[test]
fn fusion_shares_one_letter() {
    // w = xyz with |y| = 1: the letter y ends R1 and begins R2.
    check(&fusion(prop(A), prop(B)), 2, 4, |w| {
        w.len() == 1 && sat(&w[0], A) && sat(&w[0], B)
    });

    let r = fusion(concat(prop(A), prop(B)), concat(prop(C), prop(D)));
    check(&r, 4, 3, |w| {
        w.len() == 3 && sat(&w[0], A) && sat(&w[1], B) && sat(&w[1], C) && sat(&w[2], D)
    });
}

#[test]
fn or_takes_either_operand() {
    check(&or(prop(A), concat(prop(A), prop(B))), 2, 4, |w| {
        (w.len() == 1 && sat(&w[0], A)) || (w.len() == 2 && sat(&w[0], A) && sat(&w[1], B))
    });
}

#[test]
fn intersect_takes_both_operands_over_the_same_word() {
    let r = intersect(
        concat(prop(A), constant(true)),
        concat(constant(true), prop(B)),
    );
    check(&r, 2, 4, |w| w.len() == 2 && sat(&w[0], A) && sat(&w[1], B));

    // Operands of different lengths share no word.
    check(&intersect(prop(A), concat(prop(A), prop(A))), 2, 4, |_| {
        false
    });
}

#[test]
fn first_match_rejects_a_word_with_a_matching_proper_prefix() {
    // The prefix is read in the dual word, x̄. `a ##1 b` extends `a`, and the
    // one-letter prefix x has x̄ ⊨ a unless x is ⊤, whose dual is ⊥. So the
    // two-letter match survives only behind a ⊤.
    check(
        &first_match(or(prop(A), concat(prop(A), prop(B)))),
        2,
        4,
        |w| (w.len() == 1 && sat(&w[0], A)) || (w.len() == 2 && w[0] == Top && sat(&w[1], B)),
    );

    // Every nonempty prefix of a match of `a[*1:$]` is one too, unless its
    // dual holds a ⊥. The prefixes all contain the first letter, so a longer
    // word survives exactly when that letter is ⊤.
    check(&first_match(repeat(prop(A))), 2, 4, |w| {
        !w.is_empty() && w.iter().all(|l| sat(l, A)) && (w.len() == 1 || w[0] == Top)
    });
}

#[test]
fn first_match_counts_the_empty_prefix() {
    // The empty word tightly satisfies the operand and is a prefix of every
    // word, so no other word is a first match.
    check(&first_match(or(Seq::Empty, prop(A))), 2, 4, <[_]>::is_empty);
}

#[test]
fn null_repetition_is_the_empty_word() {
    check(&Seq::Empty, 2, 4, <[_]>::is_empty);
}

#[test]
fn the_empty_word_is_the_identity_of_concatenation_and_has_no_fusion() {
    let a = |w: &Word| w.len() == 1 && sat(&w[0], A);
    check(&concat(Seq::Empty, prop(A)), 2, 4, a);
    check(&concat(prop(A), Seq::Empty), 2, 4, a);

    // A fusion needs a letter y that both operands' words contain.
    check(&fusion(Seq::Empty, prop(A)), 2, 4, |_| false);
    check(&fusion(prop(A), Seq::Empty), 2, 4, |_| false);
}

#[test]
fn unbounded_repetition_is_one_or_more_factors() {
    check(&repeat(prop(A)), 2, 5, |w| {
        !w.is_empty() && w.iter().all(|l| sat(l, A))
    });

    check(&repeat(concat(prop(A), prop(B))), 2, 5, |w| {
        !w.is_empty() && w.len() % 2 == 0 && w.chunks(2).all(|f| sat(&f[0], A) && sat(&f[1], B))
    });
}

#[test]
fn unbounded_repetition_admits_empty_factors() {
    // One empty factor is a decomposition of the empty word.
    check(&repeat(Seq::Empty), 2, 4, <[_]>::is_empty);
    check(&repeat(or(Seq::Empty, prop(A))), 2, 5, |w| {
        w.iter().all(|l| sat(l, A))
    });
}

#[test]
fn a_subword_is_judged_as_a_word_of_its_own() {
    let sequences = [
        prop(A),
        concat(prop(A), prop(B)),
        fusion(concat(prop(A), prop(B)), concat(prop(B), prop(A))),
        intersect(repeat(prop(A)), concat(constant(true), constant(true))),
        first_match(or(prop(A), concat(prop(A), prop(B)))),
        first_match(first_match(repeat(prop(A)))),
        repeat(or(Seq::Empty, concat(prop(A), prop(B)))),
    ];
    for w in words(2, 4) {
        for r in &sequences {
            let whole = tight(&w, r);
            for i in 0..=w.len() {
                for j in i..=w.len() {
                    let alone = tight(&w[i..j], r).holds(0, j - i);
                    assert_eq!(whole.holds(i, j), alone, "{r:?} on {w:?}[{i}..{j}]");
                }
            }
        }
    }
}
