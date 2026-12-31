// SPDX-License-Identifier: MIT

//! Solving.

use std::ffi::{CString, c_char, c_void};
use std::ptr;

use crv::{
    Borrowed, Call, CallPart, Cause, Link, Member, Model, Part, PartConstraint, RandomSource,
    Reached, SoftOutcome, Solution, SolveError, Solver, Value,
};

use crate::{Handle, array, enter, free, give};

/// What a call says about a variable.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvValueKind {
    /// The solver chooses it.
    Random,
    /// It has the given value, which has to fit the width of the variable.
    Known,
    /// Evaluating it failed: an x or z bit, a division by zero.
    Error,
    /// There is no value: a missing array element, a null handle. As an error,
    /// except that a soft constraint that reads it after `soft`, and no error of
    /// the other kind, is discarded.
    Missing,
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

/// Makes a list of a part, and those on the same members (crv_builder_list_over), have
/// the members of a list of an earlier part, as the iterations of a loop read one array.
/// It is as if the part had members of its own that are those parts over again, without
/// giving them. The list it borrows from has members of its own, or none, and the
/// borrowing list has only those. A borrow is refused where a part would wait for
/// itself: a part does not borrow a list that it is a member of, directly or through
/// other members.
#[repr(C)]
pub struct CrvBorrowed {
    /// The number of the list in the part that borrows.
    pub list: u32,
    /// The number of the part with the members in the call, from 0: an earlier one.
    pub part: u32,
    /// The number of the list in that part's model.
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
    /// What comes before the priority of each soft constraint and disable soft of
    /// the part: its place among the parts.
    pub priority: *const u32,
    /// The number of elements of `priority`.
    pub priority_count: usize,
    /// For crv_call_solve, a number that stands for this part in every solve of the
    /// call, as for one object's class or one iteration of one of its loops. Two parts
    /// of one solve differ in it, also parts of different objects; a repeated one is
    /// a mistake of the caller.
    pub key: u64,
    /// For crv_call_solve, the variables whose values this solve chooses for good,
    /// the sizes of arrays. A solve with none is the last one of its call.
    pub sizes: *const u32,
    /// The number of elements of `sizes`.
    pub size_count: usize,
    /// Whether the outputs of the part are one member of a list of an earlier part,
    /// as one element of an array that a constraint reads as a whole. The members of
    /// a list are in the order of their parts.
    pub member: bool,
    /// The number of the part with the list in the call, from 0, for a member.
    pub member_part: u32,
    /// The number of the list in that part's model, for a member.
    pub member_list: u32,
    /// The lists of this part that have the members of a list of an earlier part, at
    /// most one for each set of members.
    pub borrowed: *const CrvBorrowed,
    /// The number of elements of `borrowed`.
    pub borrowed_count: usize,
}

/// A constraint of one part of a call.
#[repr(C)]
pub struct CrvConstraint {
    /// The number of the part in the call, from 0.
    pub part: u32,
    /// The number of the constraint in that part's model.
    pub constraint: u32,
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
    /// The arguments do not fit the model, or the library failed. The solver can then
    /// only be freed; crv_solver_error says what happened.
    InternalError,
    /// The `solve before` orderings that count in the call are circular: the block
    /// `block` of part `part` has one of them.
    CircularOrder,
}

/// What became of a soft constraint in a call.
#[repr(u32)]
#[derive(Clone, Copy)]
pub enum CrvSoftOutcome {
    /// It is required: it holds wherever its guard is true and no `disable soft`
    /// applies.
    Kept,
    /// Discarded: it contradicts the constraints and the stronger soft ones.
    Conflict,
    /// Discarded: there is no value for something it reads.
    Missing,
    /// Discarded by a disable soft.
    Disabled,
    /// Discarded without proof: no solution with it was found within the limits, which
    /// past the limit of the call (crv_result.past_limit) allow no search.
    Undecided,
}

/// A soft constraint of a call and what became of it.
#[repr(C)]
pub struct CrvSoft {
    /// The number of the part in the call, from 0.
    pub part: u32,
    /// The number of the constraint in that part's model.
    pub constraint: u32,
    /// Whether it holds, and if not, why.
    pub outcome: CrvSoftOutcome,
}

/// The result of crv_solver_solve.
#[repr(C)]
pub struct CrvResult {
    /// How the call ended.
    pub status: CrvStatus,
    /// The number of the part with the invalid constraint or the circular order, for
    /// those statuses.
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
    /// If solved, false if the solutions have the probabilities of 18.5: all equally
    /// likely without a `dist`. True if the values are legal but only roughly as
    /// likely as that: the exact draws ran out of work for some variables, which can
    /// be far from it, as for long chains of comparisons, or `weights` says why.
    pub approximate: bool,
    /// The distributions whose weights are only roughly followed, or not at all:
    /// constraints connect their variables, and their items were chosen by the
    /// product of their weights; no items with a solution were found within the
    /// limits; or what an earlier solve of the call chose for them was given up.
    /// Valid until the next call on the solver; null for none.
    pub weights: *const CrvConstraint,
    /// The number of elements of `weights`.
    pub weight_count: usize,
    /// For an approximate solution, the constraints on such variables: for each group
    /// of variables, those that the most tries missed first. Valid until the next
    /// call on the solver; null for no constraints.
    pub constraints: *const CrvConstraint,
    /// The number of elements of `constraints`.
    pub constraint_count: usize,
    /// If solved, each soft constraint in force whose guard is not false, the
    /// strongest first. Valid until the next call on the solver; null for none.
    pub soft: *const CrvSoft,
    /// The number of elements of `soft`.
    pub soft_count: usize,
    /// For a circular order, a block of that part's model with an ordering on the
    /// circle.
    pub block: u32,
    /// If solved, true if the call as a whole was too hard: the groups of
    /// variables drawn took so much work that later ones have lost weights of
    /// distributions, orderings or soft constraints without a search for what they
    /// ask. The result is then approximate.
    pub past_limit: bool,
}

impl CrvResult {
    /// A result with neither constraints nor values.
    fn of(status: CrvStatus) -> CrvResult {
        CrvResult {
            status,
            part: 0,
            constraint: 0,
            values: ptr::null(),
            value_count: 0,
            approximate: false,
            weights: ptr::null(),
            weight_count: 0,
            constraints: ptr::null(),
            constraint_count: 0,
            soft: ptr::null(),
            soft_count: 0,
            block: 0,
            past_limit: false,
        }
    }

    /// The result of a call that ended as `solved`, which keeps the constraints that
    /// it names in `named` and those of its weights in `weighed`.
    fn from(
        solved: Result<Option<Solution>, SolveError>,
        named: &mut Vec<CrvConstraint>,
        weighed: &mut Vec<CrvConstraint>,
        soft: &mut Vec<CrvSoft>,
    ) -> CrvResult {
        let name = |named: &mut Vec<CrvConstraint>, constraints: &[PartConstraint]| {
            named.clear();
            named.extend(constraints.iter().map(|each| CrvConstraint {
                // A call has fewer than 2^32 parts, and a model fewer constraints, as
                // its bytes store them.
                part: each.part as u32,
                constraint: each.constraint.index() as u32,
            }));
            let first = match named.is_empty() {
                true => ptr::null(),
                false => named.as_ptr(),
            };
            (first, named.len())
        };
        match solved {
            Ok(Some(solution)) => {
                soft.clear();
                soft.extend(solution.soft.iter().map(|each| CrvSoft {
                    part: each.constraint.part as u32,
                    constraint: each.constraint.constraint.index() as u32,
                    outcome: match each.outcome {
                        SoftOutcome::Kept => CrvSoftOutcome::Kept,
                        SoftOutcome::Conflict => CrvSoftOutcome::Conflict,
                        SoftOutcome::Missing => CrvSoftOutcome::Missing,
                        SoftOutcome::Disabled => CrvSoftOutcome::Disabled,
                        SoftOutcome::Undecided => CrvSoftOutcome::Undecided,
                    },
                }));
                let first_soft = match soft.is_empty() {
                    true => ptr::null(),
                    false => soft.as_ptr(),
                };
                let soft_count = soft.len();
                let (constraints, constraint_count) =
                    name(named, solution.approximate.unwrap_or_default());
                let (weights, weight_count) = name(weighed, solution.weights);
                CrvResult {
                    values: solution.values.as_ptr(),
                    value_count: solution.values.len(),
                    approximate: solution.approximate.is_some(),
                    weights,
                    weight_count,
                    constraints,
                    constraint_count,
                    soft: first_soft,
                    soft_count,
                    past_limit: solution.past_limit,
                    ..CrvResult::of(CrvStatus::Solved)
                }
            }
            Ok(None) => CrvResult::of(CrvStatus::NoSolution),
            Err(SolveError::InvalidConstraint { part, constraint }) => CrvResult {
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
    borrowed: Vec<Borrowed>,
    /// The sizes of all parts, one after the other.
    sizes: Vec<usize>,
    /// The model and the number of values, flags and links of each part.
    shapes: Vec<Shape>,
    /// The constraints that the last result names.
    constraints: Vec<CrvConstraint>,
    weights: Vec<CrvConstraint>,
    soft: Vec<CrvSoft>,
    /// The priorities of all parts, one after the other.
    priorities: Vec<u32>,
    /// The message of a panic, after which the solver is not used.
    panic: Option<CString>,
}

/// What [`CrvPart`] says apart from the elements.
struct Shape {
    model: u32,
    values: usize,
    enabled: usize,
    links: usize,
    key: u64,
    sizes: usize,
    priority: usize,
    member: Option<Member>,
    borrowed: usize,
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
        borrowed: Vec::new(),
        sizes: Vec::new(),
        shapes: Vec::new(),
        constraints: Vec::new(),
        weights: Vec::new(),
        soft: Vec::new(),
        priorities: Vec::new(),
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

/// Calls `visit` with `context`, a part with a constraint, a block of its model, a part
/// with a variable and that variable, for each variable that a constraint of an enabled
/// block can depend on in a call that gives the parts these values, as
/// `crv::Solver::reach` says, which also says what `absorb` does. The parts have no
/// links. Returns false, and calls nothing, if the solver cannot be used.
///
/// # Safety
///
/// `solver` is null or from crv_solver_new, not yet freed and not in use. `parts`
/// points to `part_count` parts, whose arrays have as many elements as their counts
/// say. `visit` may be called with `context`. It must not unwind or use the solver.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_solver_reach(
    solver: *mut CrvSolver,
    parts: *const CrvPart,
    part_count: usize,
    absorb: bool,
    visit: Option<unsafe extern "C" fn(*mut c_void, u32, u32, u32, u32)>,
    context: *mut c_void,
) -> bool {
    // SAFETY: the caller's guarantee about the solver, the arrays and `visit`.
    let reached = unsafe {
        enter(solver, |handle| {
            let visit = visit.expect("there is nothing to call");
            handle.load(array(parts, part_count));
            handle.reach(absorb, |at| {
                // A call has fewer than 2^32 parts, and a model fewer blocks and
                // variables.
                visit(
                    context,
                    at.part as u32,
                    at.block as u32,
                    at.variable_part as u32,
                    at.variable as u32,
                )
            });
        })
    };
    reached.is_some()
}

/// The value that `value` says. Panics for a kind that is none.
fn value_of(value: &CrvValue) -> Value {
    const RANDOM: u32 = CrvValueKind::Random as u32;
    const KNOWN: u32 = CrvValueKind::Known as u32;
    const ERROR: u32 = CrvValueKind::Error as u32;
    const MISSING: u32 = CrvValueKind::Missing as u32;
    match value.kind {
        RANDOM => Value::Random,
        KNOWN => Value::Known(value.value),
        ERROR => Value::Error(Cause::Invalid),
        MISSING => Value::Error(Cause::Missing),
        kind => panic!("{kind} is not a kind of value"),
    }
}

/// Draws values that satisfy the enabled constraints of all parts together, all
/// solutions equally likely unless the result says that it is approximate. The parts
/// and their arrays are read before the first call of `next_random`, which returns 64
/// uniform random bits. It must not unwind or use the solver.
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
            let mut random = Random::new(next_random, random_state);
            handle.solve(&mut random)
        })
    };
    let outcome = outcome.unwrap_or(CrvResult::of(CrvStatus::InternalError));
    // SAFETY: the caller gives memory for the result, which may be uninitialized.
    unsafe { result.write(outcome) };
}

/// The caller's source of random bits. One type for every way to solve, so that the
/// solver is compiled once.
struct Random {
    next: unsafe extern "C" fn(*mut c_void) -> u64,
    state: *mut c_void,
}

impl Random {
    /// Panics without `next`.
    ///
    /// # Safety
    ///
    /// `next` may be called with `state` for as long as this is used.
    unsafe fn new(
        next: Option<unsafe extern "C" fn(*mut c_void) -> u64>,
        state: *mut c_void,
    ) -> Random {
        let next = next.expect("no source of random bits");
        Random { next, state }
    }
}

impl RandomSource for Random {
    fn next_u64(&mut self) -> u64 {
        // SAFETY: the guarantee given to `new`.
        unsafe { (self.next)(self.state) }
    }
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
        self.borrowed.clear();
        self.sizes.clear();
        self.priorities.clear();
        self.shapes.clear();
        for part in parts {
            // SAFETY: the caller's guarantee.
            let (values, enabled, links, sizes, priority, borrowed) = unsafe {
                (
                    array(part.values, part.value_count),
                    array(part.enabled, part.enabled_count),
                    array(part.links, part.link_count),
                    array(part.sizes, part.size_count),
                    array(part.priority, part.priority_count),
                    array(part.borrowed, part.borrowed_count),
                )
            };
            self.priorities.extend_from_slice(priority);
            self.sizes.extend(sizes.iter().map(|&size| size as usize));
            self.values.extend(values.iter().map(value_of));
            self.enabled.extend(enabled.iter().map(|&flag| flag != 0));
            self.links.extend(links.iter().map(|link| Link {
                variable: link.variable as usize,
                part: link.part as usize,
                other: link.other as usize,
            }));
            self.borrowed
                .extend(borrowed.iter().map(|borrowed| Borrowed {
                    list: borrowed.list as usize,
                    part: borrowed.part as usize,
                    other: borrowed.other as usize,
                }));
            self.shapes.push(Shape {
                model: part.model,
                values: values.len(),
                enabled: enabled.len(),
                links: links.len(),
                key: part.key,
                sizes: sizes.len(),
                priority: priority.len(),
                member: part.member.then_some(Member {
                    part: part.member_part as usize,
                    list: part.member_list as usize,
                }),
                borrowed: borrowed.len(),
            });
        }
    }

    /// Solves for the arguments that were loaded. Panics if they do not fit the
    /// models.
    fn solve(&mut self, random: &mut Random) -> CrvResult {
        let parts = parts(
            &self.solver,
            &self.shapes,
            &self.values,
            &self.enabled,
            &self.links,
            &self.priorities,
            &self.borrowed,
        );
        CrvResult::from(
            self.solver.solve(&parts, random),
            &mut self.constraints,
            &mut self.weights,
            &mut self.soft,
        )
    }

    /// Walks the constraints of the arguments that were loaded.
    fn reach(&mut self, absorb: bool, visit: impl FnMut(Reached)) {
        let parts = parts(
            &self.solver,
            &self.shapes,
            &self.values,
            &self.enabled,
            &self.links,
            &self.priorities,
            &self.borrowed,
        );
        self.solver.reach(&parts, absorb, visit);
    }

    /// The same for a solve of `call`.
    fn solve_call(&mut self, call: &mut Call, random: &mut Random) -> CrvResult {
        let parts = parts(
            &self.solver,
            &self.shapes,
            &self.values,
            &self.enabled,
            &self.links,
            &self.priorities,
            &self.borrowed,
        );
        let mut sizes = &self.sizes[..];
        let parts: Vec<CallPart> = (parts.iter().zip(&self.shapes))
            .map(|(&part, shape)| {
                let (own, rest) = sizes.split_at(shape.sizes);
                sizes = rest;
                CallPart {
                    part,
                    key: shape.key,
                    sizes: own,
                }
            })
            .collect();
        let solved = call.solve(&mut self.solver, &parts, random);
        CrvResult::from(
            solved,
            &mut self.constraints,
            &mut self.weights,
            &mut self.soft,
        )
    }
}

/// What the solves of one group of parts share, those of a randomize() call that are
/// solved together and have random array sizes. One thread at a time may use it.
pub struct CrvCall {
    call: Call,
}

/// A call that has not solved anything, or null if the library failed. Parts without
/// random array sizes need none: crv_solver_solve solves them.
#[unsafe(no_mangle)]
pub extern "C" fn crv_call_new() -> *mut CrvCall {
    give(|| CrvCall { call: Call::new() })
}

/// Frees a call. Null is allowed.
///
/// # Safety
///
/// `call` is null or from crv_call_new, not yet freed and not in use.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_call_free(call: *mut CrvCall) {
    // SAFETY: the caller's guarantee.
    unsafe { free(call) }
}

/// One solve of a call, with one solver for all of its solves: as crv_solver_solve,
/// and each part also says its `key` and `sizes`. A solve with sizes leaves out what
/// the sizes are not chosen by, and the next one gives them as known values. The
/// call keeps what it needs of the parts.
///
/// The items of the distributions that constraints connect with a size are chosen
/// with it; the later solves take them, and the values that the conditions, weights
/// and bounds had then. The result is approximate also where a solve has had to give
/// these up. A call whose result is not solved is over.
///
/// The status is CRV_STATUS_INTERNAL_ERROR for a soft constraint over an array size
/// that a solve with sizes discards, or that a later solve cannot keep: what holds at
/// some size is not probed yet.
///
/// # Safety
///
/// `call` is null or from crv_call_new, not yet freed and not in use, and the rest is
/// as for crv_solver_solve.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn crv_call_solve(
    call: *mut CrvCall,
    solver: *mut CrvSolver,
    parts: *const CrvPart,
    part_count: usize,
    next_random: Option<unsafe extern "C" fn(*mut c_void) -> u64>,
    random_state: *mut c_void,
    result: *mut CrvResult,
) {
    // SAFETY: the caller's guarantee about the handles, the arrays and the callback.
    let outcome = unsafe {
        enter(solver, |handle| {
            let call = call.as_mut().expect("there is no call");
            handle.load(array(parts, part_count));
            let mut random = Random::new(next_random, random_state);
            handle.solve_call(&mut call.call, &mut random)
        })
    };
    let outcome = outcome.unwrap_or(CrvResult::of(CrvStatus::InternalError));
    // SAFETY: the caller gives memory for the result, which may be uninitialized.
    unsafe { result.write(outcome) };
}

/// The parts that the loaded arguments are. Panics for a model that the solver does
/// not have.
fn parts<'a>(
    solver: &Solver,
    shapes: &[Shape],
    mut values: &'a [Value],
    mut enabled: &'a [bool],
    mut links: &'a [Link],
    mut priorities: &'a [u32],
    mut borrowed: &'a [Borrowed],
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
        let (own_priority, rest) = priorities.split_at(shape.priority);
        priorities = rest;
        let (own_borrowed, rest) = borrowed.split_at(shape.borrowed);
        borrowed = rest;
        parts.push(Part {
            model: model.unwrap_or_else(|| panic!("no model has the number {}", shape.model)),
            values: own_values,
            enabled: own_enabled,
            links: own_links,
            priority: own_priority,
            member: shape.member,
            borrowed: own_borrowed,
        });
    }
    parts
}
