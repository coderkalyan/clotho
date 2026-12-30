// SPDX-License-Identifier: MIT

//! Words to check a rule on, and shorthand for the sequences under test.

// Each test binary uses its own part of this.
#![allow(dead_code)]

use sva_model::Letter::{Bottom, Top};
use sva_model::{Bool, Letter, Prop, Seq, Valuation};

pub const A: Prop = Prop(0);
pub const B: Prop = Prop(1);
pub const C: Prop = Prop(2);
pub const D: Prop = Prop(3);

/// A set of atomic propositions as a bit mask.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Bits(pub u32);

impl Valuation for Bits {
    fn holds(&self, prop: Prop) -> bool {
        self.0 >> prop.0 & 1 == 1
    }
}

/// Every word of at most `max_len` letters over Σ for `props` propositions.
pub fn words(props: u32, max_len: usize) -> Vec<Vec<Letter<Bits>>> {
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

/// A letter satisfies a proposition (F.5): ⊤ always, ⊥ never.
pub fn sat(letter: &Letter<Bits>, prop: Prop) -> bool {
    match letter {
        Top => true,
        Bottom => false,
        Letter::Valuation(bits) => bits.holds(prop),
    }
}

/// A letter of 2^P that contains the proposition.
pub fn has(letter: &Letter<Bits>, prop: Prop) -> bool {
    matches!(letter, Letter::Valuation(bits) if bits.holds(prop))
}

pub fn prop(prop: Prop) -> Seq {
    Seq::Bool(Bool::Prop(prop))
}

pub fn constant(value: bool) -> Seq {
    Seq::Bool(Bool::Const(value))
}

pub fn concat(r1: Seq, r2: Seq) -> Seq {
    Seq::Concat(Box::new(r1), Box::new(r2))
}

pub fn fusion(r1: Seq, r2: Seq) -> Seq {
    Seq::Fusion(Box::new(r1), Box::new(r2))
}

pub fn or(r1: Seq, r2: Seq) -> Seq {
    Seq::Or(Box::new(r1), Box::new(r2))
}

pub fn intersect(r1: Seq, r2: Seq) -> Seq {
    Seq::Intersect(Box::new(r1), Box::new(r2))
}

pub fn first_match(r: Seq) -> Seq {
    Seq::FirstMatch(Box::new(r))
}

pub fn repeat(r: Seq) -> Seq {
    Seq::Repeat(Box::new(r))
}
