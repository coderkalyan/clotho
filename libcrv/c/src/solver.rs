// SPDX-License-Identifier: MIT

//! Solving.

use std::ffi::{CString, c_char, c_void};
use std::ptr;

use crv::{Cycle, CycleState, Link, Model, Part, Solution, SolveError, Solver, Value};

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
    /// A CrvValueKind.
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
    /// The variable orderings in force are circular.
    CircularOrder,
    /// The condition of a `disable soft` is an error.
    InvalidDisable,
}

/// What a `randc` variable keeps from one call to the next, all 0 before its first
/// draw. Clotho's runtime keeps the same for variables without constraints.
#[repr(C)]
pub struct CrvCycleState {
    /// Fixes the order of the values of the cycle; drawn when the cycle starts.
    pub seed: u64,
    /// A hash of the values that the constraints permitted in the last call, or 0 for
    /// all that the declaration allows. The cycle starts over when they differ.
    pub permitted: u64,
    /// With up to 256 declared values, a bit for each ordinal taken in the cycle,
    /// ordinal k being bit k % 64 of used[k / 64]; with more, used[0] is the number of
    /// values that the cycle has passed.
    pub used: [u64; 4],
}

impl CrvCycleState {
    fn load(&self) -> CycleState {
        CycleState {
            seed: self.seed,
            permitted: self.permitted,
            used: self.used,
        }
    }

    fn store(state: CycleState) -> CrvCycleState {
        CrvCycleState {
            seed: state.seed,
            permitted: state.permitted,
            used: state.used,
        }
    }
}

/// A `randc` variable of a call of crv_solver_cycle.
#[repr(C)]
pub struct CrvCycle {
    /// The number of the part in the call, from 0.
    pub part: u32,
    /// The number of the variable in that part.
    pub variable: u32,
    /// What the variable keeps, which the call reads and writes.
    pub state: *mut CrvCycleState,
}

/// The result of crv_solver_solve and crv_solver_cycle.
#[repr(C)]
pub struct CrvResult {
    /// How the call ended.
    pub status: CrvStatus,
    /// The number of the part with the invalid constraint, the circular order or the
    /// invalid `disable soft`, for those statuses.
    pub part: u32,
    /// The number of the invalid constraint in that part's model, for that status.
    pub constraint: u32,
    /// If solved, one value per variable of each part: those of the first part in the
    /// order they were made, then those of the second, and so on. A linked variable
    /// has the value of the one it is. Valid until the next call on the solver; null
    /// otherwise.
    pub values: *const u64,
    /// The number of elements of `values`.
    pub value_count: usize,
    /// For a circular order, the block of that part's model with an ordering on the
    /// cycle; for an invalid `disable soft`, the block that has it.
    pub block: u32,
    /// If solved, whether the values may be drawn with other probabilities than the
    /// variable orderings ask for. They are legal in any case.
    pub approximate: bool,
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
            block: 0,
            approximate: false,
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
    cycles: Vec<Cycle>,
    /// The model and the number of values, flags and links of each part.
    shapes: Vec<Shape>,
    /// The message of a panic, after which the solver is not used.
    panic: Option<CString>,
    /// Why the values of the last solve that found some are approximate, or 0.
    cause: u8,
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
    give(|| {
        Some(CrvSolver {
            solver: Solver::new(),
            values: Vec::new(),
            enabled: Vec::new(),
            links: Vec::new(),
            cycles: Vec::new(),
            shapes: Vec::new(),
            panic: None,
            cause: 0,
        })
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

/// Why the values of the last crv_solver_solve that found some are approximate, a sum
/// of 1 if drawing gave up and took a solution that a search found, 2 if a distribution
/// may not have its weights, and 4 if a soft constraint was dropped without a proof that
/// it cannot be kept. 0 if they are exact, or there is no solver.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_approximate_cause(solver: *const CrvSolver) -> u32 {
    // SAFETY: the caller's guarantee.
    unsafe { solver.as_ref() }.map_or(0, |solver| solver.cause.into())
}

/// Draws values that satisfy the enabled constraints of all parts together, all
/// solutions equally likely. The parts and their arrays are read before the first call
/// of `next_random`, which returns 64 uniform random bits. It must not unwind or use
/// the solver.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use. `parts`
/// points to `part_count` parts, whose arrays have as many elements as their counts
/// say. `next_random` may be called with `random_state`. `result` points to memory for
/// a CrvResult.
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

/// The ordinal, from 0 to `count - 1`, of the next value of a `randc` variable that no
/// constraint is on, whose declaration allows `count` values, from 1 to 2^32: what
/// crv_solver_cycle does for it. The ordinals are those of the declared values in
/// ascending order. `next_random` is called once when a cycle starts, and not
/// otherwise.
///
/// # Safety
///
/// `state` points to a state that may be written, and `next_random` may be called with
/// `random_state`. It must not unwind.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_cycle_next(
    state: *mut CrvCycleState,
    count: u64,
    next_random: Option<unsafe extern "C" fn(*mut c_void) -> u64>,
    random_state: *mut c_void,
) -> u64 {
    let next_random = next_random.expect("no source of random bits");
    // SAFETY: the caller's guarantee about the state and the callback.
    unsafe {
        let mut kept = (*state).load();
        let ordinal = kept.next(count, &mut move || next_random(random_state));
        state.write(CrvCycleState::store(kept));
        ordinal
    }
}

/// Draws the next values of the cycles of `randc` variables, which are solved before
/// the other variables: a constraint that reads a random variable without a cycle, or
/// is soft or has a distribution, takes no part. Writes the state of each cycle, also
/// if there is no solution, when no cycle advances but one starts over if what its
/// constraints permit changed. A later crv_solver_solve takes the values as known.
///
/// The arguments and the result are those of crv_solver_solve, with 0 for every random
/// variable without a cycle. A variable may have up to 2^32 declared values. The status
/// is LimitReached, with the states unchanged, if linked variables have more than 2^16
/// combinations or over 256 values each, or if 2^16 values in a row of a variable of
/// over 256 values fail a constraint that is not a list of ranges.
///
/// # Safety
///
/// As for crv_solver_solve, and `cycles` points to `cycle_count` cycles, or is null if
/// there are none, each with a state that may be written and that no other one has.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_cycle(
    solver: *mut CrvSolver,
    parts: *const CrvPart,
    part_count: usize,
    cycles: *const CrvCycle,
    cycle_count: usize,
    next_random: Option<unsafe extern "C" fn(*mut c_void) -> u64>,
    random_state: *mut c_void,
    result: *mut CrvResult,
) {
    // SAFETY: the caller's guarantee about the solver, the arrays and the callback.
    let outcome = unsafe {
        enter(solver, |handle| {
            handle.load(array(parts, part_count));
            handle.cycles.clear();
            let given = array(cycles, cycle_count);
            handle.cycles.extend(given.iter().map(|cycle| {
                assert!(!cycle.state.is_null(), "a cycle without a state");
                Cycle {
                    part: cycle.part as usize,
                    variable: cycle.variable as usize,
                    state: (*cycle.state).load(),
                }
            }));
            let next_random = next_random.expect("no source of random bits");
            let outcome = handle.cycle(&mut move || next_random(random_state));
            for (cycle, kept) in given.iter().zip(&handle.cycles) {
                cycle.state.write(CrvCycleState::store(kept.state));
            }
            outcome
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
        const RANDOM: u32 = CrvValueKind::Random as u32;
        const KNOWN: u32 = CrvValueKind::Known as u32;
        const ERROR: u32 = CrvValueKind::Error as u32;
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
            self.values
                .extend(values.iter().map(|value| match value.kind {
                    RANDOM => Value::Random,
                    KNOWN => Value::Known(value.value),
                    ERROR => Value::Error,
                    kind => panic!("{kind} is not a kind of value"),
                }));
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
        let solved = self.solver.solve(&parts, random);
        if let Ok(found) = &solved {
            self.cause = found.map_or(0, |solution| solution.approximate.bits());
        }
        CrvResult::from(solved)
    }

    /// [`solve`](Self::solve) for the cycles that were loaded.
    fn cycle(&mut self, random: &mut impl FnMut() -> u64) -> CrvResult {
        let parts = parts(
            &self.solver,
            &self.shapes,
            &self.values,
            &self.enabled,
            &self.links,
        );
        CrvResult::from(self.solver.cycle(&parts, &mut self.cycles, random))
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

impl From<Result<Option<Solution<'_>>, SolveError>> for CrvResult {
    fn from(solved: Result<Option<Solution<'_>>, SolveError>) -> CrvResult {
        match solved {
            Ok(Some(solution)) => CrvResult {
                values: solution.as_ptr(),
                value_count: solution.len(),
                approximate: solution.approximate.any(),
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
            Err(SolveError::CircularOrder { part, block }) => CrvResult {
                // A model has fewer than 2^32 blocks, as its bytes store them.
                part: part as u32,
                block: block.index() as u32,
                ..CrvResult::of(CrvStatus::CircularOrder)
            },
            Err(SolveError::LimitReached) => CrvResult::of(CrvStatus::LimitReached),
            Err(SolveError::InvalidDisable { part, block }) => CrvResult {
                part: part as u32,
                block: block.index() as u32,
                ..CrvResult::of(CrvStatus::InvalidDisable)
            },
        }
    }
}
