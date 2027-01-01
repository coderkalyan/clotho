// SPDX-License-Identifier: MIT

//! The formal semantics of IEEE 1800-2023 Annex F, executable.
//!
//! This is the definition the rest of libsva is tested against, and the only
//! place the meaning of a sequence or a property is written down. It follows
//! the annex rule for rule and makes no attempt at speed.
//!
//! Covers unclocked sequences and properties without local variables (F.3.2),
//! tight satisfaction (F.5.2), neutral satisfaction (F.5.3.1), assertion
//! statements over them (16.14, F.5.3.1) and the answers for a finite word
//! (F.5.3.2).

mod property;
mod statement;

pub use property::{
    Antecedent, Property, SeqProperty, Tail, TopLevel, Word, disabled, neutral, passes,
};
pub use statement::{
    Action, Answer, Assertion, Attempt, CoverSequence, Directive, Matches, Outcome, Start,
    Unfinished, answer, attempts, cover_sequence, satisfied,
};

/// An atomic proposition: an element of the set **P** of F.5.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct Prop(pub u32);

/// An element of 2^**P** (F.5): the atomic propositions that hold at one tick.
pub trait Valuation {
    /// Whether `prop` is in the set.
    fn holds(&self, prop: Prop) -> bool;
}

/// A letter of the alphabet Σ = 2^**P** ∪ {⊤, ⊥} (F.5).
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Letter<Z> {
    /// ⊤, which satisfies every Boolean expression.
    Top,
    /// ⊥, which satisfies none.
    Bottom,
    /// An element of 2^**P**.
    Valuation(Z),
}

impl<Z: Clone> Letter<Z> {
    /// The letter w̄ has where w has this one (F.5): ⊤ and ⊥ interchanged.
    fn dual(&self) -> Self {
        match self {
            Self::Top => Self::Bottom,
            Self::Bottom => Self::Top,
            Self::Valuation(valuation) => Self::Valuation(valuation.clone()),
        }
    }
}

/// A Boolean expression: the `b` of F.3.2.
///
/// The annex leaves the syntax of `b` open and assumes only that ζ ⊨ b is
/// defined for ζ in 2^**P** (F.5). Here it is propositional logic over **P**.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub enum Bool {
    /// `1` or `0`.
    Const(bool),
    /// An atomic proposition.
    Prop(Prop),
    /// `!b`
    Not(Box<Self>),
    /// `b && b`
    And(Box<Self>, Box<Self>),
    /// `b || b`
    Or(Box<Self>, Box<Self>),
}

/// An unclocked sequence without local variables: the `R` of F.3.2. The
/// parenthesis form is the tree itself.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub enum Seq {
    /// `b`
    Bool(Bool),
    /// `( R ##1 R )`
    Concat(Box<Self>, Box<Self>),
    /// `( R ##0 R )`
    Fusion(Box<Self>, Box<Self>),
    /// `( R or R )`
    Or(Box<Self>, Box<Self>),
    /// `( R intersect R )`
    Intersect(Box<Self>, Box<Self>),
    /// `first_match ( R )`
    FirstMatch(Box<Self>),
    /// `R [*0]`. There is no operand because F.5.2 does not read it: the form
    /// is tightly satisfied by the empty word and nothing else, whatever `R`
    /// is.
    Empty,
    /// `R [*1:$]`
    Repeat(Box<Self>),
}

/// For one word `w` and one sequence: which subwords of `w` tightly satisfy
/// the sequence, and in how many ways.
///
/// A subword is `w[i..j]`, the LRM's w^{i,j-1}. The half-open form also names
/// the empty word at each position, which w^{i,j} cannot.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Spans {
    /// |w|.
    len: usize,
    /// Indexed by `i * (len + 1) + j`; entries with `i > j` are unused. A
    /// count that does not fit stays at `u64::MAX`, which keeps it nonzero.
    count: Vec<u64>,
}

impl Spans {
    /// Whether `w[i..j]` tightly satisfies the sequence. `i <= j <= |w|`.
    #[must_use]
    pub fn holds(&self, i: usize, j: usize) -> bool {
        self.count(i, j) > 0
    }

    /// How many matches of the sequence `w[i..j]` is, as 16.14.3 counts them
    /// "with multiplicity"; `u64::MAX` for that many or more. `i <= j <= |w|`.
    ///
    /// F.5.2 only says whether a word tightly satisfies a sequence. A match is
    /// counted once for each way its rules show that: each operand of `or`
    /// that matches (16.9.7), each pair under `intersect` (16.9.6), each split
    /// under `##1`, `##0` and `[*1:$]`. An empty factor of `[*1:$]` adds
    /// nothing (`docs/lrm/1014.md`), so its factors are counted only where
    /// they are nonempty.
    #[must_use]
    pub fn count(&self, i: usize, j: usize) -> u64 {
        assert!(
            i <= j && j <= self.len,
            "{i}..{j} is not a subword of a word of length {}",
            self.len
        );
        self.count[i * (self.len + 1) + j]
    }

    fn none(len: usize) -> Self {
        let side = len.saturating_add(1);
        let size = side
            .checked_mul(side)
            .expect("a table for every subword of the word is larger than the address space");
        Self {
            len,
            count: vec![0; size],
        }
    }

    /// Whether some `w[0..k]` with `k >= from` tightly satisfies the sequence.
    fn has_prefix_from(&self, from: usize) -> bool {
        (from..=self.len).any(|k| self.holds(0, k))
    }

    fn set(&mut self, i: usize, j: usize, count: u64) {
        assert!(i <= j && j <= self.len);
        self.count[i * (self.len + 1) + j] = count;
    }

    /// Every span `i..j` of a word of length `len`, with `count(i, j)`.
    fn from_fn(len: usize, count: impl Fn(usize, usize) -> u64) -> Self {
        let mut spans = Self::none(len);
        for i in 0..=len {
            for j in i..=len {
                spans.set(i, j, count(i, j));
            }
        }
        spans
    }
}

/// The number of ways to match two things in sequence or together, over every
/// choice `k` of where they meet.
fn pairs(k: impl Iterator<Item = usize>, of: impl Fn(usize) -> (u64, u64)) -> u64 {
    k.fold(0, |sum, k| {
        let (first, second) = of(k);
        sum.saturating_add(first.saturating_mul(second))
    })
}

/// Tight satisfaction (F.5.2), decided for every subword of `w` at once:
/// `tight(w, r).holds(i, j)` iff `w[i..j]` tightly satisfies `r`.
///
/// A word with a ⊥ in it tightly satisfies no sequence: every letter of a
/// match is read by a Boolean, and ⊥ satisfies none.
#[must_use]
pub fn tight<Z: Valuation + Clone>(w: &[Letter<Z>], r: &Seq) -> Spans {
    let n = w.len();
    match r {
        // |w| = 1 and w^0 ⊨ b.
        Seq::Bool(b) => Spans::from_fn(n, |i, j| u64::from(j == i + 1 && satisfies(&w[i], b))),
        // w = xy, x ⊨ R1 and y ⊨ R2. x = w[i..k], y = w[k..j].
        Seq::Concat(r1, r2) => {
            let (r1, r2) = (tight(w, r1), tight(w, r2));
            Spans::from_fn(n, |i, j| pairs(i..=j, |k| (r1.count(i, k), r2.count(k, j))))
        }
        // w = xyz, |y| = 1, xy ⊨ R1 and yz ⊨ R2. y = w[k].
        Seq::Fusion(r1, r2) => {
            let (r1, r2) = (tight(w, r1), tight(w, r2));
            Spans::from_fn(n, |i, j| {
                pairs(i..j, |k| (r1.count(i, k + 1), r2.count(k, j)))
            })
        }
        Seq::Or(r1, r2) => {
            let (r1, r2) = (tight(w, r1), tight(w, r2));
            Spans::from_fn(n, |i, j| r1.count(i, j).saturating_add(r2.count(i, j)))
        }
        Seq::Intersect(r1, r2) => {
            let (r1, r2) = (tight(w, r1), tight(w, r2));
            Spans::from_fn(n, |i, j| r1.count(i, j).saturating_mul(r2.count(i, j)))
        }
        // w ⊨ R, and if w = xy and x̄ ⊨ R then y is empty. x = w[i..k] with
        // k < j.
        Seq::FirstMatch(r) => {
            let dual: Vec<_> = w.iter().map(Letter::dual).collect();
            let (whole, prefix) = (tight(w, r), tight(&dual, r));
            Spans::from_fn(n, |i, j| {
                if (i..j).any(|k| prefix.holds(i, k)) {
                    0
                } else {
                    whole.count(i, j)
                }
            })
        }
        // |w| = 0.
        Seq::Empty => Spans::from_fn(n, |i, j| u64::from(i == j)),
        // w = w1 w2 ... wj with j >= 1 and every wi ⊨ R.
        //
        // An empty wi can be dropped while two or more factors remain, so
        // either w ⊨ R (j = 1), or w1 = w[i..k] is a nonempty proper prefix
        // and the rest, w[k..j], satisfies this same form. Since k > i,
        // filling from the last `i` down reads only entries already decided.
        Seq::Repeat(r) => {
            let once = tight(w, r);
            let mut repeat = Spans::none(n);
            for i in (0..=n).rev() {
                for j in i..=n {
                    let more = pairs(i + 1..j, |k| (once.count(i, k), repeat.count(k, j)));
                    repeat.set(i, j, once.count(i, j).saturating_add(more));
                }
            }
            repeat
        }
    }
}

/// How far into a tail of ⊤ a match can need to reach: if u⊤^k ⊨ R tightly
/// for some k ≥ 1, then for some 1 ≤ k ≤ `horizon(r)`.
///
/// Label every letter of a match with the Boolean that reads it. In `b` that
/// is `b`. A letter of an operand's match keeps the label it has there, tagged
/// with which operand that is; the letter `##0` shares takes its label in R2.
/// Under `intersect` a letter has the pair of its two labels. `horizon`
/// counts the labels R has.
///
/// Take two matches of R and a letter of each, with the same label, the first
/// letter a ⊤. Then the first match up to and including its letter, followed
/// by the second match after its letter, is a match of R. This is by
/// induction on R: equal labels put both letters in matches of the same
/// operand, or under `intersect` of both, and those are spliced. For
/// `first_match` the spliced word has no shorter match either. A prefix of it
/// that stops before the ⊤ is a proper prefix of the first match. One that
/// includes the ⊤ has a ⊥ in the dual word, and so is no match of anything
/// (see [`tight`]).
///
/// In a match u⊤^k with k > `horizon(r)`, two of the ⊤ have the same label.
/// Splicing the match with itself at those two removes the letters from the
/// first to just before the second, and leaves a match u⊤^j with 1 ≤ j < k.
///
/// A count too large for `usize` is given as `usize::MAX`. A search takes time
/// cubic in its length, so one that has no match and no smaller bound than
/// that does not finish.
fn horizon(r: &Seq) -> usize {
    match r {
        Seq::Bool(_) => 1,
        Seq::Empty => 0,
        Seq::Concat(r1, r2) | Seq::Fusion(r1, r2) | Seq::Or(r1, r2) => {
            horizon(r1).saturating_add(horizon(r2))
        }
        Seq::Intersect(r1, r2) => horizon(r1).saturating_mul(horizon(r2)),
        Seq::FirstMatch(r) | Seq::Repeat(r) => horizon(r),
    }
}

/// No match of `r` has more letters than this. `usize::MAX` for no limit.
fn longest(r: &Seq) -> usize {
    match r {
        Seq::Bool(_) => 1,
        Seq::Empty => 0,
        Seq::Concat(r1, r2) | Seq::Fusion(r1, r2) => longest(r1).saturating_add(longest(r2)),
        Seq::Or(r1, r2) => longest(r1).max(longest(r2)),
        Seq::Intersect(r1, r2) => longest(r1).min(longest(r2)),
        Seq::FirstMatch(r) => longest(r),
        Seq::Repeat(_) => usize::MAX,
    }
}

/// Tight satisfaction over a prefix of u⊤^ω that has all of `u`, and enough of
/// the tail to hold a match of `from` letters or more if u⊤^ω has one.
///
/// The part of the tail doubles on each try, which keeps the cost near that of
/// the last table.
fn tight_before_top<Z: Valuation + Clone>(u: &[Letter<Z>], r: &Seq, from: usize) -> Spans {
    // A longer `from` asks for one of the matches that end in the tail, which
    // `horizon` does not promise to keep.
    assert!(from <= u.len() + 1);
    // A match that ends in the tail can be had with at most `horizon(r)` letters
    // of it, and no match has more than `longest(r)` letters in all. None gets
    // past a ⊥.
    let reach = if u.iter().any(|l| matches!(l, Letter::Bottom)) {
        0
    } else {
        horizon(r)
    };
    let most = u.len().saturating_add(reach).min(longest(r)).max(u.len());
    let mut w = u.to_vec();
    let mut tail: usize = 1;
    loop {
        w.resize(u.len().saturating_add(tail).min(most), Letter::Top);
        let spans = tight(&w, r);
        if w.len() == most || spans.has_prefix_from(from) {
            return spans;
        }
        tail = tail.saturating_mul(2);
    }
}

/// 2^**P** for no propositions that matter: the letters of a word of ⊤ alone.
#[derive(Clone)]
enum Never {}

impl Valuation for Never {
    fn holds(&self, _: Prop) -> bool {
        match *self {}
    }
}

/// Whether the empty word tightly satisfies `r`.
#[must_use]
pub fn admits_empty(r: &Seq) -> bool {
    tight::<Never>(&[], r).holds(0, 0)
}

/// Whether `r` is nondegenerate (F.5.2): some nonempty finite word tightly
/// satisfies it.
///
/// If a word w does, so does ⊤^|w|, by induction on R. ⊤ satisfies every
/// Boolean. For `first_match`, a nonempty proper prefix of ⊤^|w| is all ⊥ in
/// the dual word, and the empty prefix is no match of the operand because it
/// is a prefix of w as well. So it is enough to look for a match in ⊤^ω.
#[must_use]
pub fn nondegenerate(r: &Seq) -> bool {
    tight_before_top::<Never>(&[], r, 1).has_prefix_from(1)
}

/// Whether a letter satisfies `b` (F.5). ⊤ ⊨ b and ⊥ ⊭ b for every `b`,
/// constants included.
fn satisfies<Z: Valuation>(letter: &Letter<Z>, b: &Bool) -> bool {
    match letter {
        Letter::Top => true,
        Letter::Bottom => false,
        Letter::Valuation(valuation) => holds(b, valuation),
    }
}

/// ζ ⊨ b for ζ in 2^**P**.
fn holds<Z: Valuation>(b: &Bool, valuation: &Z) -> bool {
    match b {
        Bool::Const(value) => *value,
        Bool::Prop(prop) => valuation.holds(*prop),
        Bool::Not(b) => !holds(b, valuation),
        Bool::And(b1, b2) => holds(b1, valuation) && holds(b2, valuation),
        Bool::Or(b1, b2) => holds(b1, valuation) || holds(b2, valuation),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn prop(i: u32) -> Seq {
        Seq::Bool(Bool::Prop(Prop(i)))
    }

    fn concat(r1: Seq, r2: Seq) -> Seq {
        Seq::Concat(Box::new(r1), Box::new(r2))
    }

    fn or(r1: Seq, r2: Seq) -> Seq {
        Seq::Or(Box::new(r1), Box::new(r2))
    }

    fn intersect(r1: Seq, r2: Seq) -> Seq {
        Seq::Intersect(Box::new(r1), Box::new(r2))
    }

    fn repeat(r: Seq) -> Seq {
        Seq::Repeat(Box::new(r))
    }

    /// `r [*n]`
    fn times(r: &Seq, n: usize) -> Seq {
        (1..n).fold(r.clone(), |all, _| concat(all, r.clone()))
    }

    /// `1[*0:$]`
    fn any() -> Seq {
        or(Seq::Empty, repeat(Seq::Bool(Bool::Const(true))))
    }

    /// The letters in the longest table built to find a match in u⊤^ω.
    fn searched(u: &[Letter<Never>], r: &Seq) -> usize {
        tight_before_top(u, r, 1).len
    }

    /// The length of a table is the cost of a search. These sequences have a
    /// [`horizon`] far beyond it.
    #[test]
    fn a_search_ends_at_the_first_match_or_at_the_longest_one() {
        let both = intersect(times(&prop(0), 32), times(&prop(1), 32));
        // a[*32] intersect b[*33]
        let never = intersect(times(&prop(0), 32), times(&prop(1), 33));
        // `and` (F.3.4.2.4) of five operands `a ##1 b`
        let and = (1..5).fold(concat(prop(0), prop(1)), |x, _| {
            let y = concat(prop(0), prop(1));
            or(
                intersect(concat(x.clone(), any()), y.clone()),
                intersect(x, concat(y, any())),
            )
        });
        // a[*20] within (b ##40 c)
        let within = intersect(
            concat(any(), concat(times(&prop(0), 20), any())),
            concat(
                concat(prop(1), times(&Seq::Bool(Bool::Const(true)), 39)),
                prop(2),
            ),
        );
        let ors = (1..14).fold(or(prop(0), prop(1)), |x, _| {
            intersect(x, or(prop(0), prop(1)))
        });
        for (r, letters) in [(both, 32), (never, 32), (and, 2), (within, 41), (ors, 1)] {
            assert_eq!(searched(&[], &r), letters, "{r:?}");
        }
    }

    #[test]
    fn a_search_without_a_longest_match_stops_at_the_first_table_that_has_one() {
        // Sixty-four operands (a or b)[*1:$], intersected: horizon is 2^64,
        // and a match has one letter.
        let operand = || repeat(or(prop(0), prop(1)));
        let r = (1..64).fold(operand(), |x, _| intersect(x, operand()));
        assert_eq!(horizon(&r), usize::MAX);
        assert_eq!(searched(&[], &r), 1);
        // No match gets past a ⊥, so the tail after one is not searched.
        assert_eq!(searched(&[Letter::Bottom], &r), 1);

        // (a[*8])[*1:$] intersect (b[*8])[*1:$]
        let eights = intersect(repeat(times(&prop(0), 8)), repeat(times(&prop(1), 8)));
        assert_eq!(horizon(&eights), 64);
        assert_eq!(searched(&[], &eights), 8);
    }
}
