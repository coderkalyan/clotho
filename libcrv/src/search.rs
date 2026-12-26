// SPDX-License-Identifier: MIT

//! The groups of a narrowed problem that are over some of its variables.

use crate::model::Expr;
use crate::narrow::Group;

/// Keeps the groups that are made of some of `variables`.
pub(crate) fn keep_of(groups: &mut Vec<Group>, variables: &[Expr]) {
    groups.retain(|group| {
        let first = group.variables[0].index();
        variables
            .binary_search_by_key(&first, |v| v.index())
            .is_ok()
    });
}
