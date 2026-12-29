// SPDX-License-Identifier: MIT

//! Solving.

use std::ffi::{CString, c_char, c_void};
use std::ptr;

use crv::{Link, Model, Part, SolveError, Solver, Value};

use crate::{Handle, array, enter, free, give};

/// What a call says about a variable.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvValueKind {
    /// The solver chooses it.
    Random,
    /// It has the given value, which has to fit the width of the variable.
    Known,
    /// Evaluating it failed.
    Error,
}

/// One variable's part of a call.
#[repr(C)]
pub struct CrvValue {
    /// A crv_value_kind.
    pub kind: u32,
    /// The value of a known variable; ignored otherwise.
    pub value: u64,
}

/// Makes a variable of a part the same as one before it in the call: of an earlier
/// part, as an inline constraint refers to a variable of the object, or of the same
/// part, as two handles can turn out to refer to one object. Both have the same width.
///
/// The two are one variable: the constraints and the declared values of both apply to
/// it, its value in the call is that of the one before, and what the values say about
/// the linked one is ignored.
#[repr(C)]
pub struct CrvLink {
    /// The number of the variable in the part that has the link.
    pub variable: u32,
    /// The number of the part in the call, from 0: an earlier one, or that of the link
    /// itself, with `other` below `variable`.
    pub part: u32,
    /// The number of the variable in that part.
    pub other: u32,
}

/// One of the models that a call solves together, with the call's values for it.
#[repr(C)]
pub struct CrvPart {
    /// The number that crv_solver_add gave.
    pub model: u32,
    /// One element per variable, in the order they were made.
    pub values: *const CrvValue,
    /// The number of elements of `values`.
    pub value_count: usize,
    /// One element per block, in the order they were made; the constraints of a
    /// block are in force if its element is not 0.
    pub enabled: *const u8,
    /// The number of elements of `enabled`.
    pub enabled_count: usize,
    /// The variables that are the same as variables of earlier parts, or as earlier
    /// variables of this one, at most one link for each, in ascending order of
    /// `variable`.
    pub links: *const CrvLink,
    /// The number of elements of `links`.
    pub link_count: usize,
}

/// How a call ended.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvStatus {
    /// There are values.
    Solved,
    /// No values satisfy the constraints.
    NoSolution,
    /// Evaluating a constraint fails whatever the random variables are.
    InvalidConstraint,
    /// No solution was found within the limit of work, and none was ruled out.
    LimitReached,
    /// The arguments do not fit the model, or the library failed. The solver can then
    /// only be freed; crv_solver_error says what happened.
    InternalError,
}

/// A constraint of a part of a call.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct CrvConstraintRef {
    /// The number of the part, from 0.
    pub part: u32,
    /// The number of the constraint in that part's model.
    pub constraint: u32,
}

/// The result of crv_solver_solve.
#[repr(C)]
pub struct CrvResult {
    /// How the call ended.
    pub status: CrvStatus,
    /// The number of the part with the invalid constraint for that status, and for
    /// LimitReached that of the distribution whose draw ran out of work, or
    /// UINT32_MAX if none did.
    pub part: u32,
    /// The number of that constraint in the part's model, or UINT32_MAX.
    pub constraint: u32,
    /// If solved, one value per variable of each part: those of the first part in the
    /// order they were made, then those of the second, and so on. A linked variable
    /// has the value of the one it is. Valid until the next call on the solver; null
    /// otherwise.
    pub values: *const u64,
    /// The number of elements of `values`.
    pub value_count: usize,
    /// If solved, the soft constraints that the call left out (18.5.13), by part and
    /// number: those that cannot be kept, that are false on known values, and that a
    /// `disable soft` covers, under a random condition where the values have it 1.
    /// Valid until the next call on the solver; null if there are none.
    pub left_out: *const CrvConstraintRef,
    /// The number of elements of `left_out`.
    pub left_out_count: usize,
}

impl CrvResult {
    /// A result with neither a constraint nor values.
    fn of(status: CrvStatus) -> CrvResult {
        CrvResult {
            status,
            part: 0,
            constraint: 0,
            values: ptr::null(),
            value_count: 0,
            left_out: ptr::null(),
            left_out_count: 0,
        }
    }
}

/// A solver of the models it has been given. One thread at a time may use it.
pub struct CrvSolver {
    solver: Solver,
    /// The arguments of a call as `crv` takes them, the elements of all parts one
    /// after the other, kept to reuse the allocations.
    values: Vec<Value>,
    enabled: Vec<bool>,
    links: Vec<Link>,
    /// The model and the number of values, flags and links of each part.
    shapes: Vec<Shape>,
    /// What [`CrvResult::left_out`] points to.
    left_out: Vec<CrvConstraintRef>,
    /// The message of a panic, after which the solver is not used.
    panic: Option<CString>,
}

/// What [`CrvPart`] says apart from the elements.
struct Shape {
    model: u32,
    values: usize,
    enabled: usize,
    links: usize,
}

impl Handle for CrvSolver {
    fn panic(&mut self) -> &mut Option<CString> {
        &mut self.panic
    }
}

/// A solver without models, or null if the library failed.
#[unsafe(no_mangle)]
pub extern "C" fn crv_solver_new() -> *mut CrvSolver {
    give(|| CrvSolver {
        solver: Solver::new(),
        values: Vec::new(),
        enabled: Vec::new(),
        links: Vec::new(),
        shapes: Vec::new(),
        left_out: Vec::new(),
        panic: None,
    })
}

/// Gives the solver the model that crv_builder_finish gave these bytes for, and writes
/// its number, from 0 in the order of these calls. Returns false, and writes nothing,
/// if the solver cannot be used. Bytes that are not those of a model are a mistake of
/// the caller and make it so; crv_solver_error says why.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use. `bytes`
/// points to `length` bytes and `model` to memory for a number.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_add(
    solver: *mut CrvSolver,
    bytes: *const u8,
    length: usize,
    model: *mut u32,
) -> bool {
    // SAFETY: the caller's guarantee about the solver, the bytes and the number.
    let added = unsafe {
        enter(solver, |handle| {
            let id = handle.solver.add(Model::from_bytes(array(bytes, length)));
            model.write(u32::try_from(id.index()).expect("too many models"));
        })
    };
    added.is_some()
}

/// Frees a solver. Null is allowed.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_free(solver: *mut CrvSolver) {
    // SAFETY: the caller's guarantee.
    unsafe { free(solver) }
}

/// Why the solver cannot be used, or null if it can. The text is valid until the
/// solver is freed.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_error(solver: *const CrvSolver) -> *const c_char {
    // SAFETY: the caller's guarantee.
    match unsafe { solver.as_ref() } {
        None => c"there is no solver".as_ptr(),
        Some(solver) => solver
            .panic
            .as_ref()
            .map_or(ptr::null(), |text| text.as_ptr()),
    }
}

/// Calls `visit` with `context`, a block of a model and a variable, for each variable that
/// a constraint of an enabled block can depend on in a call that gives the model's
/// variables `values`, as `crv::Solver::reach` says, which also says what `absorb` does.
/// `enabled` has a flag, 0 or 1, for each block. Returns false, and calls nothing, if the
/// solver cannot be used.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use. `values`
/// points to `value_count` values and `enabled` to `block_count` flags. `visit` may be
/// called with `context`. It must not unwind or use the solver.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_reach(
    solver: *mut CrvSolver,
    model: u32,
    values: *const CrvValue,
    value_count: usize,
    enabled: *const u8,
    block_count: usize,
    absorb: bool,
    visit: Option<unsafe extern "C" fn(*mut c_void, u32, u32)>,
    context: *mut c_void,
) -> bool {
    // SAFETY: the caller's guarantee about the solver, the arrays and `visit`.
    let reached = unsafe {
        enter(solver, |handle| {
            let visit = visit.expect("there is nothing to call");
            let id = handle
                .solver
                .model_id(model)
                .expect("no model has this number");
            handle.values.clear();
            handle
                .values
                .extend(array(values, value_count).iter().map(value_of));
            handle.enabled.clear();
            handle
                .enabled
                .extend(array(enabled, block_count).iter().map(|&flag| flag != 0));
            handle.solver.reach(
                id,
                &handle.values,
                &handle.enabled,
                absorb,
                |block, variable| visit(context, block as u32, variable as u32),
            );
        })
    };
    reached.is_some()
}

/// The value that `value` says. Panics for a kind that is none.
fn value_of(value: &CrvValue) -> Value {
    const RANDOM: u32 = CrvValueKind::Random as u32;
    const KNOWN: u32 = CrvValueKind::Known as u32;
    const ERROR: u32 = CrvValueKind::Error as u32;
    match value.kind {
        RANDOM => Value::Random,
        KNOWN => Value::Known(value.value),
        ERROR => Value::Error,
        kind => panic!("{kind} is not a kind of value"),
    }
}

/// Draws values that satisfy the enabled constraints of all parts together, all
/// solutions equally likely but for what a
/// `dist` weighs. The parts and their arrays are read before the first call
/// of `next_random`, which returns 64 uniform random bits. It must not unwind or use
/// the solver.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use. `parts`
/// points to `part_count` parts, whose arrays have as many elements as their counts
/// say. `next_random` may be called with `random_state`. `result` points to memory for
/// a crv_result.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_solve(
    solver: *mut CrvSolver,
    parts: *const CrvPart,
    part_count: usize,
    next_random: Option<unsafe extern "C" fn(*mut c_void) -> u64>,
    random_state: *mut c_void,
    result: *mut CrvResult,
) {
    // SAFETY: the caller's guarantee about the solver, the arrays and the callback.
    let outcome = unsafe {
        enter(solver, |handle| {
            handle.load(array(parts, part_count));
            let next_random = next_random.expect("no source of random bits");
            handle.solve(&mut move || next_random(random_state))
        })
    };
    let outcome = outcome.unwrap_or(CrvResult::of(CrvStatus::InternalError));
    // SAFETY: the caller gives memory for the result, which may be uninitialized.
    unsafe { result.write(outcome) };
}

impl CrvSolver {
    /// Converts the arguments of a call. Panics for a kind that is none.
    ///
    /// # Safety
    ///
    /// The arrays of the parts have as many elements as their counts say.
    unsafe fn load(&mut self, parts: &[CrvPart]) {
        self.values.clear();
        self.enabled.clear();
        self.links.clear();
        self.shapes.clear();
        for part in parts {
            // SAFETY: the caller's guarantee.
            let (values, enabled, links) = unsafe {
                (
                    array(part.values, part.value_count),
                    array(part.enabled, part.enabled_count),
                    array(part.links, part.link_count),
                )
            };
            self.values.extend(values.iter().map(value_of));
            self.enabled.extend(enabled.iter().map(|&flag| flag != 0));
            self.links.extend(links.iter().map(|link| Link {
                variable: link.variable as usize,
                part: link.part as usize,
                other: link.other as usize,
            }));
            self.shapes.push(Shape {
                model: part.model,
                values: values.len(),
                enabled: enabled.len(),
                links: links.len(),
            });
        }
    }

    /// Solves for the arguments that were loaded. Panics if they do not fit the
    /// models.
    fn solve(&mut self, random: &mut impl FnMut() -> u64) -> CrvResult {
        let parts = parts(
            &self.solver,
            &self.shapes,
            &self.values,
            &self.enabled,
            &self.links,
        );
        let mut result = CrvResult::from(self.solver.solve(&parts, random));
        self.left_out.clear();
        // As the part and constraint of an error are, these fit.
        let left_out = self.solver.left_out().iter();
        self.left_out
            .extend(left_out.map(|&(part, constraint)| CrvConstraintRef {
                part: part as u32,
                constraint: constraint.index() as u32,
            }));
        if !self.left_out.is_empty() {
            result.left_out = self.left_out.as_ptr();
            result.left_out_count = self.left_out.len();
        }
        result
    }
}

/// The parts that the loaded arguments are. Panics for a model that the solver does
/// not have.
fn parts<'a>(
    solver: &Solver,
    shapes: &[Shape],
    mut values: &'a [Value],
    mut enabled: &'a [bool],
    mut links: &'a [Link],
) -> Vec<Part<'a>> {
    let mut parts = Vec::with_capacity(shapes.len());
    for shape in shapes {
        let model = solver.model_id(shape.model);
        let (own_values, rest) = values.split_at(shape.values);
        values = rest;
        let (own_enabled, rest) = enabled.split_at(shape.enabled);
        enabled = rest;
        let (own_links, rest) = links.split_at(shape.links);
        links = rest;
        parts.push(Part {
            model: model.unwrap_or_else(|| panic!("no model has the number {}", shape.model)),
            values: own_values,
            enabled: own_enabled,
            links: own_links,
        });
    }
    parts
}

impl From<Result<Option<&[u64]>, SolveError>> for CrvResult {
    fn from(solved: Result<Option<&[u64]>, SolveError>) -> CrvResult {
        match solved {
            Ok(Some(solution)) => CrvResult {
                values: solution.as_ptr(),
                value_count: solution.len(),
                ..CrvResult::of(CrvStatus::Solved)
            },
            Ok(None) => CrvResult::of(CrvStatus::NoSolution),
            Err(SolveError::InvalidConstraint { part, constraint }) => CrvResult {
                // A call has fewer than 2^32 parts, and a model fewer constraints, as
                // its bytes store them.
                part: part as u32,
                constraint: constraint.index() as u32,
                ..CrvResult::of(CrvStatus::InvalidConstraint)
            },
            Err(SolveError::LimitReached { dist }) => {
                // As above, both fit.
                let (part, constraint) = dist.map_or((u32::MAX, u32::MAX), |(part, constraint)| {
                    (part as u32, constraint.index() as u32)
                });
                CrvResult {
                    part,
                    constraint,
                    ..CrvResult::of(CrvStatus::LimitReached)
                }
            }
        }
    }
}
