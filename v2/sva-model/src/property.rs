// SPDX-License-Identifier: MIT

//! Unclocked properties without local variables (F.3.2) and their neutral
//! satisfaction (F.5.3.1).

use std::ops::Range;

use crate::{Bool, Letter, Seq, Valuation, admits_empty, horizon, nondegenerate, satisfies, tight};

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
///
/// F.5.3 builds no other infinite word from a finite one, and what its rules
/// make of a word (w^{i..}, w^{0,i}⊤^ω, w^{0,i}⊥^ω and w̄) is again one of
/// these.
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

    /// The indices 0 ≤ i < |w| that a rule quantifying over them has to try.
    /// In an infinite word the last one stands for every index in the tail,
    /// where neither w^i nor w^{i..} depends on i.
    fn indices(&self) -> Range<usize> {
        0..self.letters.len() + usize::from(self.tail.is_some())
    }

    /// w^i.
    fn letter(&self, i: usize) -> Letter<Z> {
        self.letters.get(i).cloned().unwrap_or_else(|| {
            self.tail
                .unwrap_or_else(|| panic!("letter {i} of a word of {} letters", self.letters.len()))
                .letter()
        })
    }

    /// The first `n` letters, or the whole word if it has fewer.
    fn first(&self, n: usize) -> Vec<Letter<Z>> {
        let n = if self.tail.is_some() {
            n
        } else {
            n.min(self.letters.len())
        };
        (0..n).map(|i| self.letter(i)).collect()
    }

    /// w^{i..}.
    fn suffix(&self, i: usize) -> Self {
        Self {
            letters: self.letters.iter().skip(i).cloned().collect(),
            tail: self.tail,
        }
    }

    /// w^{0,i-1} followed by ⊤^ω or ⊥^ω.
    fn cut(&self, i: usize, tail: Tail) -> Self {
        assert!(self.tail.is_some() || i <= self.letters.len());
        Self {
            letters: self.first(i),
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
/// The annex states the rules for a nonempty `w`, and its rule for `nexttime`
/// applies them to w^{1..}, which is empty when |w| = 1. They are applied to
/// the empty word as they are written.
#[must_use]
pub fn neutral<Z: Valuation + Clone>(w: &Word<Z>, p: &Property) -> bool {
    match p {
        // w̄ ⊭ P.
        Property::Not(p) => !neutral(&w.dual(), p),
        // There exists 0 ≤ j < |w| so that w^{0,j} ⊨ R tightly.
        Property::Strong(r) => strong(w, &r.0),
        // For every 0 ≤ j < |w|, w^{0,j}⊤^ω ⊨ strong(R).
        //
        // For the j in the tail of w that is one question. After ⊤^ω the
        // word asked about is w itself. After ⊥^ω its prefixes that reach a
        // ⊥ are no match (see `horizon`), and the others do not depend on j.
        Property::Weak(r) => w.indices().all(|j| strong(&w.cut(j + 1, Tail::Top), &r.0)),
        // For every 0 ≤ j < |w| so that w̄^{0,j} ⊨ R tightly, w^{j..} ⊨ P.
        Property::Implication(r, p) => ends(&w.dual(), &r.0)
            .into_iter()
            .all(|j| neutral(&w.suffix(j), p)),
        Property::Or(p1, p2) => neutral(w, p1) || neutral(w, p2),
        Property::And(p1, p2) => neutral(w, p1) && neutral(w, p2),
        // |w| = 0 or w^{1..} ⊨ P.
        Property::Nexttime(p) => w.is_empty() || neutral(&w.suffix(1), p),
        // There exists 0 ≤ j < |w| so that w^{j..} ⊨ P2 and for every
        // 0 ≤ i < j, w^{i..} ⊨ P1; or for every 0 ≤ i < |w|, w^{i..} ⊨ P1.
        //
        // Of the j in the tail of w, the first asks the least of P1.
        Property::Until(p1, p2) => {
            let p1_from = |i| neutral(&w.suffix(i), p1);
            w.indices()
                .any(|j| neutral(&w.suffix(j), p2) && (0..j).all(p1_from))
                || w.indices().all(p1_from)
        }
        // w ⊨ P, or for some 0 ≤ i < |w|, w^i ⊨ b and w^{0,i-1}⊤^ω ⊨ P.
        //
        // An i in the tail of w has w^i ⊨ b only after ⊤^ω, and then the
        // word asked about is w itself for every such i.
        Property::AcceptOn(b, p) => {
            neutral(w, p)
                || w.indices()
                    .any(|i| satisfies(&w.letter(i), b) && neutral(&w.cut(i, Tail::Top), p))
        }
    }
}

/// w ⊨ strong(R).
fn strong<Z: Valuation + Clone>(w: &Word<Z>, r: &Seq) -> bool {
    !ends(w, r).is_empty()
}

/// The j for which w^{0,j} tightly satisfies R.
///
/// An infinite word has longer prefixes than the ones tried here. After ⊥^ω
/// none of them is a match. After ⊤^ω, if one is a match then so is one that
/// is tried (see `horizon` for both). That is all the rules ask about the
/// matches that end in the tail: `strong` whether there is one, and the
/// implication what w^{j..} is there, which is the same word for every j.
fn ends<Z: Valuation + Clone>(w: &Word<Z>, r: &Seq) -> Vec<usize> {
    let prefix = w.first(w.letters.len() + horizon(r));
    let spans = tight(&prefix, r);
    (0..prefix.len())
        .filter(|&j| spans.holds(0, j + 1))
        .collect()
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
/// is disabled.
#[must_use]
pub fn disabled<Z: Valuation + Clone>(w: &Word<Z>, t: &TopLevel) -> bool {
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
