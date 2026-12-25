// SPDX-License-Identifier: MIT

//! Solving.

use std::ffi::{CString, c_char, c_void};
use std::ptr;

use crv::{Model, Request, SolveError, Solver, Value};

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
}

/// The result of crv_solver_solve.
#[repr(C)]
pub struct CrvResult {
    /// How the call ended.
    pub status: CrvStatus,
    /// The number of the invalid constraint, for that status, or for a circular order
    /// that of a block with an ordering on the cycle.
    pub constraint: u32,
    /// If solved, one value per variable in the order they were made, valid until the
    /// next call on the solver; null otherwise.
    pub values: *const u64,
}

impl CrvResult {
    /// A result with neither a constraint nor values.
    fn of(status: CrvStatus) -> CrvResult {
        CrvResult {
            status,
            constraint: 0,
            values: ptr::null(),
        }
    }
}

/// A solver of one model. One thread at a time may use it.
pub struct CrvSolver {
    solver: Solver,
    /// The arguments of a call as `crv` takes them, kept to reuse the allocations.
    values: Vec<Value>,
    enabled: Vec<bool>,
    /// The message of a panic, after which the solver is not used.
    panic: Option<CString>,
}

impl Handle for CrvSolver {
    fn panic(&mut self) -> &mut Option<CString> {
        &mut self.panic
    }
}

/// A solver for the model that crv_builder_finish gave these bytes for, or null if
/// they are not those of a model.
///
/// # Safety
///
/// `bytes` points to `length` bytes.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_new(bytes: *const u8, length: usize) -> *mut CrvSolver {
    give(|| {
        // SAFETY: the caller's guarantee.
        let bytes = unsafe { array(bytes, length) };
        let model = Model::from_bytes(bytes).ok()?;
        Some(CrvSolver {
            solver: Solver::new(model),
            values: Vec::new(),
            enabled: Vec::new(),
            panic: None,
        })
    })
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

/// Draws values that satisfy the enabled constraints, all solutions equally likely.
///
/// `values` has one element per variable and `enabled` one per block, in the order
/// they were made; the constraints of a block are in force if its element is not 0.
/// Both are read before the first call of `next_random`.
/// `next_random(random_state)` returns 64 uniform random bits. It must not unwind or
/// use the solver.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use. `values` and
/// `enabled` point to as many elements as their counts say. `next_random` may be
/// called with `random_state`. `result` points to memory for a CrvResult.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_solve(
    solver: *mut CrvSolver,
    values: *const CrvValue,
    value_count: usize,
    enabled: *const u8,
    enabled_count: usize,
    next_random: Option<unsafe extern "C" fn(*mut c_void) -> u64>,
    random_state: *mut c_void,
    result: *mut CrvResult,
) {
    // SAFETY: the caller's guarantee about the solver, the arrays and the callback.
    let outcome = unsafe {
        enter(solver, |handle| {
            handle.load(array(values, value_count), array(enabled, enabled_count));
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
    fn load(&mut self, values: &[CrvValue], enabled: &[u8]) {
        const RANDOM: u32 = CrvValueKind::Random as u32;
        const KNOWN: u32 = CrvValueKind::Known as u32;
        const ERROR: u32 = CrvValueKind::Error as u32;
        self.values.clear();
        self.values
            .extend(values.iter().map(|value| match value.kind {
                RANDOM => Value::Random,
                KNOWN => Value::Known(value.value),
                ERROR => Value::Error,
                kind => panic!("{kind} is not a kind of value"),
            }));
        self.enabled.clear();
        self.enabled.extend(enabled.iter().map(|&flag| flag != 0));
    }

    /// Solves for the arguments that were loaded. Panics if they do not fit the model.
    fn solve(&mut self, random: &mut impl FnMut() -> u64) -> CrvResult {
        let request = Request {
            values: &self.values,
            enabled: &self.enabled,
        };
        match self.solver.solve(request, random) {
            Ok(Some(solution)) => CrvResult {
                values: solution.as_ptr(),
                ..CrvResult::of(CrvStatus::Solved)
            },
            Ok(None) => CrvResult::of(CrvStatus::NoSolution),
            Err(SolveError::InvalidConstraint(constraint)) => CrvResult {
                // A model has fewer than 2^32 constraints, as its bytes store them.
                constraint: constraint.index() as u32,
                ..CrvResult::of(CrvStatus::InvalidConstraint)
            },
            Err(SolveError::CircularOrder(block)) => CrvResult {
                // A model has fewer than 2^32 blocks, as its bytes store them.
                constraint: block.index() as u32,
                ..CrvResult::of(CrvStatus::CircularOrder)
            },
            Err(SolveError::LimitReached) => CrvResult::of(CrvStatus::LimitReached),
            // C callers cannot make a `disable soft` yet.
            Err(SolveError::InvalidDisable(_)) => CrvResult::of(CrvStatus::InternalError),
        }
    }
}
