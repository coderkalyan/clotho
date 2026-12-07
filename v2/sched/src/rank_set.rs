// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

//! A set of ranks below a fixed bound: a bitmap with one summary level per
//! factor of 64. Insert, remove and "first member at or after r" cost
//! O(log64 n) whatever the set holds, so dispatch cost follows activity, not
//! design size.

/// `levels[0]` has a bit per rank; `levels[l + 1]` a bit per word of
/// `levels[l]`, set when that word is nonzero. The last level is one word.
#[derive(Clone, Debug)]
pub(crate) struct RankSet {
    len: usize,
    levels: Vec<Vec<u64>>,
}

impl RankSet {
    /// An empty set of ranks below `len`.
    pub(crate) fn new(len: usize) -> Self {
        let mut levels = Vec::new();
        let mut words = len.div_ceil(64).max(1);
        loop {
            levels.push(vec![0; words]);
            if words == 1 {
                break;
            }
            words = words.div_ceil(64);
        }
        Self { len, levels }
    }

    pub(crate) fn is_empty(&self) -> bool {
        self.levels[self.levels.len() - 1][0] == 0
    }

    pub(crate) fn insert(&mut self, rank: u32) {
        let mut i = rank as usize;
        assert!(i < self.len, "rank {i} out of {}", self.len);
        for level in &mut self.levels {
            let word = &mut level[i / 64];
            let was = *word;
            *word |= 1 << (i % 64);
            if was != 0 {
                break;
            }
            i /= 64;
        }
    }

    pub(crate) fn remove(&mut self, rank: u32) {
        let mut i = rank as usize;
        assert!(i < self.len, "rank {i} out of {}", self.len);
        for level in &mut self.levels {
            let word = &mut level[i / 64];
            *word &= !(1 << (i % 64));
            if *word != 0 {
                break;
            }
            i /= 64;
        }
    }

    /// The smallest member at or after `rank`.
    pub(crate) fn next_from(&self, rank: u32) -> Option<u32> {
        let mut pos = rank as usize;
        let mut level = 0;
        // Up: find the first nonzero bit at or after `pos` in some level.
        loop {
            let words = &self.levels[level];
            let w = pos / 64;
            if w >= words.len() {
                return None;
            }
            let masked = words[w] & (!0u64 << (pos % 64));
            if masked != 0 {
                pos = w * 64 + masked.trailing_zeros() as usize;
                break;
            }
            if level + 1 == self.levels.len() {
                return None;
            }
            // The rest of this word is empty; continue from the next word,
            // which is the next bit one level up.
            level += 1;
            pos = w + 1;
        }
        // Down: the lowest set bit of each word the summary bit points at.
        while level > 0 {
            level -= 1;
            pos = pos * 64 + self.levels[level][pos].trailing_zeros() as usize;
        }
        Some(pos as u32)
    }
}

#[cfg(test)]
mod tests {
    use std::collections::BTreeSet;

    use super::RankSet;

    #[test]
    fn empty_and_boundaries() {
        for len in [0, 1, 63, 64, 65, 4095, 4096, 4097, 262_145] {
            let mut set = RankSet::new(len);
            assert!(set.is_empty());
            assert_eq!(set.next_from(0), None);
            let edges: BTreeSet<u32> = [0, 63, 64, 4095, 4096, 262_144]
                .into_iter()
                .filter(|&r| (r as usize) < len)
                .chain((len > 0).then(|| len as u32 - 1))
                .collect();
            for &r in &edges {
                set.insert(r);
            }
            for from in [0, 1, 63, 64, 65, 4095, 4096, 4097, 262_144] {
                let expected = edges.range(from..).next().copied();
                assert_eq!(set.next_from(from), expected, "len {len}, from {from}");
            }
            for &r in &edges {
                set.remove(r);
            }
            assert!(set.is_empty(), "len {len}");
        }
    }

    /// Random inserts, removes and queries against a BTreeSet.
    #[test]
    fn matches_btreeset() {
        let mut state = 1u64;
        let mut next = move || {
            state = state.wrapping_add(0x9e37_79b9_7f4a_7c15);
            let mut z = state;
            z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
            z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
            z ^ (z >> 31)
        };
        for len in [1usize, 64, 65, 5000, 300_000] {
            let mut set = RankSet::new(len);
            let mut model = BTreeSet::new();
            for _ in 0..20_000 {
                let r = (next() % len as u64) as u32;
                match next() % 3 {
                    0 => {
                        set.insert(r);
                        model.insert(r);
                    }
                    1 => {
                        set.remove(r);
                        model.remove(&r);
                    }
                    _ => assert_eq!(set.next_from(r), model.range(r..).next().copied()),
                }
                assert_eq!(set.is_empty(), model.is_empty());
            }
        }
    }
}
