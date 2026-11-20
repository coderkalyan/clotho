# Update order within one NBA region

How Clotho performs several nonblocking updates of one variable in one time
step, and why it is cheap when there is only one.

## Semantics

LRM 4.6 b): "NBAs shall be performed in the order the statements were
executed". Each NBA is its own update event (4.5 `execute_region`), and each
update wakes the processes sensitive to the object on its own old -> new value
(9.4.2, Table 9-2). So `a <= 1; a <= 0;` from 0 is a posedge and a negedge,
although `a` ends where it started.

Two facts keep the implementation small:

- 4.5 lets every update of the region run before any woken process. A process
  woken once is no longer waiting, so it is not woken twice, and nothing a
  woken process reads depends on the order.
- An occurrence still counts each time: `x <= repeat (2) @(posedge a) v` matures
  on two posedges within one region (9.4.5). So the wake has to happen per
  update. Merging the edge facts of a pass into one wake would undercount.

An intermediate update is observable through an edge wait, an intra-body wait,
a `<= @` or `->> @` trigger, or a level wait of a process with effects. It is not
observable through a level wait of a self-starting process that comb fusion
calls Eligible: a pure, deterministic function of exactly its sensitivity, whose
writes are change-detected, and that has run since its inputs last changed.
Woken by an update the pass then reverts, such a process recomputes what it
already holds; woken by a net change it is woken anyway. Continuous assignments,
port copies and `always_comb` are this kind. (An event net is too, but its
operands go another way; see Expression waits.) An
`always @*` is not self-starting, so until its first wake its outputs need not
reflect its inputs, and it stays an observer.

## Mechanism

The block commit stages one value per scalar target in its shadow and copies it
to the live slot in the NBA region. A target whose intermediate updates
something can observe (`observed_signals`) is `SignalSlot::nba_spill` and gets
two more things:

- A stamp in its shadow: the number of the NBA pass that last staged it. A
  design-wide counter (`clotho.nba_epoch`) holds the current pass number, starts
  at 1 and advances at the start of every NBA and Re-NBA commit, so a stamp
  never needs clearing and a zero stamp never reads as staged.
- A spill record range in the shared `rt_nba_arr_*` buffers (`IdFamily::Spill`).

An NBA whose target's stamp equals the current pass copies the shadow's current
planes, plus the dirty mask for a partial target, into a spill record before it
stages (`emit_nba_spill`); every NBA then writes the stamp. `rt_nba_spill_slot`
lists the buffer the first time it takes a record in a pass. The NBA region,
when the list is non-empty, replays each listed signal's records in staging
order before the block chain, each a store and a `service_wait_queue` on its own
transition (`emit_spill_replay`, root code dispatched by buffer index), and
empties the buffers. The chain then performs each signal's last update as it
always did. The block commit is unchanged.

A partial target that spills keeps the runtime dirty mask (`nba_dyn`) even if
every site is a constant select. The spill needs the mask of the bits staged so
far, and it clears the mask, so each record and the final commit merge exactly
the bits written in their own interval.

A timed NBA (`<= #d`, `<= @e`) already has a record per update. A waited-on
scalar that takes one is not a block-commit target at all
(`intra_wakes_per_record`): its plain NBAs also go onto its ready list, through
the zero-delay path (`rt_intra_now`), so the list holds every update in creation
order (a plain update when it executes, a timed one when it is released), and
`emit_intra_commit` performs them in that order, waking per record. A variable
nothing waits on keeps the cheaper split: plain writes in the block shadow, copied
behind already-released records (`emit_intra_nba_ordered`), which orders only the
final value.

## Cost

- A target nothing observes: unchanged.
- An observed target: a stamp load, a counter load, a compare, a not-taken
  branch and a stamp store at each NBA. Nothing at its commit.
- Per NBA region in a design with any observed target: a counter increment and
  a test of the list length.
- A superseded update: a runtime slot call at the NBA, and in the region a
  dispatch, a count and base call for the signal and a wake per record.

Measured on picorv32's 1M-cycle TIMEOUT run (retired instructions, min of 3): the
checks alone add 3.3%; with spills, 10.2%. The core assigns defaults and then
overrides them (`reg_out <= 'bx; ... reg_out <= ...`) every cycle, and its
`always @*` readers observe the default, so most of the difference is updates the
LRM requires. Counting a pure `always @*` as settled would cut it to 4.1%, but
before its first wake its outputs need not reflect its inputs.

## Expression waits

The reading: an event control over an expression (`@(posedge v[0])`, `@(m[i])`,
`@(s.x)`, `@(a | b)`) detects a change of the expression's value at each update
of an operand, at the moment of the update (9.4: an implicit event is "a change
of value of an expression"; 15.5.3: it "is only reevaluated on a change to an
operand"). This is the same model as a whole-variable edge, so `@(posedge v[0])`
and `@(posedge v)` agree. The text does not say when the re-evaluation happens;
deferring it to when the waiting process runs (iverilog) is the other reading,
not taken. A consequence is that the order of updates to DIFFERENT variables is
observable: with a=1, b=0, `a <= 0; b <= 1;` takes `a | b` through 0 (an event)
and `b <= 1; a <= 0;` does not, so those updates are performed in creation order
(4.6 b)).

The frontend lowers such a wait to a hidden net `tmp = expr` (`synth_event_net`)
whose process is marked `Process::event_net`. The backend:

- Keeps every event net its own thunk group, never fused or shared, whatever the
  config (compute_fusion_groups). It is never queued: the seed calls its entry
  once, before any subscription lands, so `tmp` takes the expression's initial
  value without an event; its subscriptions on the operands carry the eager
  sentinel (`clotho.eager_net`) in place of a wake word.
- In a scan of an operand's any-change bucket (`eager_operand_`), calls such an
  entry in place, the way the drain calls a thunk. Every update of an operand,
  blocking store or NBA commit alike, re-evaluates the expression at once; `tmp`'s
  own store then wakes the waiter on its own transition.
- Makes every NBA to an operand, plain or timed and of any shape (scalar, array
  element, struct leaf), an intra record (`SignalSlot::nba_ordered`), and gives
  all such sites one shared ready list in the runtime (`rt_intra_order`). Its
  batch discipline already orders records by creation, across variables; the NBA
  region replays it record by record (`emit_intra_ordered_commit`), waking on
  each.

Designs without an expression wait emit what they did. An operand's NBAs cost a
record each, as an array element's do.

## Not covered

Two more waits read their operands when the woken process runs rather than at the
update, and so miss a value that holds only between two updates of one pass
(docs/TODO.md): a `wait (cond)` condition (9.4.3), and an `iff` guard (9.4.2.3).
