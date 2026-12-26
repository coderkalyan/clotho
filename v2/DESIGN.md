# v2 scheduler design

The v2 scheduler is the reference model (`sched-model`) partially evaluated over
a design's static facts. A planner derives from those facts the parts of the
reference's state and behavior that are known before simulation, and leaves only
the rest to run time.

## Run-time machinery

Each piece of run-time machinery (a queue, loop, wheel, per-node or per-instance
bit, or table consulted while simulating) holds some part of the reference's
state. It exists only if one of these prevents that part from being determined
statically:

- a delay whose value is not known statically;
- a number of live instances that the analysis cannot bound;
- a wait list known only at run time;
- a cap being reached, such as the settle count or state count;
- a value-dependent fact that compute does not declare.

A proposal for a planner or scheduler change lists the machinery it keeps, with
the state each piece holds and which of these causes applies.

## Principles

- **Constructs do not decide what is static.** The distinctions between RTL and
  testbench, combinational and clocked, synthesizable and behavioral, timed and
  untimed, and between the ways a process is created, come from cycle-based
  simulation of the synthesizable subset. The planner does not classify work by
  them. A clock generator or timer is a process like any other.
- **Regions and time are keys of one priority queue.** The loop of 4.5 is not a
  fixed runtime that the analysis works inside; the planner explores the queue.
- **A constant delay is a static key.**
- **A bounded number of live instances is static state**, including instances
  created by `fork`.
- **Passes start at roots.** An event is a guard under the node that produces
  it, and does not start a pass.
- **Static scheduling fixes placement and guards before simulation.** Dispatch in
  sorted order with a pending bit per node is dynamic scheduling. Pending bits
  remain only where one of the causes above requires them.
- **An NBA update is a node in a region.** Its ordering rule is that region's
  (4.6 b). Feedback is not cut by dropping NBA edges.
