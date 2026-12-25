// SPDX-License-Identifier: MIT

//! The formal semantics of IEEE 1800-2023 Annex F, executable.
//!
//! This is the definition the rest of libsva is tested against, and the only
//! place the meaning of a sequence or a property is written down. It follows
//! the annex rule for rule and makes no attempt at speed.
//!
//! Covers unclocked sequences and properties without local variables (F.3.2),
//! tight satisfaction (F.5.2) and neutral satisfaction (F.5.3.1).

mod property;

pub use property::{
    Antecedent, Property, SeqProperty, Tail, TopLevel, Word, disabled, neutral, passes,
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
/// the sequence.
///
/// A subword is `w[i..j]`, the LRM's w^{i,j-1}. The half-open form also names
/// the empty word at each position, which w^{i,j} cannot.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Spans {
    /// |w|.
    len: usize,
    /// Indexed by `i * (len + 1) + j`; entries with `i > j` are unused.
    set: Vec<bool>,
}

impl Spans {
    /// Whether `w[i..j]` tightly satisfies the sequence. `i <= j <= |w|`.
    #[must_use]
    pub fn holds(&self, i: usize, j: usize) -> bool {
        assert!(
            i <= j && j <= self.len,
            "{i}..{j} is not a subword of a word of length {}",
            self.len
        );
        self.set[i * (self.len + 1) + j]
    }

    fn none(len: usize) -> Self {
        Self {
            len,
            set: vec![false; (len + 1) * (len + 1)],
        }
    }

    fn insert(&mut self, i: usize, j: usize) {
        assert!(i <= j && j <= self.len);
        self.set[i * (self.len + 1) + j] = true;
    }

    /// The spans `i..j` of a word of length `len` for which `holds(i, j)`.
    fn from_fn(len: usize, holds: impl Fn(usize, usize) -> bool) -> Self {
        let mut spans = Self::none(len);
        for i in 0..=len {
            for j in i..=len {
                if holds(i, j) {
                    spans.insert(i, j);
                }
            }
        }
        spans
    }
}

/// Tight satisfaction (F.5.2), decided for every subword of `w` at once:
/// `tight(w, r).holds(i, j)` iff `w[i..j]` tightly satisfies `r`.
#[must_use]
pub fn tight<Z: Valuation + Clone>(w: &[Letter<Z>], r: &Seq) -> Spans {
    let n = w.len();
    match r {
        // |w| = 1 and w^0 ⊨ b.
        Seq::Bool(b) => Spans::from_fn(n, |i, j| j == i + 1 && satisfies(&w[i], b)),
        // w = xy, x ⊨ R1 and y ⊨ R2. x = w[i..k], y = w[k..j].
        Seq::Concat(r1, r2) => {
            let (r1, r2) = (tight(w, r1), tight(w, r2));
            Spans::from_fn(n, |i, j| (i..=j).any(|k| r1.holds(i, k) && r2.holds(k, j)))
        }
        // w = xyz, |y| = 1, xy ⊨ R1 and yz ⊨ R2. y = w[k].
        Seq::Fusion(r1, r2) => {
            let (r1, r2) = (tight(w, r1), tight(w, r2));
            Spans::from_fn(n, |i, j| {
                (i..j).any(|k| r1.holds(i, k + 1) && r2.holds(k, j))
            })
        }
        Seq::Or(r1, r2) => {
            let (r1, r2) = (tight(w, r1), tight(w, r2));
            Spans::from_fn(n, |i, j| r1.holds(i, j) || r2.holds(i, j))
        }
        Seq::Intersect(r1, r2) => {
            let (r1, r2) = (tight(w, r1), tight(w, r2));
            Spans::from_fn(n, |i, j| r1.holds(i, j) && r2.holds(i, j))
        }
        // w ⊨ R, and if w = xy and x̄ ⊨ R then y is empty. x = w[i..k] with
        // k < j.
        Seq::FirstMatch(r) => {
            let dual: Vec<_> = w.iter().map(Letter::dual).collect();
            let (whole, prefix) = (tight(w, r), tight(&dual, r));
            Spans::from_fn(n, |i, j| {
                whole.holds(i, j) && !(i..j).any(|k| prefix.holds(i, k))
            })
        }
        // |w| = 0.
        Seq::Empty => Spans::from_fn(n, |i, j| i == j),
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
                    if once.holds(i, j)
                        || (i + 1..j).any(|k| once.holds(i, k) && repeat.holds(k, j))
                    {
                        repeat.insert(i, j);
                    }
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
/// includes the ⊤ has a ⊥ in the dual word, and a word with a ⊥ is no match
/// of anything: every letter of a match is read by a Boolean, and ⊥ satisfies
/// none.
///
/// In a match u⊤^k with k > `horizon(r)`, two of the ⊤ have the same label.
/// Splicing the match with itself at those two removes the letters from the
/// first to just before the second, and leaves a match u⊤^j with 1 ≤ j < k.
fn horizon(r: &Seq) -> usize {
    match r {
        Seq::Bool(_) => 1,
        Seq::Empty => 0,
        Seq::Concat(r1, r2) | Seq::Fusion(r1, r2) | Seq::Or(r1, r2) => horizon(r1) + horizon(r2),
        Seq::Intersect(r1, r2) => horizon(r1) * horizon(r2),
        Seq::FirstMatch(r) | Seq::Repeat(r) => horizon(r),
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
/// is a prefix of w as well. So it is enough to try ⊤^k, and [`horizon`] says
/// for which k.
#[must_use]
pub fn nondegenerate(r: &Seq) -> bool {
    let top: Vec<Letter<Never>> = (0..horizon(r)).map(|_| Letter::Top).collect();
    let spans = tight(&top, r);
    (1..=top.len()).any(|k| spans.holds(0, k))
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
