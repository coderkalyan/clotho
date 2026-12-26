// SPDX-License-Identifier: MIT

//! The models of the parts of a call as one model.

use crate::fields::Fields;
use crate::model::{Model, ModelBuilder};
use crate::request::{Link, ModelId, Part};

/// What joining the parts of a call gives. It depends only on the models and the links
/// of the parts.
#[derive(Clone, Debug)]
pub(crate) struct Joined {
    /// The variables are those of the parts in order, the linked ones left out, the
    /// blocks and constraints those of the parts in order.
    pub(crate) model: Model,
    /// For each variable of each part, in order, its number in [`model`](Self::model).
    /// New numbers come in ascending order.
    pub(crate) variables: Vec<usize>,
    /// [`model`](Self::model) with its variables split, if any can be.
    pub(crate) fields: Option<Fields>,
}

/// Joins the `models` of the `parts`. Panics if a link is not as [`Link`] requires.
pub(crate) fn join<'a>(model_of: impl Fn(ModelId) -> &'a Model, parts: &[Part]) -> Joined {
    let mut builder = ModelBuilder::new();
    let mut variables = Vec::new();
    // Where the variables of each part start in `variables`.
    let mut starts: Vec<usize> = Vec::with_capacity(parts.len());
    for part in parts {
        let model = model_of(part.model);
        check(&model_of, &parts[..starts.len()], model, part.links);
        let appended = builder.append(model, |variable, own| {
            let at = part
                .links
                .binary_search_by_key(&variable, |link| link.variable);
            let link = part.links[at.ok()?];
            Some(match starts.get(link.part) {
                Some(start) => variables[start + link.other],
                None => own[link.other],
            })
        });
        starts.push(variables.len());
        variables.extend(appended);
    }
    let model = builder.finish();
    let fields = Fields::of(&model);
    Joined {
        model,
        variables,
        fields,
    }
}

/// Panics unless the `links` of a part with `model` after the parts `earlier` are as
/// [`Part::links`] and [`Link`] require.
fn check<'a>(
    model_of: &impl Fn(ModelId) -> &'a Model,
    earlier: &[Part],
    model: &Model,
    links: &[Link],
) {
    let ascending = links
        .windows(2)
        .all(|two| two[0].variable < two[1].variable);
    assert!(ascending, "links are not in ascending order of variable");
    for &Link {
        variable,
        part,
        other,
    } in links
    {
        assert!(
            part < earlier.len() || part == earlier.len() && other < variable,
            "a link to part {part}, not to an earlier part or an earlier variable of its own"
        );
        let target = earlier.get(part).map_or(model, |to| model_of(to.model));
        let (from, to) = (model.variables(), target.variables());
        assert!(
            variable < from.len() && other < to.len(),
            "a link from or to a variable that does not exist"
        );
        let (from, to) = (model.width(from[variable]), target.width(to[other]));
        assert!(
            from == to,
            "a link between widths {} and {}",
            from.bits(),
            to.bits()
        );
    }
}

#[cfg(test)]
pub(crate) mod tests;
