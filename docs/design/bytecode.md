# Bytecode as the execution source of truth (design sketch)

A sketch, not finalized.

## Decision

- Everything that executes is derived from one bytecode:
  slang -> Clotho IR -> whole-design analysis -> bytecode -> interpreter,
  baseline, optimized.
- Clotho IR stays the frontend and analysis IR. No tier reads it.
- Why not compile the tiers from Clotho IR:
  - Handlers and fragments generated from one definition already share an
    operation vocabulary with resolved operands. That is a bytecode.
  - Clotho IR is the wrong shape to interpret: arbitrary widths, types derived
    and not stored, one value per instruction, places as select chains,
    structured regions.
  - A tier that lowers from IR is a second lowering that must agree with
    bytecode generation on layout, encoding and semantics.
- What it gives the tiers:
  - The frame has one layout in every tier and suspension is a saved pc, so
    tier-up needs no frame migration below the optimized tier.
  - A deoptimization exit resumes the interpreter at a pc with the live values.
  - Three executors over the same input are a differential check, with the
    interpreter as the reference.
  - The bytecode is the on-disk form and the per-definition cache key; feedback
    is keyed by pc.

## Shape

- One unit per definition body, shared by every instance; the instance's state
  base is a frame value.
- A stack machine with typed locals in a fixed frame. The interpreter mostly
  runs testbench code and short programs, and RTL tiers up quickly, so density
  and the baseline compiler's needs outweigh dispatch count.
- Locals hold named variables, values used more than once and anything live
  across a suspension. Handle locals are a contiguous range, which gives the
  collector a precise map.
- The operand stack holds one- and two-slot values only. Wide values live in
  locals, and wide operations name their source and destination locals.
- Stack depth and the type of each entry are static at every pc and checked by a
  bytecode verifier. Both compilers consume that map.
- A value's class (2-state, 4-state, wide, real, handle, string) is fixed at
  bytecode generation and is part of the opcode. There are no type objects in
  the stream.
- Operations are statement-sized: signal loads and stores (the store with its
  change test and wake), nonblocking staging, guarded selects, calls and runtime
  calls. Further fusion is added only where measured.
- A combinational or clocked process carries its sensitivity in the unit header
  and runs from entry to return. Wait operations appear only in general bodies.
- Source locations, feedback counters and loop and region structure are side
  tables keyed by pc.
- Design-wide facts (wake masks, port layout) are operands filled at bind time,
  never baked into a unit.

## How each tier reads it

- Interpreter: dispatch over the generated handlers.
- Baseline: one fragment per instruction with operands patched in; one linear
  pass over the stack map keeps temporaries in machine registers.
- Optimized: the same handler bodies inlined along the bytecode, optimized by
  LLVM.

## Open

- Whether LLVM recovers from inlined handlers what today's backend gets by
  emitting wide integers directly. This is the claim that could change the
  decision; prototype it on a 4-state add, a store with wake and a dynamic
  select.
- Stack against an accumulator form, if testbench code that never tiers up turns
  out to be a real share of run time. Count temporaries per instruction and bytes
  per body on real units in each form.
- The opcode count across value class, width and fused forms; variants are
  generated from the handler definitions, not listed by hand.
- Width as an operand or as dedicated opcodes for common widths.
- How the z plane is carried for signals that are not z-free.
