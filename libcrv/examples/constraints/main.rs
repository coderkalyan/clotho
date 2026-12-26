// SPDX-License-Identifier: MIT

//! The 26 constraint benchmarks of real testbenches as models, solved and checked.
//!
//! `cargo run --release --example constraints` runs each problem with the outside
//! values held (`warm`) and with the sequence of its testbench (`changing`), and
//! checks every result with [`Model::accepts`](crv::Model::accepts) after the timed
//! loop. A problem, a mode, a number of calls and a seed select one run:
//! `-- h01 changing 1000 1`. It exits with an error if a result is wrong.
//!
//! Where `PERF_CTL` and `PERF_ACK` name the FIFOs of `perf stat --control`, events
//! are counted only during the timed loop.
//!
//! What the library cannot express is left out of the models and said at each
//! problem: `dist` weights (the values that `dist` lists stay as `inside`), `soft`
//! constraints and vectors over 64 bits, which are split. An array whose size is
//! random is solved in two calls, first the size and then the elements, one model
//! for each size, which is the order in which 18.5.9 and 18.4 solve them.

// A list of one range is what `inside` takes.
#![allow(clippy::single_range_in_vec_init)]

mod build;
mod hard;
mod typical;

use std::fs::{File, OpenOptions};
use std::io::{BufRead, BufReader, Write};
use std::process::ExitCode;
use std::time::Instant;

use crv::{ModelId, Part, SolveError, Solver, Value};

use crate::build::{Built, Ranges};

/// The number of the calls before the timed ones, with the values held, so that what
/// a solver keeps is there.
const WARM_UP: u64 = 1000;
/// The `it` of the testbench at which the outside values are held.
const HELD: u64 = 479;

/// One `randomize()` of a problem, for the `it`th iteration of its testbench.
pub(crate) type Call = Box<dyn FnMut(&mut Harness, u64) -> Result<(), Fail>>;

/// Why a call did not succeed.
#[derive(Debug)]
pub(crate) enum Fail {
    NoSolution,
    Error(SolveError),
}

/// A model of the solver with what a call of it needs.
#[derive(Clone)]
pub(crate) struct Handle {
    id: ModelId,
    variables: usize,
    /// The variables that are outside values, in the order they were made.
    knowns: Vec<usize>,
}

/// What the check needs of one result.
struct Result_ {
    model: ModelId,
    start: usize,
    end: usize,
}

/// The solver, the random words and the results of a run.
pub(crate) struct Harness {
    solver: Solver,
    /// The declared values of each model, at its index.
    declared: Vec<Vec<(usize, Ranges)>>,
    random: u64,
    values: Vec<Value>,
    enabled: [bool; 1],
    /// The values of all results one after the other, and what each was given.
    solutions: Vec<u64>,
    given: Vec<Value>,
    results: Vec<Result_>,
    approximate: u64,
}

impl Harness {
    fn new(seed: u64) -> Harness {
        Harness {
            solver: Solver::new(),
            declared: Vec::new(),
            random: seed,
            values: Vec::new(),
            enabled: [true],
            solutions: Vec::new(),
            given: Vec::new(),
            results: Vec::new(),
            approximate: 0,
        }
    }

    /// Gives `built` to the solver.
    pub(crate) fn add(&mut self, built: Built) -> Handle {
        let variables = built.variables;
        let id = self.solver.add(built.model);
        debug_assert_eq!(id.index(), self.declared.len());
        self.declared.push(built.declared);
        Handle {
            id,
            variables,
            knowns: built.knowns,
        }
    }

    /// Solves `handle` with these outside values, one per variable made with
    /// [`known`](build::M::known), and returns where the solution starts in
    /// [`value`](Self::value).
    pub(crate) fn solve(&mut self, handle: &Handle, outside: &[u64]) -> Result<usize, Fail> {
        assert_eq!(outside.len(), handle.knowns.len(), "outside values");
        self.values.clear();
        self.values.resize(handle.variables, Value::Random);
        for (&at, &value) in handle.knowns.iter().zip(outside) {
            self.values[at] = Value::Known(value);
        }
        let part = Part {
            model: handle.id,
            values: &self.values,
            enabled: &self.enabled,
            links: &[],
        };
        let state = &mut self.random;
        let mut random = || {
            // SplitMix64.
            *state = state.wrapping_add(0x9e37_79b9_7f4a_7c15);
            let mixed = (*state ^ (*state >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
            let mixed = (mixed ^ (mixed >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
            mixed ^ (mixed >> 31)
        };
        match self.solver.solve(&[part], &mut random) {
            Ok(Some(solution)) => {
                let start = self.solutions.len();
                self.approximate += u64::from(solution.approximate.any());
                self.solutions.extend_from_slice(solution.values);
                self.given.extend_from_slice(&self.values);
                self.results.push(Result_ {
                    model: handle.id,
                    start,
                    end: self.solutions.len(),
                });
                Ok(start)
            }
            Ok(None) => Err(Fail::NoSolution),
            Err(error) => Err(Fail::Error(error)),
        }
    }

    /// The value at `at` of the solutions.
    pub(crate) fn value(&self, at: usize) -> u64 {
        self.solutions[at]
    }

    fn forget(&mut self) {
        self.solutions.clear();
        self.given.clear();
        self.results.clear();
        self.approximate = 0;
    }

    /// The number of results that are wrong.
    fn wrong(&self) -> usize {
        let wrong = |result: &&Result_| {
            let values = &self.solutions[result.start..result.end];
            let given = &self.given[result.start..result.end];
            let kept = values
                .iter()
                .zip(given)
                .all(|(&value, &given)| match given {
                    Value::Known(known) => known == value,
                    _ => true,
                });
            let declared = self.declared[result.model.index()]
                .iter()
                .all(|(at, ranges)| ranges.iter().any(|range| range.contains(&values[*at])));
            !(kept && declared && self.solver.model(result.model).accepts(values))
        };
        self.results.iter().filter(wrong).count()
    }
}

/// A benchmark: its name, whether its testbench changes outside values, and how to
/// set it up.
pub(crate) struct Problem {
    name: &'static str,
    changes: bool,
    setup: fn(&mut Harness) -> Call,
}

pub(crate) const fn problem(
    name: &'static str,
    changes: bool,
    setup: fn(&mut Harness) -> Call,
) -> Problem {
    Problem {
        name,
        changes,
        setup,
    }
}

/// The FIFOs that turn event counting of `perf stat` on and off.
struct Counter(Option<(File, BufReader<File>)>);

impl Counter {
    fn new() -> std::io::Result<Counter> {
        let (Ok(control), Ok(ack)) = (std::env::var("PERF_CTL"), std::env::var("PERF_ACK")) else {
            return Ok(Counter(None));
        };
        let control = OpenOptions::new().write(true).open(control)?;
        let ack = BufReader::new(File::open(ack)?);
        Ok(Counter(Some((control, ack))))
    }

    fn set(&mut self, command: &str) -> std::io::Result<()> {
        if let Some((control, ack)) = &mut self.0 {
            writeln!(control, "{command}")?;
            ack.read_line(&mut String::new())?;
        }
        Ok(())
    }
}

/// Runs `calls` calls and prints a line about them. Returns the number of wrong
/// results.
fn run(problem: &Problem, changing: bool, calls: u64, seed: u64) -> std::io::Result<usize> {
    let mut harness = Harness::new(seed);
    let mut call = (problem.setup)(&mut harness);
    if !changing {
        for _ in 0..WARM_UP {
            // Failures show in the timed calls.
            let _ = call(&mut harness, HELD);
            harness.forget();
        }
    }
    let mut counter = Counter::new()?;
    let (mut ok, mut no_solution, mut limit, mut error) = (0u64, 0u64, 0u64, 0u64);
    counter.set("enable")?;
    let start = Instant::now();
    for it in 0..calls {
        match call(&mut harness, if changing { it } else { HELD }) {
            Ok(()) => ok += 1,
            Err(Fail::NoSolution) => no_solution += 1,
            Err(Fail::Error(SolveError::LimitReached)) => limit += 1,
            Err(Fail::Error(_)) => error += 1,
        }
    }
    let time = start.elapsed();
    counter.set("disable")?;
    let wrong = harness.wrong();
    let per_call = time.as_secs_f64() * 1e6 / calls.max(1) as f64;
    println!(
        "{:<9} {:<8} calls {calls} ok {ok} unsat {no_solution} limit {limit} error {error} \
         approximate {} wrong {wrong} us/call {per_call:.2}",
        problem.name,
        if changing { "changing" } else { "warm" },
        harness.approximate,
    );
    Ok(wrong)
}

fn main() -> ExitCode {
    let mut arguments = std::env::args().skip(1);
    let name = arguments.next();
    let mode = arguments.next();
    let mut number = |default| {
        arguments
            .next()
            .map_or(default, |text| text.parse().expect("a number"))
    };
    let calls = number(1000);
    let seed = number(1);

    let problems: Vec<Problem> = typical::PROBLEMS
        .into_iter()
        .chain(hard::PROBLEMS)
        .collect();
    let mut wrong = 0;
    let mut found = false;
    for problem in &problems {
        if name
            .as_deref()
            .is_some_and(|name| name != "all" && name != problem.name)
        {
            continue;
        }
        found = true;
        for changing in [false, true] {
            let selected = mode
                .as_deref()
                .is_none_or(|mode| mode == if changing { "changing" } else { "warm" });
            // Without outside values that change, both runs would be the same calls.
            if selected && (mode.is_some() || !changing || problem.changes) {
                wrong += run(problem, changing, calls, seed).expect("perf's FIFOs");
            }
        }
    }
    if !found {
        eprintln!("no such problem");
    }
    if found && wrong == 0 {
        ExitCode::SUCCESS
    } else {
        ExitCode::FAILURE
    }
}
