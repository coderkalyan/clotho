// SPDX-License-Identifier: MIT

//! Neutral satisfaction against F.5.3.1. Each expected set of words is worked
//! out from the rule it cites and stated as a plain predicate on the letters,
//! then checked on every nonempty word up to a length: alone, followed by
//! ⊤^ω, and followed by ⊥^ω.

mod common;

use std::iter::repeat_n;
use std::ops::Range;

use common::{A, B, Bits, concat, constant, first_match, fusion, has, intersect, or, prop, repeat};
use common::{sat, words};
use sva_model::Letter::{Bottom, Top};
use sva_model::{Antecedent, Bool, Letter, Prop, Property, Seq, SeqProperty, Tail};
use sva_model::{TopLevel, Word, disabled, neutral, passes, tight};

type W = Word<Bits>;

/// Every nonempty word of at most `max_len` letters before the tail, if any.
fn all_words(props: u32, max_len: usize) -> Vec<W> {
    let tails = [None, Some(Tail::Top), Some(Tail::Bottom)];
    words(props, max_len)
        .into_iter()
        .flat_map(|letters| {
            tails.map(|tail| Word {
                letters: letters.clone(),
                tail,
            })
        })
        .filter(|w| !ended(w, 0))
        .collect()
}

/// `p` is satisfied by exactly the words `expected` accepts.
fn check(p: &Property, max_len: usize, expected: impl Fn(&W) -> bool) {
    for w in all_words(2, max_len) {
        assert_eq!(neutral(&w, p), expected(&w), "{p:?} on {w:?}");
    }
}

/// w^i, if |w| > i.
fn at(w: &W, i: usize) -> Option<Letter<Bits>> {
    let tail = w
        .tail
        .map(|tail| if tail == Tail::Top { Top } else { Bottom });
    w.letters.get(i).copied().or(tail)
}

/// |w| <= i.
fn ended(w: &W, i: usize) -> bool {
    at(w, i).is_none()
}

/// |w| > i and w^i satisfies the proposition.
fn sat_at(w: &W, i: usize, prop: Prop) -> bool {
    at(w, i).is_some_and(|letter| sat(&letter, prop))
}

/// |w| > i and letter i of w̄ satisfies the proposition.
fn dual_sat_at(w: &W, i: usize, prop: Prop) -> bool {
    at(w, i).is_some_and(|letter| letter == Bottom || has(&letter, prop))
}

/// The indices 0 <= i < |w|. A tail has one letter, so one index into it
/// speaks for the rest.
fn indices(w: &W) -> Range<usize> {
    0..w.letters.len() + usize::from(w.tail.is_some())
}

fn strong(r: Seq) -> Property {
    Property::Strong(SeqProperty::new(r).expect("F.3.2 allows the sequence"))
}

fn weak(r: Seq) -> Property {
    Property::Weak(SeqProperty::new(r).expect("F.3.2 allows the sequence"))
}

fn not(p: Property) -> Property {
    Property::Not(Box::new(p))
}

fn implies(r: Seq, p: Property) -> Property {
    let r = Antecedent::new(r).expect("F.3.2 allows the sequence");
    Property::Implication(r, Box::new(p))
}

fn nexttime(p: Property) -> Property {
    Property::Nexttime(Box::new(p))
}

fn until(p1: Property, p2: Property) -> Property {
    Property::Until(Box::new(p1), Box::new(p2))
}

fn accept_on(b: Prop, p: Property) -> Property {
    Property::AcceptOn(Bool::Prop(b), Box::new(p))
}

/// `a ##1 b`
fn a_then_b() -> Seq {
    concat(prop(A), prop(B))
}

/// A sequence whose shortest matches are six letters long: twos and threes of
/// `1`, intersected.
fn six() -> Seq {
    let t = || constant(true);
    intersect(
        repeat(concat(t(), t())),
        repeat(concat(t(), concat(t(), t()))),
    )
}

#[test]
fn strong_needs_a_prefix_that_matches() {
    check(&strong(a_then_b()), 4, |w| {
        sat_at(w, 0, A) && sat_at(w, 1, B)
    });
}

#[test]
fn weak_needs_every_prefix_to_extend_to_a_match() {
    // w^{0,j}⊤^ω has a prefix that matches unless one of the letters of
    // w^{0,j} already rules the match out.
    check(&weak(a_then_b()), 4, |w| {
        sat_at(w, 0, A) && (ended(w, 1) || sat_at(w, 1, B))
    });
}

#[test]
fn weak_over_matches_of_any_length() {
    // a[*1:$] ##1 b. A prefix whose letters all satisfy a extends to a match.
    // Once a letter does not, a match has to have ended already: a letter
    // after the first, no later than that one, satisfies b.
    check(
        &weak(concat(repeat(prop(A)), prop(B))),
        4,
        |w| match indices(w).find(|&i| !sat_at(w, i, A)) {
            None => true,
            Some(first) => (1..=first).any(|i| sat_at(w, i, B)),
        },
    );
}

#[test]
fn a_finite_word_holds_strongly_holds_is_pending_or_fails() {
    // F.5.3.2: w ⊨⁺ P iff w⊥^ω ⊨ P, and w ⊨⁻ P iff w⊤^ω ⊨ P. Listed as
    // [w ⊨⁺ P, w ⊨ P, w ⊨⁻ P].
    const HOLDS_STRONGLY: [bool; 3] = [true, true, true];
    const HOLDS: [bool; 3] = [false, true, true];
    const PENDING: [bool; 3] = [false, false, true];
    const FAILS: [bool; 3] = [false, false, false];

    let answers = |letters: &[Letter<Bits>], p: &Property| {
        [Some(Tail::Bottom), None, Some(Tail::Top)].map(|tail| {
            neutral(
                &Word {
                    letters: letters.to_vec(),
                    tail,
                },
                p,
            )
        })
    };
    let a = Letter::Valuation(Bits(0b01));
    let b = Letter::Valuation(Bits(0b10));
    let (strong, weak) = (strong(a_then_b()), weak(a_then_b()));

    // 16.12.2: strong(R) wants a match, and weak(R) wants no prefix that
    // shows there cannot be one. A word that ends first leaves the one
    // pending and the other holding.
    // The empty word has no neutral satisfaction (F.5.3.1), only the other
    // two.
    for p in [&strong, &weak] {
        let empty = |tail| Word {
            letters: Vec::<Letter<Bits>>::new(),
            tail: Some(tail),
        };
        assert!(neutral(&empty(Tail::Top), p));
        assert!(!neutral(&empty(Tail::Bottom), p));
    }
    assert_eq!(answers(&[a], &strong), PENDING);
    assert_eq!(answers(&[a], &weak), HOLDS);

    assert_eq!(answers(&[a, b], &strong), HOLDS_STRONGLY);
    assert_eq!(answers(&[a, b], &weak), HOLDS_STRONGLY);
    assert_eq!(answers(&[a, b, a], &strong), HOLDS_STRONGLY);

    assert_eq!(answers(&[b], &strong), FAILS);
    assert_eq!(answers(&[b], &weak), FAILS);
    assert_eq!(answers(&[a, a], &strong), FAILS);
    assert_eq!(answers(&[a, a], &weak), FAILS);
}

#[test]
fn not_reads_its_operand_in_the_dual_word() {
    check(&not(strong(a_then_b())), 4, |w| {
        !(dual_sat_at(w, 0, A) && dual_sat_at(w, 1, B))
    });
}

#[test]
fn not_of_a_boolean_is_the_negated_boolean() {
    // The remark that closes F.5.3.1: because w is nonempty, w ⊨ not b iff
    // w ⊨ !b.
    let booleans = [
        Bool::Prop(A),
        Bool::And(Box::new(Bool::Prop(A)), Box::new(Bool::Prop(B))),
        Bool::Const(true),
    ];
    for b in booleans {
        let negated = Bool::Not(Box::new(b.clone()));
        for form in [strong, weak] {
            let not_b = not(form(Seq::Bool(b.clone())));
            let negated = form(Seq::Bool(negated.clone()));
            for w in &all_words(2, 3) {
                assert_eq!(neutral(w, &not_b), neutral(w, &negated), "{b:?} on {w:?}");
            }
        }
    }
}

#[test]
fn or_and_and_combine_their_operands_on_one_word() {
    let p1 = || strong(prop(A));
    let p2 = || nexttime(strong(prop(B)));
    let or = Property::Or(Box::new(p1()), Box::new(p2()));
    let and = Property::And(Box::new(p1()), Box::new(p2()));
    check(&or, 4, |w| {
        sat_at(w, 0, A) || ended(w, 1) || sat_at(w, 1, B)
    });
    check(&and, 4, |w| {
        sat_at(w, 0, A) && (ended(w, 1) || sat_at(w, 1, B))
    });
}

#[test]
fn implication_checks_the_consequent_at_the_end_of_every_match() {
    // a[*1:$] |-> strong(b). The antecedent is read in w̄ and matches each
    // prefix whose letters satisfy a there. The consequent is read in w.
    check(&implies(repeat(prop(A)), strong(prop(B))), 4, |w| {
        indices(w).all(|j| !(0..=j).all(|i| dual_sat_at(w, i, A)) || sat_at(w, j, B))
    });
}

#[test]
fn implication_starts_the_consequent_on_the_last_letter_of_the_match() {
    // (a ##1 b) |-> strong(b ##1 a): the match ends on letter 1, where the
    // consequent begins.
    let p = implies(a_then_b(), strong(concat(prop(B), prop(A))));
    check(&p, 4, |w| {
        !(dual_sat_at(w, 0, A) && dual_sat_at(w, 1, B)) || (sat_at(w, 1, B) && sat_at(w, 2, A))
    });
}

#[test]
fn nexttime_holds_with_no_next_letter_and_otherwise_drops_a_letter() {
    // 16.12.10. The operands differ on the empty word, and none is asked
    // about it.
    check(&nexttime(strong(prop(A))), 4, |w| {
        ended(w, 1) || sat_at(w, 1, A)
    });
    check(&nexttime(weak(prop(A))), 4, |w| {
        ended(w, 1) || sat_at(w, 1, A)
    });
    check(&nexttime(not(weak(prop(A)))), 4, |w| {
        ended(w, 1) || !dual_sat_at(w, 1, A)
    });
    // s_nexttime P is not nexttime not P (F.3.4), false with no next letter.
    let s_nexttime = |p| not(nexttime(not(p)));
    check(&s_nexttime(weak(prop(A))), 4, |w| sat_at(w, 1, A));
    check(&s_nexttime(not(strong(prop(A)))), 4, |w| {
        !ended(w, 1) && !dual_sat_at(w, 1, A)
    });
}

#[test]
fn until_holds_up_to_its_second_operand_or_to_the_end() {
    // strong(a) until strong(b), each read on the first letter of a suffix.
    check(&until(strong(prop(A)), strong(prop(B))), 4, |w| {
        indices(w).any(|j| sat_at(w, j, B) && (0..j).all(|i| sat_at(w, i, A)))
            || indices(w).all(|i| sat_at(w, i, A))
    });
}

#[test]
fn accept_on_holds_if_its_condition_comes_before_the_operand_fails() {
    // accept_on (b) strong(a ##1 a). The operand holds, or b holds on letter
    // 0, or on letter 1 after an a: w^{0,i-1}⊤^ω ⊨ strong(a ##1 a) iff no
    // letter before i rules the match out.
    check(&accept_on(B, strong(concat(prop(A), prop(A)))), 4, |w| {
        sat_at(w, 0, B) || (sat_at(w, 0, A) && (sat_at(w, 1, A) || sat_at(w, 1, B)))
    });
}

#[test]
fn disable_iff_cuts_the_word_at_the_first_letter_that_satisfies_it() {
    // disable iff (b) strong(a ##1 a), with i the least index such that
    // w^i ⊨ b. w^{0,i-1}⊥^ω ⊨ P iff the match is complete before i, and
    // w^{0,i-1}⊤^ω ⊨ P iff no letter before i rules it out.
    let t = TopLevel::DisableIff(Bool::Prop(B), strong(concat(prop(A), prop(A))));
    for w in all_words(2, 4) {
        let matched = sat_at(&w, 0, A) && sat_at(&w, 1, A);
        let (pass, disable) = match indices(&w).find(|&i| sat_at(&w, i, B)) {
            None => (matched, false),
            Some(0) => (false, true),
            Some(1) => (false, sat_at(&w, 0, A)),
            Some(_) => (matched, false),
        };
        assert_eq!(passes(&w, &t), pass, "{w:?}");
        assert_eq!(disabled(&w, &t), disable, "{w:?}");
    }
}

#[test]
fn operands_that_look_past_one_letter_are_read_as_the_rule_says() {
    const NONE: Letter<Bits> = Letter::Valuation(Bits(0b00));
    const JUST_A: Letter<Bits> = Letter::Valuation(Bits(0b01));
    const JUST_B: Letter<Bits> = Letter::Valuation(Bits(0b10));
    const BOTH: Letter<Bits> = Letter::Valuation(Bits(0b11));
    let aa = || concat(prop(A), prop(A));
    let a_then_0 = || concat(prop(A), constant(false));

    let cases: [(Property, &[Letter<Bits>], bool); 10] = [
        // a[*0:1] |-> strong(b). The rule asks about w^{0,j}, which has a
        // letter, so the empty match asks for nothing.
        (
            implies(or(Seq::Empty, prop(A)), strong(prop(B))),
            &[NONE],
            true,
        ),
        // 16.12.3. `not` exchanges the letters of w. The ⊤^ω that `weak` puts
        // after them stays ⊤^ω.
        (not(weak(a_then_b())), &[JUST_A], false),
        // reject_on (b) weak(a ##1 a) (F.3.4.3.7). The same for `accept_on`:
        // the operand fails on a⊥^ω, so it is rejected.
        (not(accept_on(B, not(weak(aa())))), &[JUST_A, BOTH], false),
        // Under `not`, `|->` reads its antecedent in the dual of the dual
        // word, and `until` reads its operands in the dual word.
        (not(implies(prop(A), not(strong(prop(B))))), &[Top], true),
        (
            not(until(strong(prop(A)), strong(prop(B)))),
            &[Bottom],
            false,
        ),
        // P1 is asked of w^{i..}, which goes on past the letter where P2
        // holds.
        (
            until(strong(aa()), strong(prop(B))),
            &[JUST_A, JUST_B],
            false,
        ),
        // ⊤ satisfies 0, so nothing rules the match out until a letter of w
        // has to satisfy it.
        (weak(a_then_0()), &[JUST_A], true),
        (weak(a_then_0()), &[JUST_A, JUST_A], false),
        (accept_on(B, strong(a_then_0())), &[JUST_A, JUST_B], true),
        // Letters before the word `accept_on` is asked about do not count.
        (
            nexttime(accept_on(B, strong(prop(A)))),
            &[JUST_B, NONE],
            false,
        ),
    ];
    for (p, letters, expected) in cases {
        let w = Word {
            letters: letters.to_vec(),
            tail: None,
        };
        assert_eq!(neutral(&w, &p), expected, "{p:?} on {w:?}");
    }

    // disable iff (b) weak(a ##1 a) on {a}{b}: a⊤^ω satisfies the operand and
    // a⊥^ω does not, although the finite word {a} does.
    let t = TopLevel::DisableIff(Bool::Prop(B), weak(aa()));
    let w = Word {
        letters: vec![JUST_A, JUST_B],
        tail: None,
    };
    assert!(!passes(&w, &t));
    assert!(disabled(&w, &t));
}

#[test]
fn a_property_without_disable_iff_is_never_disabled() {
    let t = TopLevel::Plain(strong(prop(A)));
    for w in all_words(1, 2) {
        assert_eq!(passes(&w, &t), sat_at(&w, 0, A), "{w:?}");
        assert!(!disabled(&w, &t), "{w:?}");
    }
}

#[test]
#[should_panic(expected = "on the empty word")]
fn disabled_has_no_answer_on_the_empty_word() {
    let w = W {
        letters: vec![],
        tail: None,
    };
    let _ = disabled(&w, &TopLevel::Plain(strong(prop(A))));
}

#[test]
fn a_top_level_property_never_both_passes_and_is_disabled() {
    // F.5.3.1: "It can be proved that T cannot both pass and be disabled on
    // w."
    let properties = [
        weak(concat(prop(A), prop(A))),
        not(strong(concat(prop(A), prop(A)))),
        implies(prop(A), nexttime(strong(prop(A)))),
        until(strong(prop(A)), not(weak(prop(A)))),
        accept_on(A, strong(concat(constant(true), prop(A)))),
    ];
    for p in properties {
        for t in [
            TopLevel::DisableIff(Bool::Prop(B), p.clone()),
            TopLevel::Plain(p),
        ] {
            for w in all_words(2, 3) {
                assert!(!(passes(&w, &t) && disabled(&w, &t)), "{t:?} on {w:?}");
            }
        }
    }
}

#[test]
fn a_match_can_end_far_into_a_tail_of_top() {
    // ⊤ satisfies `1` and so does every letter of 2^P, so a word followed by
    // ⊤^ω has a prefix of six letters to match unless one of them is ⊥.
    // Followed by anything else it needs six letters of its own.
    for w in all_words(1, 3) {
        let expected = w.tail == Some(Tail::Top) && !w.letters.contains(&Bottom);
        assert_eq!(neutral(&w, &strong(six())), expected, "{w:?}");
    }
}

#[test]
fn strong_before_a_tail_of_top_finds_every_match_a_long_prefix_has() {
    let t = || constant(true);
    let threes = || repeat(concat(t(), concat(t(), t())));
    let sequences = [
        six(),
        intersect(
            repeat(concat(prop(A), t())),
            repeat(concat(t(), concat(t(), prop(B)))),
        ),
        intersect(or(concat(t(), t()), concat(threes(), threes())), threes()),
        first_match(concat(repeat(prop(A)), prop(B))),
        concat(first_match(repeat(concat(t(), t()))), threes()),
        fusion(repeat(concat(prop(A), t())), threes()),
    ];
    for r in sequences {
        for letters in words(2, 2) {
            let long: Vec<_> = letters.iter().copied().chain(repeat_n(Top, 40)).collect();
            let spans = tight(&long, &r);
            let expected = (1..=long.len()).any(|j| spans.holds(0, j));
            let w = Word {
                letters,
                tail: Some(Tail::Top),
            };
            assert_eq!(neutral(&w, &strong(r.clone())), expected, "{r:?} on {w:?}");
        }
    }
}

#[test]
fn a_property_takes_only_sequences_that_match_a_nonempty_word() {
    // F.3.2: every sequence in a property is nondegenerate, and the operand
    // of strong or weak is not tightly satisfied by the empty word.
    let a = || prop(A);
    // a[*0:2], which admits an empty match and two nonempty ones (16.12.22).
    let up_to_two = || or(Seq::Empty, or(a(), concat(a(), a())));
    // (1'b1) intersect (1'b1 ##1 1'b1), which can never be matched (16.12.22).
    let never = || intersect(constant(true), concat(constant(true), constant(true)));

    assert!(SeqProperty::new(a()).is_some());
    assert!(SeqProperty::new(up_to_two()).is_none());
    assert!(SeqProperty::new(never()).is_none());

    assert!(Antecedent::new(up_to_two()).is_some());
    assert!(Antecedent::new(never()).is_none());
    assert!(Antecedent::new(Seq::Empty).is_none());
}

#[test]
fn writing_out_letters_of_the_tail_changes_no_answer() {
    let aa = || concat(prop(A), prop(A));
    let a_until_b = || concat(repeat(prop(A)), prop(B));
    let properties = [
        strong(a_then_b()),
        strong(six()),
        weak(six()),
        weak(a_until_b()),
        strong(first_match(a_until_b())),
        implies(repeat(prop(A)), strong(prop(B))),
        implies(six(), weak(a_then_b())),
        implies(first_match(a_until_b()), nexttime(strong(prop(A)))),
        not(weak(a_until_b())),
        Property::Or(Box::new(strong(aa())), Box::new(weak(a_then_b()))),
        Property::And(Box::new(weak(aa())), Box::new(strong(a_until_b()))),
        nexttime(nexttime(weak(prop(A)))),
        until(strong(aa()), weak(prop(B))),
        accept_on(B, strong(aa())),
        not(accept_on(A, not(implies(prop(B), strong(six()))))),
    ];
    let words = all_words(2, 3);
    for p in properties {
        for t in [
            TopLevel::DisableIff(Bool::Prop(B), p.clone()),
            TopLevel::Plain(p),
        ] {
            for w in words.iter().filter(|w| w.tail.is_some()) {
                let tail = at(w, w.letters.len()).expect("the word has a tail");
                let answers = |w: &W| (passes(w, &t), disabled(w, &t));
                let expected = answers(w);
                let mut longer = w.clone();
                for _ in 0..3 {
                    longer.letters.push(tail);
                    assert_eq!(answers(&longer), expected, "{t:?} on {w:?}");
                }
            }
        }
    }
}
