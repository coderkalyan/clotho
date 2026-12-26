// SPDX-License-Identifier: MIT

//! Keeping what [`prepare`](crate::prepare) makes of calls, so that later ones can use
//! it again.
//!
//! Nothing that is kept changes what a call does: not its values, not the random words
//! it takes, not whether it gives up. What is kept is a pure function of the model and
//! of the part of the call that is its key, and the work that it took is charged to
//! every call that uses it, as if it had just been done.
//!
//! There are two levels, each compared with the call in full:
//!
//! - A [`Layout`] depends on the block flags and on which variables are random, known
//!   or in error.
//! - A [`Prepared`] is one of its components. Its key is the values of the known
//!   variables that the component reads, so that a value that changes redoes only the
//!   components that read it.
//!
//! A [`Prepared`] is kept when a later call has its key again: the one of the last call
//! is held until then, and each component remembers the hashes of up to
//! [`REMEMBERED`] keys. A value that is new in every call so costs no more than without
//! keeping. The size of all that is kept is bounded by dropping all of it.

use std::collections::{HashMap, HashSet};

use crate::model::{BlockId, ConstraintId, Expr, Model};
use crate::prepare::{Component, Layout, Prepared, Scratch, prepare};
use crate::request::Request;
use crate::soft;

/// The most that a solver keeps, in units of about one expression of a narrowed
/// problem, some 200 bytes. A call that finds more kept drops all of it first, so
/// that one call can go beyond the limit by what it adds.
pub(crate) const KEEP_LIMIT: usize = 1 << 18;

/// The most layouts of one model that are kept at a time.
const LAYOUTS: usize = 8;

/// The most keys that each component remembers as prepared, so that one that comes
/// again is kept. All are forgotten when there is no room for another, so that values
/// that take turns are kept if there are no more than this many.
const REMEMBERED: usize = 1024;

/// The account of what a solver keeps.
#[derive(Clone, Debug)]
pub(crate) struct Store {
    /// The size of all that is kept, and the size above which all is dropped.
    pub(crate) size: usize,
    pub(crate) limit: usize,
}

impl Store {
    pub(crate) fn new(limit: usize) -> Store {
        Store { size: 0, limit }
    }
}

/// A model that `disable soft` items with random conditions make of another
/// ([`Model::relaxed`]): what it relaxes, the model and what is kept of its calls.
type Relaxed = (Vec<(ConstraintId, Expr)>, Box<(Model, Cache)>);

/// What is kept of the calls of one model.
#[derive(Clone, Debug, Default)]
pub(crate) struct Cache {
    layouts: Vec<Kept>,
    /// The layout of the last call.
    last: usize,
    /// The layout to be replaced next.
    next: usize,
    relaxed: Vec<Relaxed>,
    /// The relaxed model to be replaced next.
    next_relaxed: usize,
}

/// A layout with what is kept of each of its components.
#[derive(Clone, Debug)]
struct Kept {
    layout: Layout,
    slots: Vec<Slot>,
}

/// What is kept of one component.
#[derive(Clone, Debug, Default)]
struct Slot {
    entries: Vec<(Box<[u64]>, Prepared)>,
    /// The position of each entry, by its key. It is only looked up and never
    /// iterated, so nothing depends on hash order.
    index: HashMap<Box<[u64]>, usize>,
    /// The key of the call.
    key: Vec<u64>,
    /// The position of the entry of the call; [`spare`](Self::spare) if there is none
    /// at it.
    current: usize,
    /// What the last call that was not kept has, and its key.
    spare: Option<Prepared>,
    spare_key: Vec<u64>,
    /// The hashes of keys that were prepared and not kept. A hash only decides whether
    /// an entry is kept. It is only looked up and never iterated.
    seen: HashSet<u64>,
}

/// As [`KEEP_LIMIT`] counts what a component holds for one key.
fn entry_size(prepared: &Prepared, key: &[u64]) -> usize {
    prepared.size() + key.len() / 8
}

/// As [`KEEP_LIMIT`] counts the remembered hashes of one component.
fn seen_size(seen: &HashSet<u64>) -> usize {
    seen.capacity() / 16
}

/// A call, prepared.
pub(crate) struct PreparedCall<'a> {
    /// The model that is solved: that of the call, or one that a `disable soft` with a
    /// random condition makes of it.
    pub(crate) model: &'a Model,
    /// [`steps::heights`](crate::steps::heights) of the call.
    pub(crate) heights: &'a Result<Vec<usize>, BlockId>,
    slots: &'a [Slot],
}

impl<'a> PreparedCall<'a> {
    /// What each component came to.
    pub(crate) fn prepared(&self) -> impl Iterator<Item = &'a Prepared> + Clone {
        self.slots.iter().map(|slot| {
            let kept = slot.entries.get(slot.current).map(|entry| &entry.1);
            kept.or(slot.spare.as_ref()).expect("prepared")
        })
    }
}

impl Cache {
    pub(crate) fn clear(&mut self) {
        *self = Cache::default();
    }

    /// As [`Store::size`] counts all that is here.
    pub(crate) fn size(&self) -> usize {
        let layouts = self.layouts.iter().map(Kept::size);
        let relaxed = self.relaxed.iter();
        let relaxed = relaxed.map(|(_, made)| made.0.size() + made.1.size());
        layouts.chain(relaxed).sum()
    }

    /// Prepares a call of `model`, which `request` has to fit, using what is kept.
    pub(crate) fn find<'a>(
        &'a mut self,
        model: &'a Model,
        request: Request<'_>,
        store: &mut Store,
        scratch: &mut Scratch,
    ) -> PreparedCall<'a> {
        // Which conditions are random depends on values, so this is found for each
        // call; only a model with such an item pays for it.
        let guarded = model
            .disables()
            .iter()
            .any(|disable| disable.guard.is_some() && request.enabled[disable.block.index()]);
        if guarded {
            let relaxations = soft::relaxations(model, request);
            if !relaxations.is_empty() {
                let (model, cache) = self.relaxed(model, relaxations, store);
                return cache.find_as_is(model, request, store, scratch);
            }
        }
        self.find_as_is(model, request, store, scratch)
    }

    /// The model with `relaxations`, made unless it is kept.
    fn relaxed(
        &mut self,
        model: &Model,
        relaxations: Vec<(ConstraintId, Expr)>,
        store: &mut Store,
    ) -> (&Model, &mut Cache) {
        let found = self.relaxed.iter().position(|(of, _)| *of == relaxations);
        let at = found.unwrap_or_else(|| {
            let made = model.relaxed(&relaxations);
            store.size += made.size();
            let made = (relaxations, Box::new((made, Cache::default())));
            if self.relaxed.len() < LAYOUTS {
                self.relaxed.push(made);
                self.relaxed.len() - 1
            } else {
                let at = self.next_relaxed;
                self.next_relaxed = (at + 1) % LAYOUTS;
                let (_, old) = std::mem::replace(&mut self.relaxed[at], made);
                store.size -= old.0.size() + old.1.size();
                at
            }
        });
        let (model, cache) = &mut *self.relaxed[at].1;
        (model, cache)
    }

    /// [`find`](Self::find) for a model whose random conditions of `disable soft`
    /// items are taken care of.
    fn find_as_is<'a>(
        &'a mut self,
        model: &'a Model,
        request: Request<'_>,
        store: &mut Store,
        scratch: &mut Scratch,
    ) -> PreparedCall<'a> {
        let at = self.layout(model, request, store);
        let Kept { layout, slots } = &mut self.layouts[at];
        let heights = layout.heights.as_deref().unwrap_or(&[]);
        let components = layout.components.iter().zip(slots.iter_mut());
        for (component, slot) in components {
            slot.fill(model, request, heights, component, store, scratch);
        }
        PreparedCall {
            model,
            heights: &layout.heights,
            slots,
        }
    }

    /// The position of the layout for `request`, which is made unless it is kept.
    fn layout(&mut self, model: &Model, request: Request, store: &mut Store) -> usize {
        let fits = |kept: &Kept| kept.layout.fits(request);
        if self.layouts.get(self.last).is_some_and(fits) {
            return self.last;
        }
        self.last = match self.layouts.iter().position(fits) {
            Some(at) => at,
            None => {
                let layout = Layout::new(model, request);
                store.size += layout.size();
                let slots = vec![Slot::default(); layout.components.len()];
                let kept = Kept { layout, slots };
                if self.layouts.len() < LAYOUTS {
                    self.layouts.push(kept);
                    self.layouts.len() - 1
                } else {
                    let at = self.next;
                    self.next = (at + 1) % LAYOUTS;
                    let old = std::mem::replace(&mut self.layouts[at], kept);
                    store.size -= old.size();
                    at
                }
            }
        };
        self.last
    }
}

impl Kept {
    /// As [`Store::size`] counts the layout and its components.
    fn size(&self) -> usize {
        let slots = self.slots.iter().map(Slot::size);
        self.layout.size() + slots.sum::<usize>()
    }
}

impl Slot {
    /// As [`Store::size`] counts what the component holds.
    fn size(&self) -> usize {
        let entries = self.entries.iter();
        let entries = entries.map(|(key, prepared)| entry_size(prepared, key));
        let spare = self.spare.as_ref();
        let spare = spare.map_or(0, |prepared| entry_size(prepared, &self.spare_key));
        entries.sum::<usize>() + spare + seen_size(&self.seen)
    }

    /// Makes the entry of the call that of the component.
    fn fill(
        &mut self,
        model: &Model,
        request: Request,
        heights: &[usize],
        component: &Component,
        store: &mut Store,
        scratch: &mut Scratch,
    ) {
        component.key(request, &mut self.key);
        let last = self.entries.get(self.current);
        if last.is_some_and(|entry| *entry.0 == *self.key) {
            return;
        }
        if let Some(&at) = self.index.get(self.key.as_slice()) {
            self.current = at;
            return;
        }
        // The key that the last call without an entry had: what it prepared moves.
        if self.spare_key == self.key
            && let Some(prepared) = self.spare.take()
        {
            store.size -= entry_size(&prepared, &self.spare_key);
            self.keep(prepared, store);
            return;
        }
        // Multiplying by the golden ratio spreads each word into the top bits.
        let hash = self.key.iter().fold(1u64, |hash, &word| {
            (hash.rotate_left(32) ^ word).wrapping_mul(0x9e37_79b9_7f4a_7c15)
        });
        // A component that reads nothing has one entry.
        let again = component.reads_nothing() || self.seen.contains(&hash);
        let prepared = prepare(model, request, heights, component, scratch);
        if again {
            self.keep(prepared, store);
            return;
        }
        self.remember(hash, store);
        if let Some(old) = &self.spare {
            store.size -= entry_size(old, &self.spare_key);
        }
        store.size += entry_size(&prepared, &self.key);
        std::mem::swap(&mut self.key, &mut self.spare_key);
        self.spare = Some(prepared);
        self.current = usize::MAX;
    }

    /// Adds an entry for [`key`](Self::key).
    fn keep(&mut self, prepared: Prepared, store: &mut Store) {
        store.size += entry_size(&prepared, &self.key);
        let key: Box<[u64]> = self.key.as_slice().into();
        self.current = self.entries.len();
        self.index.insert(key.clone(), self.current);
        self.entries.push((key, prepared));
    }

    fn remember(&mut self, hash: u64, store: &mut Store) {
        let before = seen_size(&self.seen);
        if self.seen.len() == REMEMBERED {
            self.seen.clear();
        }
        self.seen.insert(hash);
        store.size = store.size + seen_size(&self.seen) - before;
    }
}

#[cfg(test)]
mod tests;
