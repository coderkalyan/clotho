---
title: foreach with every loop variable omitted
summary: The LRM never states how often the body runs; Clotho runs it zero times.
kind: unspecified
clauses: ["12.7.3"]
simulators:
  - { name: icarus, version: "13", result: agrees }
  - { name: verilator, version: "5.050", result: agrees }
code: [src/lower/Statements.cpp]
tests: [tests/loop_test.cpp]
---

12.7.3 lets any loop variable be omitted "to indicate no iteration over that
dimension", and its example skips one dimension without changing how often the
body runs. Taken to the case with no loop variables at all, that rule runs the
body once, even over an empty array. The LRM never states this case.

## What Clotho does

The body runs zero times, as in Icarus Verilog and Verilator, with a
[`foreach-no-loop-variables`](../errors/foreach-no-loop-variables.md) warning.
