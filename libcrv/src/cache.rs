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
//! A [`Prepared`] is kept only when its key has been seen before, so that a value that
//! is new in every call costs no more than without keeping. The size of all that is
//! kept is bounded by dropping all of it.

use std::collections::HashMap;

use crate::model::{BlockId, Model};
use crate::prepare::{Component, Layout, Prepared, Scratch, prepare};
use crate::request::Request;

/// The most that a solver keeps, in units of about one expression of a narrowed
/// problem, some 200 bytes. A call that finds more kept drops all of it first, so
/// that one call can go beyond the limit by what it adds.
pub(crate) const KEEP_LIMIT: usize = 1 << 18;

/// The most layouts of one model that are kept at a time.
const LAYOUTS: usize = 8;

/// The number of keys that are remembered as seen, `1 << SEEN_BITS`.
const SEEN_BITS: u32 = 10;

/// The account of what a solver keeps.
#[derive(Clone, Debug)]
pub(crate) struct Store {
    /// The size of all that is kept, and the size above which all is dropped.
    pub(crate) size: usize,
    pub(crate) limit: usize,
    /// Hashes of keys, each at the position its top bits give. A hash only decides
    /// whether an entry is kept.
    seen: Vec<u64>,
    /// The number of layouts made, which tells them apart in the hashes.
    made: u64,
}

impl Store {
    pub(crate) fn new(limit: usize) -> Store {
        Store {
            size: 0,
            limit,
            seen: vec![0; 1 << SEEN_BITS],
            made: 0,
        }
    }

    /// Whether `hash` was the last one remembered at its position; remembers it.
    fn admit(&mut self, hash: u64) -> bool {
        let slot = &mut self.seen[(hash >> (64 - SEEN_BITS)) as usize];
        std::mem::replace(slot, hash) == hash
    }
}

/// What is kept of the calls of one model.
#[derive(Clone, Debug, Default)]
pub(crate) struct Cache {
    layouts: Vec<Kept>,
    /// The layout of the last call.
    last: usize,
    /// The layout to be replaced next.
    next: usize,
}

/// A layout with what is kept of each of its components.
#[derive(Clone, Debug)]
struct Kept {
    /// Tells it apart from the others in the hashes.
    serial: u64,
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
    /// What the call has if it is not kept.
    spare: Option<Prepared>,
}

/// A call, prepared.
pub(crate) struct PreparedCall<'a> {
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

    /// Prepares a call of `model`, which `request` has to fit, using what is kept.
    pub(crate) fn find(
        &mut self,
        model: &Model,
        request: Request<'_>,
        store: &mut Store,
        scratch: &mut Scratch,
    ) -> PreparedCall<'_> {
        let at = self.layout(model, request, store);
        let Kept {
            serial,
            layout,
            slots,
        } = &mut self.layouts[at];
        let heights = layout.heights.as_deref().unwrap_or(&[]);
        let components = layout.components.iter().zip(slots.iter_mut());
        for (number, (component, slot)) in components.enumerate() {
            slot.fill(
                model,
                request,
                heights,
                component,
                (*serial, number),
                store,
                scratch,
            );
        }
        PreparedCall {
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
                store.made += 1;
                let layout = Layout::new(model, request);
                store.size += layout.size();
                let slots = vec![Slot::default(); layout.components.len()];
                let kept = Kept {
                    serial: store.made,
                    layout,
                    slots,
                };
                if self.layouts.len() < LAYOUTS {
                    self.layouts.push(kept);
                    self.layouts.len() - 1
                } else {
                    let at = self.next;
                    self.next = (at + 1) % LAYOUTS;
                    self.layouts[at] = kept;
                    at
                }
            }
        };
        self.last
    }
}

impl Slot {
    /// Makes the entry of the call that of the component.
    #[expect(clippy::too_many_arguments, reason = "the parts of one call")]
    fn fill(
        &mut self,
        model: &Model,
        request: Request,
        heights: &[usize],
        component: &Component,
        number: (u64, usize),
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
        let prepared = prepare(model, request, heights, component, scratch);
        let (serial, component_number) = number;
        let words = [component_number as u64]
            .into_iter()
            .chain(self.key.iter().copied());
        // Multiplying by the golden ratio spreads each word into the top bits.
        let hash = words.fold(serial, |hash, word| {
            (hash.rotate_left(32) ^ word).wrapping_mul(0x9e37_79b9_7f4a_7c15)
        });
        // A component that reads nothing has one entry.
        if component.reads_nothing() || store.admit(hash) {
            store.size += prepared.size() + self.key.len() / 8;
            let key: Box<[u64]> = self.key.as_slice().into();
            self.current = self.entries.len();
            self.index.insert(key.clone(), self.current);
            self.entries.push((key, prepared));
        } else {
            self.current = usize::MAX;
            self.spare = Some(prepared);
        }
    }
}

#[cfg(test)]
mod tests;
