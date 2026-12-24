# LRM notes

One file per point where IEEE 1800-2023 leaves a question, Clotho departs from
it, or another simulator does; published on the website under `/docs/lrm/`. The
file name is a short description of the point: `disable-of-an-exited-block.md`.
`.github/scripts/check-docs.py` checks the format.

```markdown
---
title: disable of a block a process has already left
summary: One sentence, shown in the index and under the title.
kind: disagreement                   # see below
clauses: ["9.6.2", "12.8"]           # quoted; the first one sorts the index
simulators:                          # optional: those that were tried
  - { name: icarus, version: "13", result: differs }      # icarus | verilator
  - { name: verilator, version: "5.050", result: agrees } # agrees | differs | unsupported
code: [src/ir/llvm/Inst.cpp]         # optional
tests: [tests/loop_test.cpp]         # optional
---
```

| `kind`          | Meaning |
| --------------- | ------- |
| `unspecified`   | The LRM does not say. |
| `ambiguity`     | The text has more than one reading. |
| `contradiction` | Two passages conflict. |
| `deviation`     | Clotho does not do what the text says. |
| `disagreement`  | The text is clear and another simulator does otherwise. |

The text states what the LRM says, what Clotho does and why. `result` compares a
simulator with Clotho. Start headings at `##`. Link another entry by its relative
path, such as `[title](../errors/some-code.md)`.
