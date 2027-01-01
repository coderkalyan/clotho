// SPDX-License-Identifier: MIT

//! Unclocked properties without local variables (F.3.2) and their neutral
//! satisfaction (F.5.3.1).
//!
//! The model is not a literal copy of the text in these places.
//!
//! - `nexttime P` holds on a word of one letter. F.5.3.1 prints |w| = 0 as the
//!   condition, and [`neutral`] says at that rule why it is read as |w| ≤ 1.
//! - The only infinite words are a finite word followed by ⊤^ω or ⊥^ω. F.5.3
//!   builds no other from a finite one, and what its rules make of such a word
//!   (w^{i..}, w^{0,i}⊤^ω, w^{0,i}⊥^ω and w̄) is one again.
//! - Where a rule quantifies over 0 ≤ i < |w|, one index stands for the whole
//!   tail, because the rule asks the same of each index there. w^i and w^{i..}
//!   do not depend on it. Of the j in the tail, `until` asks the least of P1
//!   with the first. In `weak` and `accept_on`, w^{0,i}⊤^ω is w itself after
//!   ⊤^ω. After ⊥^ω, `weak` finds no match that reaches a ⊥, and no ⊥
//!   satisfies the b of `accept_on`.
//! - A match is looked for in a prefix of the word. A ⊥ is no part of a match
//!   (see [`tight`]), so only a tail of ⊤ after letters without one adds any,
//!   and `horizon` and `longest` bound how much of it can matter. A search
//!   stops once it has the match the rule asks for. One with no such match
//!   goes to the bound, in time cubic in it: that stays expensive where
//!   `horizon` is large and no operand limits the length of a match, as with
//!   `[*1:$]` on both sides of `intersect`.

use std::ops::Range;

use crate::{
    Bool, Letter, Seq, Spans, Valuation, admits_empty, nondegenerate, satisfies, tight,
    tight_before_top,
};

/// What follows the letters of an infinite word.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Tail {
    /// ⊤^ω
    Top,
    /// ⊥^ω
    Bottom,
}

impl Tail {
    fn letter<Z>(self) -> Letter<Z> {
        match self {
            Self::Top => Letter::Top,
            Self::Bottom => Letter::Bottom,
        }
    }

    fn dual(self) -> Self {
        match self {
            Self::Top => Self::Bottom,
            Self::Bottom => Self::Top,
        }
    }
}

/// A word over Σ (F.5): finite, or a finite word followed by ⊤^ω or ⊥^ω.
#[derive(Clone, Debug)]
pub struct Word<Z> {
    /// The letters before the tail, or all of them.
    pub letters: Vec<Letter<Z>>,
    /// `None` for a finite word.
    pub tail: Option<Tail>,
}

impl<Z: Clone> Word<Z> {
    /// |w| = 0.
    fn is_empty(&self) -> bool {
        self.letters.is_empty() && self.tail.is_none()
    }

    /// |w| > 1.
    fn has_next(&self) -> bool {
        self.letters.len() > 1 || self.tail.is_some()
    }

    /// The indices 0 ≤ i < |w| that a rule quantifying over them has to try.
    /// In an infinite word the last one stands for every index in the tail,
    /// where neither w^i nor w^{i..} depends on i.
    pub(crate) fn indices(&self) -> Range<usize> {
        0..self.letters.len() + usize::from(self.tail.is_some())
    }

    /// w^i.
    pub(crate) fn letter(&self, i: usize) -> Letter<Z> {
        self.letters.get(i).cloned().unwrap_or_else(|| {
            self.tail
                .unwrap_or_else(|| panic!("letter {i} of a word of {} letters", self.letters.len()))
                .letter()
        })
    }

    /// w^{i..}.
    pub(crate) fn suffix(&self, i: usize) -> Self {
        Self {
            letters: self.letters.iter().skip(i).cloned().collect(),
            tail: self.tail,
        }
    }

    /// w^{0,i-1} followed by ⊤^ω or ⊥^ω.
    fn cut(&self, i: usize, tail: Tail) -> Self {
        Self {
            letters: (0..i).map(|i| self.letter(i)).collect(),
            tail: Some(tail),
        }
    }

    /// w̄: `w` with ⊤ and ⊥ interchanged (F.5).
    fn dual(&self) -> Self {
        Self {
            letters: self.letters.iter().map(Letter::dual).collect(),
            tail: self.tail.map(Tail::dual),
        }
    }
}

/// A sequence that F.3.2 allows as the operand of `strong` or `weak`:
/// nondegenerate, and not tightly satisfied by the empty word.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub struct SeqProperty(Seq);

impl SeqProperty {
    /// `None` if F.3.2 does not allow `r` there.
    #[must_use]
    pub fn new(r: Seq) -> Option<Self> {
        (!admits_empty(&r) && nondegenerate(&r)).then_some(Self(r))
    }
}

/// A sequence that F.3.2 allows before `|->`: a nondegenerate one.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub struct Antecedent(Seq);

impl Antecedent {
    /// `None` if F.3.2 does not allow `r` there.
    #[must_use]
    pub fn new(r: Seq) -> Option<Self> {
        nondegenerate(&r).then_some(Self(r))
    }
}

/// An unclocked property without local variables: the `P` of F.3.2. The
/// parenthesis form is the tree itself.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub enum Property {
    /// `strong ( R )`
    Strong(SeqProperty),
    /// `weak ( R )`
    Weak(SeqProperty),
    /// `not P`
    Not(Box<Self>),
    /// `( P or P )`
    Or(Box<Self>, Box<Self>),
    /// `( P and P )`
    And(Box<Self>, Box<Self>),
    /// `( R |-> P )`
    Implication(Antecedent, Box<Self>),
    /// `nexttime P`
    Nexttime(Box<Self>),
    /// `( P until P )`
    Until(Box<Self>, Box<Self>),
    /// `accept_on ( b ) P`
    AcceptOn(Bool, Box<Self>),
}

/// An unclocked top-level property: the `T` of F.3.2.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub enum TopLevel {
    /// `P`
    Plain(Property),
    /// `disable iff ( b ) P`
    DisableIff(Bool, Property),
}

/// Neutral satisfaction of a property (F.5.3.1): w ⊨ P.
///
/// Weak and strong satisfaction by a finite word (F.5.3.2) are neutral
/// satisfaction by that word followed by ⊤^ω and by ⊥^ω.
///
/// `w` is nonempty: F.5.3.1 gives a property no meaning on the empty word, and
/// this panics on one.
#[must_use]
pub fn neutral<Z: Valuation + Clone>(w: &Word<Z>, p: &Property) -> bool {
    assert!(!w.is_empty(), "{p:?} on the empty word");
    match p {
        // w̄ ⊭ P.
        Property::Not(p) => !neutral(&w.dual(), p),
        // There exists 0 ≤ j < |w| so that w^{0,j} ⊨ R tightly.
        Property::Strong(r) => strong(w, &r.0),
        // For every 0 ≤ j < |w|, w^{0,j}⊤^ω ⊨ strong(R).
        Property::Weak(r) => w.indices().all(|j| strong(&w.cut(j + 1, Tail::Top), &r.0)),
        // For every 0 ≤ j < |w| so that w̄^{0,j} ⊨ R tightly, w^{j..} ⊨ P.
        Property::Implication(r, p) => ends(&w.dual(), &r.0)
            .into_iter()
            .all(|j| neutral(&w.suffix(j), p)),
        Property::Or(p1, p2) => neutral(w, p1) || neutral(w, p2),
        Property::And(p1, p2) => neutral(w, p1) && neutral(w, p2),
        // |w| ≤ 1 or w^{1..} ⊨ P. F.5.3.1 prints |w| = 0, which asks for P on
        // the empty word, outside its own domain. 16.12.10 and the rewrite of
        // F.5.1.2 make `nexttime P` true when there is no further tick.
        Property::Nexttime(p) => !w.has_next() || neutral(&w.suffix(1), p),
        // P2 from some j and P1 from every i < j, or P1 from every i.
        Property::Until(p1, p2) => {
            let p1_from = |i| neutral(&w.suffix(i), p1);
            w.indices()
                .any(|j| neutral(&w.suffix(j), p2) && (0..j).all(p1_from))
                || w.indices().all(p1_from)
        }
        // w ⊨ P, or for some 0 ≤ i < |w|, w^i ⊨ b and w^{0,i-1}⊤^ω ⊨ P.
        Property::AcceptOn(b, p) => {
            neutral(w, p)
                || w.indices()
                    .any(|i| satisfies(&w.letter(i), b) && neutral(&w.cut(i, Tail::Top), p))
        }
    }
}

/// Tight satisfaction over as much of `w` as it takes to see a match of `from`
/// letters or more, if a prefix of `w` is one. `from` is at most one more than
/// the letters before the tail.
fn spans<Z: Valuation + Clone>(w: &Word<Z>, r: &Seq, from: usize) -> Spans {
    match w.tail {
        Some(Tail::Top) => tight_before_top(&w.letters, r, from),
        Some(Tail::Bottom) | None => tight(&w.letters, r),
    }
}

/// w ⊨ strong(R).
fn strong<Z: Valuation + Clone>(w: &Word<Z>, r: &Seq) -> bool {
    spans(w, r, 1).has_prefix_from(1)
}

/// The j for which w^{0,j} tightly satisfies R. All those in the tail are
/// given as one, the first index there.
fn ends<Z: Valuation + Clone>(w: &Word<Z>, r: &Seq) -> Vec<usize> {
    let tail = w.letters.len();
    let spans = spans(w, r, tail + 1);
    let mut ends: Vec<usize> = (0..spans.len)
        .filter(|&j| spans.holds(0, j + 1))
        .map(|j| j.min(tail))
        .collect();
    ends.dedup();
    ends
}

/// w ⊨ T (F.5.3.1): `t` passes on `w`.
#[must_use]
pub fn passes<Z: Valuation + Clone>(w: &Word<Z>, t: &TopLevel) -> bool {
    match t {
        TopLevel::Plain(p) => neutral(w, p),
        // Either w ⊨ P and no letter of w satisfies b, or some letter does
        // and w^{0,i-1}⊥^ω ⊨ P for i the least index such that w^i ⊨ b.
        TopLevel::DisableIff(b, p) => match first_satisfying(w, b) {
            None => neutral(w, p),
            Some(i) => neutral(&w.cut(i, Tail::Bottom), p),
        },
    }
}

/// `t` is disabled on `w` (F.5.3.1). It fails on `w` if it neither passes nor
/// is disabled. Panics on the empty word, as [`neutral`] does.
#[must_use]
pub fn disabled<Z: Valuation + Clone>(w: &Word<Z>, t: &TopLevel) -> bool {
    assert!(!w.is_empty(), "{t:?} on the empty word");
    match t {
        TopLevel::Plain(_) => false,
        // Some letter of w satisfies b, and both w^{0,i-1}⊤^ω ⊨ P and
        // w^{0,i-1}⊥^ω ⊭ P for i the least index such that w^i ⊨ b.
        TopLevel::DisableIff(b, p) => first_satisfying(w, b).is_some_and(|i| {
            neutral(&w.cut(i, Tail::Top), p) && !neutral(&w.cut(i, Tail::Bottom), p)
        }),
    }
}

/// The least i such that w^i ⊨ b.
fn first_satisfying<Z: Valuation + Clone>(w: &Word<Z>, b: &Bool) -> Option<usize> {
    w.indices().find(|&i| satisfies(&w.letter(i), b))
}
