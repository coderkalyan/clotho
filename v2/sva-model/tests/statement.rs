// SPDX-License-Identifier: MIT

//! Assertion statements against 16.14, F.5.3.1 and F.5.3.2.

mod common;

use common::{A, B, Bits, C, concat, constant, fusion, intersect, or, prop, repeat, sat, words};
use sva_model::Letter::{Bottom, Top};
use sva_model::Outcome::{Disabled, Failed, Passed, Unfinished};
use sva_model::Unfinished::{Holds, Pending};
use sva_model::{
    Action, Answer, Antecedent, Assertion, Bool, CoverSequence, Directive, Letter, Matches,
    Outcome, Prop, Property, Seq, SeqProperty, Start, Tail, TopLevel, Word, answer, attempts,
    cover_sequence, passes, satisfied,
};

const ALL: [Directive; 4] = [
    Directive::Assert,
    Directive::Assume,
    Directive::CoverProperty,
    Directive::Restrict,
];

/// The letter of 2^P with the given propositions.
fn v(props: &[Prop]) -> Letter<Bits> {
    Letter::Valuation(Bits(props.iter().fold(0, |bits, p| bits | 1 << p.0)))
}

fn one() -> Bool {
    Bool::Const(true)
}

fn p(prop: Prop) -> Bool {
    Bool::Prop(prop)
}

fn strong(r: Seq) -> Property {
    Property::Strong(SeqProperty::new(r).expect("F.3.2 allows the sequence"))
}

fn weak(r: Seq) -> Property {
    Property::Weak(SeqProperty::new(r).expect("F.3.2 allows the sequence"))
}

fn not(q: Property) -> Property {
    Property::Not(Box::new(q))
}

fn statement(directive: Directive, start: Start, property: TopLevel) -> Assertion {
    Assertion {
        directive,
        start,
        enable: one(),
        property,
    }
}

fn asserted(q: Property) -> Assertion {
    statement(Directive::Assert, Start::Always, TopLevel::Plain(q))
}

fn unless(b: Prop, q: Property) -> Assertion {
    statement(
        Directive::Assert,
        Start::Always,
        TopLevel::DisableIff(p(b), q),
    )
}

fn outcomes(letters: &[Letter<Bits>], a: &Assertion) -> Vec<Outcome> {
    attempts(letters, a).iter().map(|a| a.outcome).collect()
}

/// `a ##1 b`
fn a_then_b() -> Seq {
    concat(prop(A), prop(B))
}

/// `##[1:$] a`: `1[*1:$] ##1 a`, as `s_eventually` needs it (F.3.4).
fn later_a() -> Seq {
    concat(repeat(constant(true)), prop(A))
}

#[test]
fn a_statement_asks_its_property_of_its_attempts() {
    // F.5.3.1: assert, and assume with it, and restrict by F.3.4.1, need
    // every attempt; cover needs one. `always` attempts each i with w^i ⊨ b,
    // `initial` only 0. ⊥ satisfies no b, and ⊤ every one.
    let tails = [None, Some(Tail::Top), Some(Tail::Bottom)];
    for letters in words(2, 3) {
        for tail in tails {
            let w = Word {
                letters: letters.clone(),
                tail,
            };
            let len = letters.len() + usize::from(tail.is_some());
            let letter = |i: usize| {
                letters
                    .get(i)
                    .copied()
                    .unwrap_or(if tail == Some(Tail::Top) { Top } else { Bottom })
            };
            for (start, last) in [(Start::Always, len), (Start::Initial, len.min(1))] {
                let begun: Vec<_> = (0..last).filter(|&i| sat(&letter(i), A)).collect();
                // The property `strong(b)` of the attempt at i: w^i ⊨ b.
                let every = begun.iter().all(|&i| sat(&letter(i), B));
                let some = begun.iter().any(|&i| sat(&letter(i), B));
                for directive in ALL {
                    let a = Assertion {
                        directive,
                        start,
                        enable: p(A),
                        property: TopLevel::Plain(strong(prop(B))),
                    };
                    let expected = if directive == Directive::CoverProperty {
                        some
                    } else {
                        every
                    };
                    assert_eq!(satisfied(&w, &a), expected, "{a:?} on {w:?}");
                }
            }
        }
    }
}

#[test]
fn a_disabled_attempt_satisfies_assert_and_not_cover() {
    // F.5.3.1: assert asks for "w ⊨ T or w ⊨d T", cover for "w ⊨ T".
    let w = Word {
        letters: vec![v(&[A]), v(&[C])],
        tail: None,
    };
    let t = TopLevel::DisableIff(p(C), strong(a_then_b()));
    let on = |directive| satisfied(&w, &statement(directive, Start::Initial, t.clone()));
    assert!(on(Directive::Assert));
    assert!(!on(Directive::CoverProperty));
}

#[test]
fn a_statement_has_the_answers_of_f_5_3_2() {
    let answers = |letters: &[Letter<Bits>], q: Property| {
        answer(
            letters,
            &statement(Directive::Assert, Start::Initial, TopLevel::Plain(q)),
        )
    };
    // 16.12.2: one tick with a leaves `a ##1 b` open.
    assert_eq!(answers(&[v(&[A])], strong(a_then_b())), Answer::Pending);
    assert_eq!(answers(&[v(&[A])], weak(a_then_b())), Answer::Holds);
    assert_eq!(
        answers(&[v(&[A]), v(&[B])], strong(a_then_b())),
        Answer::HoldsStrongly
    );
    assert_eq!(answers(&[v(&[B])], weak(a_then_b())), Answer::Fails);
    // The word may be empty. `always` then has no attempt on w⊥^ω either: ⊥
    // does not satisfy its enabling condition.
    assert_eq!(
        answer::<Bits>(&[], &asserted(strong(a_then_b()))),
        Answer::HoldsStrongly
    );
    // `cover` on no ticks: no attempt passes, on w⊤^ω one does.
    let cover = statement(
        Directive::CoverProperty,
        Start::Always,
        TopLevel::Plain(strong(a_then_b())),
    );
    assert_eq!(answer::<Bits>(&[], &cover), Answer::Pending);
}

#[test]
fn an_attempt_ends_when_no_further_tick_can_change_it() {
    // a, then b with a, then nothing. The attempts of the three ticks.
    let w = [v(&[A]), v(&[B]), v(&[A])];
    assert_eq!(
        outcomes(&w, &asserted(strong(a_then_b()))),
        [Passed { at: 1 }, Failed { at: 1 }, Unfinished(Pending)]
    );
    assert_eq!(
        outcomes(&w, &asserted(weak(a_then_b()))),
        [Passed { at: 1 }, Failed { at: 1 }, Unfinished(Holds)]
    );
    // `not strong(R)` is over when R can no longer match, and fails when it
    // does.
    assert_eq!(
        outcomes(&w, &asserted(not(strong(a_then_b())))),
        [Failed { at: 1 }, Passed { at: 1 }, Unfinished(Holds)]
    );
}

#[test]
fn an_attempt_the_ticks_leave_open_runs_no_action() {
    // `s_eventually a` and `always !a` on ticks without a: 16.12.21 calls them
    // pending and holding, 40.5.2 counts both in progress.
    let w = [v(&[]), v(&[])];
    let eventually = asserted(strong(or(prop(A), later_a())));
    assert_eq!(
        outcomes(&w, &eventually),
        [Unfinished(Pending), Unfinished(Pending)]
    );
    // `always q` is `not (1 until not q)` by F.3.4, here with s_eventually.
    let always_not_a = asserted(not(strong(or(prop(A), later_a()))));
    assert_eq!(
        outcomes(&w, &always_not_a),
        [Unfinished(Holds), Unfinished(Holds)]
    );
}

#[test]
fn an_antecedent_that_can_still_match_leaves_the_attempt_open() {
    // a[*1:$] |-> b, with a and b at every tick: every match so far has its b,
    // and another match may not.
    let r = Antecedent::new(repeat(prop(A))).expect("F.3.2 allows the sequence");
    let q = Property::Implication(r, Box::new(strong(prop(B))));
    let both = v(&[A, B]);
    assert_eq!(
        outcomes(&[both, both], &asserted(q.clone())),
        [Unfinished(Holds), Unfinished(Holds)]
    );
    assert_eq!(
        outcomes(&[both, v(&[B])], &asserted(q)),
        [Passed { at: 1 }, Passed { at: 1 }]
    );
}

#[test]
fn disable_iff_ends_an_open_attempt_and_no_other() {
    let stop = v(&[C]);
    // a then b: passed before the condition; failed before it; open when it
    // comes; and it disables the attempt it begins.
    let w = [v(&[A]), v(&[B]), v(&[A]), stop];
    assert_eq!(
        outcomes(&w, &unless(C, strong(a_then_b()))),
        [
            Passed { at: 1 },
            Failed { at: 1 },
            Disabled { at: 3 },
            Disabled { at: 3 },
        ]
    );
    // Without the condition ever true, the open attempt stays open.
    assert_eq!(
        outcomes(&w[..3], &unless(C, strong(a_then_b()))),
        [Passed { at: 1 }, Failed { at: 1 }, Unfinished(Pending)]
    );
    // It also disables at the tick that would have ended the attempt.
    assert_eq!(
        outcomes(&[v(&[A]), v(&[B, C])], &unless(C, strong(a_then_b()))),
        [Disabled { at: 1 }, Disabled { at: 1 }]
    );
}

#[test]
fn a_procedural_statement_attempts_the_ticks_that_reach_it() {
    let mut a = asserted(strong(prop(B)));
    a.enable = p(A);
    let w = [v(&[]), v(&[A, B]), v(&[B]), v(&[A])];
    let found: Vec<_> = attempts(&w, &a)
        .iter()
        .map(|a| (a.start, a.outcome))
        .collect();
    assert_eq!(found, [(1, Passed { at: 1 }), (3, Failed { at: 3 })]);
    a.start = Start::Initial;
    assert_eq!(attempts(&w, &a), []);
}

#[test]
fn an_attempt_that_has_ended_stays_so_on_any_longer_simulation() {
    // 16.12.21: "the property will hold on any extension of the path", or will
    // not on any. The outcome at the end is also neutral satisfaction on the
    // ticks there are.
    let r = || Antecedent::new(repeat(prop(A))).expect("F.3.2 allows the sequence");
    let properties = [
        strong(a_then_b()),
        weak(concat(repeat(prop(A)), prop(B))),
        not(weak(a_then_b())),
        Property::Implication(r(), Box::new(strong(prop(B)))),
        Property::Nexttime(Box::new(weak(prop(B)))),
        Property::Until(Box::new(weak(prop(A))), Box::new(strong(prop(B)))),
        Property::AcceptOn(p(B), Box::new(strong(a_then_b()))),
    ];
    for q in properties {
        for t in [TopLevel::Plain(q.clone()), TopLevel::DisableIff(p(B), q)] {
            let a = statement(Directive::Assert, Start::Initial, t.clone());
            for w in words(2, 3).into_iter().filter(|w| !w.is_empty()) {
                let before = attempts(&w, &a);
                for next in words(2, 1).into_iter().filter(|w| !w.is_empty()) {
                    let longer = [w.clone(), next].concat();
                    let after = attempts(&longer, &a);
                    for (before, after) in before.iter().zip(&after) {
                        if !matches!(before.outcome, Unfinished(_)) {
                            assert_eq!(before, after, "{t:?} on {longer:?}");
                        }
                    }
                }
                let word = Word {
                    letters: w.clone(),
                    tail: None,
                };
                for attempt in before {
                    let holds = passes(&word, &t);
                    match attempt.outcome {
                        Passed { .. } | Unfinished(Holds) => assert!(holds, "{t:?} on {w:?}"),
                        Failed { .. } | Unfinished(Pending) => {
                            assert!(!holds, "{t:?} on {w:?}");
                        }
                        Disabled { .. } => {}
                    }
                }
            }
        }
    }
}

#[test]
fn each_statement_reports_its_own_actions() {
    // 16.14.1 to 16.14.4. Passed, failed, disabled and unfinished, in order.
    let all = [
        Passed { at: 0 },
        Failed { at: 0 },
        Disabled { at: 0 },
        Unfinished(Holds),
        Unfinished(Pending),
    ];
    let (pass, fail) = (Some(Action::Pass), Some(Action::Fail));
    let reports = |directive: Directive| all.map(|outcome| directive.action(outcome));
    assert_eq!(reports(Directive::Assert), [pass, fail, None, None, None]);
    assert_eq!(reports(Directive::Assume), [pass, fail, None, None, None]);
    assert_eq!(
        reports(Directive::CoverProperty),
        [pass, None, None, None, None]
    );
    assert_eq!(reports(Directive::Restrict), [None; 5]);
}

fn covered(
    letters: &[Letter<Bits>],
    sequence: Seq,
    disable: Option<Prop>,
) -> Vec<Vec<(usize, u64)>> {
    let c = CoverSequence {
        start: Start::Always,
        enable: one(),
        disable: disable.map(p),
        sequence,
    };
    cover_sequence(letters, &c)
        .into_iter()
        .enumerate()
        .map(|(i, Matches { start, ends })| {
            assert_eq!(start, i);
            ends
        })
        .collect()
}

#[test]
fn cover_sequence_counts_every_match_of_an_attempt() {
    // a ##[1:2] b
    let r = or(a_then_b(), concat(prop(A), concat(constant(true), prop(B))));
    let w = [v(&[A]), v(&[B]), v(&[B])];
    assert_eq!(covered(&w, r, None), [vec![(1, 1), (2, 1)], vec![], vec![]]);
}

#[test]
fn matches_that_end_together_are_counted_apart() {
    let all = v(&[A, B]);
    // 16.9.7: "Each match of either te1 or te2 constitutes a match".
    assert_eq!(covered(&[all], or(prop(A), prop(B)), None), [vec![(0, 2)]]);
    // 16.9.6: each pair of matches of `intersect`.
    let two = || or(prop(A), prop(B));
    assert_eq!(
        covered(&[all], intersect(two(), two()), None),
        [vec![(0, 4)]]
    );
    // 16.9.10: `a within 1[*3]` is (1[*0:$] ##1 a ##1 1[*0:$]) intersect
    // 1[*3], a match for each place a fits.
    let any = || or(Seq::Empty, repeat(constant(true)));
    let three = concat(constant(true), concat(constant(true), constant(true)));
    let within = intersect(concat(any(), concat(prop(A), any())), three);
    assert_eq!(covered(&[all, all, all], within, None)[0], [(2, 3)]);
    // Each way to cut three ticks into factors of one or two.
    let factors = repeat(or(prop(A), concat(prop(A), prop(A))));
    assert_eq!(
        covered(&[all, all, all], factors, None)[0],
        [(0, 1), (1, 2), (2, 3)]
    );
    // `##0` joins each match that ends where the next begins.
    let r = fusion(or(prop(A), a_then_b()), prop(B));
    assert_eq!(covered(&[all, all], r, None)[0], [(0, 1), (1, 1)]);
}

#[test]
fn cover_sequence_does_not_count_an_empty_match() {
    // a[*0:1]: the equivalent `|->` of 16.14.3 runs nothing for a match with no
    // end point.
    let r = or(Seq::Empty, prop(A));
    let w = [v(&[A]), v(&[]), v(&[A])];
    assert_eq!(covered(&w, r, None), [vec![(0, 1)], vec![], vec![(2, 1)]]);
}

#[test]
fn an_empty_iteration_adds_no_match() {
    // (a[*0:1])[*1:$], docs/lrm/1014.md: one match ends at each tick, however
    // many empty iterations could stand around the others.
    let r = repeat(or(Seq::Empty, prop(A)));
    let all = v(&[A]);
    assert_eq!(
        covered(&[all, all, all], r, None)[0],
        [(0, 1), (1, 1), (2, 1)]
    );
}

#[test]
fn cover_sequence_counts_the_matches_that_end_before_the_disable_condition() {
    // a ##[1:2] b, disabled by c. The match that ends where c is true is not
    // counted, nor is any later one of that attempt.
    let r = or(a_then_b(), concat(prop(A), concat(constant(true), prop(B))));
    let w = [v(&[A]), v(&[B]), v(&[A, B, C]), v(&[B])];
    assert_eq!(
        covered(&w, r, Some(C)),
        [vec![(1, 1)], vec![], vec![], vec![]]
    );
}
