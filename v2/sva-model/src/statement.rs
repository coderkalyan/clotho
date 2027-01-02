// SPDX-License-Identifier: MIT

//! Concurrent assertion statements (16.14): what one says of a word (F.5.3.1,
//! F.5.3.2), and what it reports over a finite number of ticks.
//!
//! The words here are unclocked, as in the rest of the model, so a letter is a
//! tick of the one clock of the statement. A condition of `disable iff` that
//! holds only between two ticks therefore cannot be written.
//!
//! A report is not a question of neutral satisfaction alone. An attempt is
//! over at the first tick after which no further tick can change its result:
//! it then holds strongly, fails or is disabled. An attempt that the ticks
//! leave open runs no action and counts neither as a success nor as a failure,
//! even one that holds on the word there is: no clause makes the end of the
//! simulation conclude an attempt, and 40.5.2 counts such attempts as in
//! progress (`docs/LRM_NOTES.md`, note 169).

use crate::{
    Bool, Letter, Seq, Tail, TopLevel, Valuation, Word, disabled, passes, satisfies, tight,
};

/// Which statement it is. `cover sequence` is a [`CoverSequence`], as its
/// operand is a sequence and it counts matches rather than attempts.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Directive {
    /// `assert property`
    Assert,
    /// `assume property`, which simulation checks as `assert property`
    /// (16.14.2).
    Assume,
    /// `cover property`
    CoverProperty,
    /// `restrict property`: `assume property` to F.3.4.1, and not checked in
    /// simulation (16.14.4).
    Restrict,
}

/// Where attempts begin (F.3.2, 16.14.5).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Start {
    /// `initial`: at the first tick only.
    Initial,
    /// `always`, which every statement outside procedural code is: at every
    /// tick.
    Always,
}

impl Start {
    /// The i at which an attempt on `w` begins: those the statement's form
    /// allows, where w^i ⊨ `enable`. `enable` is the b of F.5.3.1, what has
    /// to be true for a procedural statement to be reached; it is `1` for a
    /// statement outside procedural code.
    fn attempts<Z: Valuation + Clone>(self, w: &Word<Z>, enable: &Bool) -> Vec<usize> {
        let indices = match self {
            Self::Initial => 0..w.indices().end.min(1),
            Self::Always => w.indices(),
        };
        indices
            .filter(|&i| satisfies(&w.letter(i), enable))
            .collect()
    }
}

/// A statement over a property.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub struct Assertion {
    /// Which statement it is.
    pub directive: Directive,
    /// Where attempts begin.
    pub start: Start,
    /// See [`Start`].
    pub enable: Bool,
    /// Its `property_spec`.
    pub property: TopLevel,
}

/// Neutral satisfaction of an assertion statement (F.5.3.1): w, b ⊨ A.
///
/// An attempt at i reads w^{i..}. `assert`, `assume` and `restrict` are
/// satisfied if every attempt passes or is disabled; `cover` if some attempt
/// passes. `w` may be the empty word, which has no attempts.
#[must_use]
pub fn satisfied<Z: Valuation + Clone>(w: &Word<Z>, a: &Assertion) -> bool {
    let mut attempts = a.start.attempts(w, &a.enable).into_iter();
    match a.directive {
        Directive::Assert | Directive::Assume | Directive::Restrict => attempts.all(|i| {
            let w = w.suffix(i);
            passes(&w, &a.property) || disabled(&w, &a.property)
        }),
        Directive::CoverProperty => attempts.any(|i| passes(&w.suffix(i), &a.property)),
    }
}

/// What F.5.3.2 has a tool answer about a finite word.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Answer {
    /// w ⊨⁺ A.
    HoldsStrongly,
    /// w ⊨ A but not w ⊨⁺ A.
    Holds,
    /// w ⊨⁻ A but not w ⊨ A.
    Pending,
    /// Not w ⊨⁻ A.
    Fails,
}

/// The answer for the statement on the finite word `letters`: w ⊨⁻ A iff
/// w⊤^ω ⊨ A, and w ⊨⁺ A iff w⊥^ω ⊨ A.
#[must_use]
pub fn answer<Z: Valuation + Clone>(letters: &[Letter<Z>], a: &Assertion) -> Answer {
    let on = |tail| {
        satisfied(
            &Word {
                letters: letters.to_vec(),
                tail,
            },
            a,
        )
    };
    if on(Some(Tail::Bottom)) {
        Answer::HoldsStrongly
    } else if !on(Some(Tail::Top)) {
        Answer::Fails
    } else if on(None) {
        Answer::Holds
    } else {
        Answer::Pending
    }
}

/// What came of one evaluation attempt. `at` is the index of the tick it ended
/// in.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Outcome {
    /// It holds strongly.
    Passed {
        /// The tick.
        at: usize,
    },
    /// It fails.
    Failed {
        /// The tick.
        at: usize,
    },
    /// It is disabled (16.12, F.5.3.1).
    Disabled {
        /// The tick.
        at: usize,
    },
    /// The ticks ran out first.
    Unfinished(Unfinished),
}

/// The F.5.3.2 answer for an attempt that no tick has ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Unfinished {
    /// Holds, but not strongly.
    Holds,
    /// Neither holds nor fails: a strong obligation is outstanding.
    Pending,
}

/// An evaluation attempt.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct Attempt {
    /// The index of the tick it began in.
    pub start: usize,
    /// What came of it.
    pub outcome: Outcome,
}

/// The attempts the statement makes in a simulation whose ticks are `letters`,
/// in the order they begin.
#[must_use]
pub fn attempts<Z: Valuation + Clone>(letters: &[Letter<Z>], a: &Assertion) -> Vec<Attempt> {
    let w = Word {
        letters: letters.to_vec(),
        tail: None,
    };
    a.start
        .attempts(&w, &a.enable)
        .into_iter()
        .map(|start| Attempt {
            start,
            outcome: outcome(&letters[start..], start, &a.property),
        })
        .collect()
}

/// The outcome of the attempt that reads `letters`, the first of which is the
/// tick `start`.
fn outcome<Z: Valuation + Clone>(letters: &[Letter<Z>], start: usize, t: &TopLevel) -> Outcome {
    let mut w = Word {
        letters: Vec::with_capacity(letters.len()),
        tail: None,
    };
    for (k, letter) in letters.iter().enumerate() {
        let at = start + k;
        w.letters.push(letter.clone());
        // Disabled by a letter of w, not only on an extension of it.
        if disabled(&w, t) {
            return Outcome::Disabled { at };
        }
        w.tail = Some(Tail::Bottom);
        if passes(&w, t) {
            return Outcome::Passed { at };
        }
        // After ⊤^ω the condition of `disable iff` holds if it has not yet,
        // and an open attempt counts as disabled there.
        w.tail = Some(Tail::Top);
        if !passes(&w, t) && !disabled(&w, t) {
            return Outcome::Failed { at };
        }
        w.tail = None;
    }
    // There is a letter: an attempt begins at one.
    Outcome::Unfinished(if passes(&w, t) {
        Unfinished::Holds
    } else {
        Unfinished::Pending
    })
}

/// Which statement of an action block runs.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Action {
    /// The pass statement. For `cover property` each one is also a success
    /// counted (16.14.3).
    Pass,
    /// The `else` statement, or `$error` without one.
    Fail,
}

impl Directive {
    /// What an attempt with this outcome reports (16.14.1 to 16.14.4). A
    /// disabled or unfinished attempt reports nothing.
    #[must_use]
    pub fn action(self, outcome: Outcome) -> Option<Action> {
        match (self, outcome) {
            (Self::Restrict, _) | (_, Outcome::Disabled { .. } | Outcome::Unfinished(_)) => None,
            (_, Outcome::Passed { .. }) => Some(Action::Pass),
            (Self::Assert | Self::Assume, Outcome::Failed { .. }) => Some(Action::Fail),
            (Self::CoverProperty, Outcome::Failed { .. }) => None,
        }
    }
}

/// `cover sequence` (16.14.3).
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub struct CoverSequence {
    /// Where attempts begin.
    pub start: Start,
    /// See [`Start`].
    pub enable: Bool,
    /// The condition of `disable iff`, if there is one.
    pub disable: Option<Bool>,
    /// The sequence, which may be degenerate: 16.12.22 does not restrict it
    /// here.
    pub sequence: Seq,
}

/// An evaluation attempt of a `cover sequence`.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub struct Matches {
    /// The index of the tick it began in.
    pub start: usize,
    /// The ticks at which matches end, in order, each with how many do. The
    /// pass statement runs once for each match.
    pub ends: Vec<(usize, u64)>,
}

/// The attempts of the statement in a simulation whose ticks are `letters`.
///
/// 16.14.3 counts what `disable iff ( b ) R |-> (1, increment())` executes: a
/// nonempty match of R, with no letter from its first to its last satisfying
/// b. Nothing is left to report when the ticks run out.
///
/// Panics if as many matches as `u64::MAX` end at one tick.
#[must_use]
pub fn cover_sequence<Z: Valuation + Clone>(
    letters: &[Letter<Z>],
    c: &CoverSequence,
) -> Vec<Matches> {
    let spans = tight(letters, &c.sequence);
    let w = Word {
        letters: letters.to_vec(),
        tail: None,
    };
    c.start
        .attempts(&w, &c.enable)
        .into_iter()
        .map(|start| {
            let before_disabled = letters[start..]
                .iter()
                .take_while(|letter| !c.disable.as_ref().is_some_and(|b| satisfies(letter, b)));
            let ends = before_disabled
                .enumerate()
                .filter_map(|(k, _)| {
                    let at = start + k;
                    let count = spans.count(start, at + 1);
                    assert!(count < u64::MAX, "too many matches to count");
                    (count > 0).then_some((at, count))
                })
                .collect();
            Matches { start, ends }
        })
        .collect()
}
