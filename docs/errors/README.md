# Diagnostic reference

One file per diagnostic, published on the website under `/docs/errors/`. The file
name is the code the compiler prints in brackets: `E0012.md` for an error,
`W0001.md` for a warning. The source writes the same code as `E(12)` or `W(1)`.
`.github/scripts/check-docs.py` checks the format, and that every code in `src/`
has a page. slang's diagnostics have no codes here.

A new diagnostic takes the next free number. Several places that report the same
rule share one code. A number is never reused: the page of a retired code stays.

An error that is reported as a warning, such as one in a method compiled to a
run-time stub, keeps its `E` code.

```markdown
---
title: foreach with no loop variables
summary: One sentence, shown in the index and under the title.
severity: warning                    # error | warning
reason: illegal                      # errors only: illegal | unsupported |
                                     # disabled-by-default | internal | invocation
origin: clotho                       # whose diagnostic it is: clotho | slang
clauses: ["12.7.3"]                  # optional; quoted
code: [src/lower/Statements.cpp]     # optional
tests: [tests/loop_test.cpp]         # optional
---
```

The text is for someone who just got the message: what triggers it, an example
with the real output, and how to fix it. Start headings at `##`. Link another
entry by its relative path, such as `[title](../lrm/some-entry.md)`.
