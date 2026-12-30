// SPDX-License-Identifier: MIT

//! `solve ... before` (18.5.9): which orderings count in a call, and in which step
//! each variable is solved.
//!
//! An ordering counts while its block is enabled, between those of its variables that
//! are random in the call: a variable that is not passes no order on (18.8, 18.9).
//! Orderings change how likely a solution is, never which values are solutions, so a
//! variable is solved as late as they allow. The *height* of a variable is the length
//! of the longest chain of variables to be solved after it: the greatest is solved
//! first, and those without an ordering have 0 and come last.

use crate::model::{BlockId, Model};

/// The height of each variable of `model`, or nothing if no ordering counts. The
/// error is a block with an ordering on a circle.
///
/// The work is in proportion to the variables named, not to the pairs that they make.
pub(crate) fn heights(
    model: &Model,
    random: impl Fn(usize) -> bool,
    enabled: &[bool],
) -> Result<Vec<u32>, BlockId> {
    // Each ordering is a vertex between its two lists, after the variables: an edge
    // from a variable before it, and one to a variable after it.
    let variables = model.variables().len();
    let mut edges = Vec::new();
    let mut blocks = Vec::new();
    for ordering in model.orderings() {
        if !enabled[ordering.block.index()] {
            continue;
        }
        let counted = |list: &[usize]| list.iter().any(|&variable| random(variable));
        if !counted(&ordering.before) || !counted(&ordering.after) {
            continue;
        }
        let vertex = variables + blocks.len();
        blocks.push(ordering.block);
        let before = ordering.before.iter().filter(|&&v| random(v));
        edges.extend(before.map(|&v| (v, vertex)));
        let after = ordering.after.iter().filter(|&&v| random(v));
        edges.extend(after.map(|&v| (vertex, v)));
    }
    if edges.is_empty() {
        return Ok(Vec::new());
    }
    let vertices = variables + blocks.len();
    // How many of a vertex's successors have no height yet, and its predecessors.
    let mut waiting = vec![0u32; vertices];
    let mut before = vec![Vec::new(); vertices];
    for &(from, to) in &edges {
        waiting[from] += 1;
        before[to].push(from);
    }
    let mut heights = vec![0; vertices];
    let mut ready: Vec<usize> = (0..vertices).filter(|&v| waiting[v] == 0).collect();
    while let Some(to) = ready.pop() {
        for &from in &before[to] {
            // A step is from a variable to an ordering, not on from there.
            let step = u32::from(from < variables);
            heights[from] = heights[from].max(heights[to] + step);
            waiting[from] -= 1;
            if waiting[from] == 0 {
                ready.push(from);
            }
        }
    }
    let Some(mut at) = waiting.iter().position(|&left| left > 0) else {
        heights.truncate(variables);
        return Ok(heights);
    };
    // A vertex that waits has a successor that waits, so following these ends on a
    // circle, which passes through an ordering.
    let mut after = vec![None; vertices];
    for &(from, to) in &edges {
        if waiting[to] > 0 {
            after[from] = Some(to);
        }
    }
    let mut seen = vec![false; vertices];
    while !std::mem::replace(&mut seen[at], true) {
        at = after[at].expect("a successor that waits");
    }
    if at < variables {
        at = after[at].expect("a successor that waits");
    }
    Err(blocks[at - variables])
}

#[cfg(test)]
mod tests;
