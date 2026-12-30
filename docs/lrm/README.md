# LRM notes

One file per point of IEEE 1800-2023 that needs interpretation, or where Clotho
deliberately departs from it; published on the website under `/docs/lrm/`. A
point the text states explicitly gets no entry: cite its clause. Where the text
leaves a behavior free, there is no entry and Clotho makes no guarantee about it.

The file name is the note's number, such as `4.md`. Get a new one from
`.github/scripts/reserve-lrm-note.py`, and cite an entry as `docs/lrm/4.md`.
`.github/scripts/check-docs.py` checks the format.

```markdown
---
title: A MOS switch does not pass on a weak strength
summary: One sentence, shown in the index and under the title.
kind: deviation                      # see below
clauses: ["28.13", "28.14"]          # quoted; the first one sorts the index
simulators:                          # optional: those that were tried
  - { name: icarus, version: "13.0", result: differs }    # icarus | verilator
tests: [tests/loop_test.cpp]         # optional
---
```

| `kind`          | Meaning |
| --------------- | ------- |
| `unspecified`   | The LRM does not say. |
| `ambiguity`     | The text has more than one reading. |
| `contradiction` | Two passages conflict. |
| `deviation`     | Clotho does not do what the text says. |

The body has these headings:

1. `## Example`: a program that prints what it observes, then a table of the
   result the LRM requires, Clotho's and each simulator's.
2. `## What the LRM says`: the deciding sentences, quoted.
3. `## What Clotho does`: only what a user can observe.
4. `## Why`: for an open question, also the best argument for the other answer.

An entry is readable on its own. `result` compares a simulator with Clotho. Start
headings at `##`. Link another entry by its relative path, such as
`[title](../errors/some-code.md)`.
