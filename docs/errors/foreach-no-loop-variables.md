---
title: foreach with no loop variables
summary: A foreach that omits every loop variable never runs its body.
severity: warning
origin: clotho
clauses: ["12.7.3"]
code: [src/lower/Statements.cpp]
tests: [tests/loop_test.cpp]
---

A `foreach` loop iterates the dimensions it names a variable for. With none
named, there is nothing to iterate, and Clotho skips the body.

## Example

```systemverilog
module t;
  int q[$];
  initial foreach (q[]) $display("body");
endmodule
```

```console
$ clotho run t.sv
t.sv:3:11: warning: foreach with no loop variables iterates no dimension; the LRM does not define it (12.7.3), and its body never runs [foreach-no-loop-variables]
  initial foreach (q[]) $display("body");
          ^~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
```

## Fix

Name a variable for each dimension the loop should visit, as in
`foreach (q[i])`.

The reading behind this behavior is in
[foreach with every loop variable omitted](../lrm/foreach-with-no-loop-variables.md).
