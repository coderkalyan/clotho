---
title: disable of a block a process has already left
summary: A later disable of a block left by break, continue or return does nothing.
kind: disagreement
clauses: ["9.6.2", "12.8"]
simulators:
  - { name: icarus, version: "13", result: differs }
code: [src/ir/llvm/Inst.cpp]
tests: [tests/loop_test.cpp]
---

A process that leaves a named block by `break`, `continue` or `return` is no
longer in it. 9.6.2 ends "the activity of a task or a named block", and the block
has none, so a later `disable` of it terminates nothing. The process keeps
running where it is.

## What other simulators do

Icarus Verilog 13 still counts the process as inside the block. It aborts
whatever the process is waiting on and resumes it after the block, so a loop left
by `break` runs again.
