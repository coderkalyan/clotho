# Diagnostic reference

One file per diagnostic, published on the website under `/docs/errors/`. The file
name is the code the compiler prints in brackets: `E0012.md` for an error,
`W0001.md` for a warning. The source writes the same code as `E(12)` or `W(1)`.
`.github/scripts/check-docs.py` checks the format, and that every code in `src/`
has a page. slang's diagnostics have no codes here.

A new diagnostic takes the next free number. Several places that report the same
rule share one code. A number is never reused.

Someone with an older Clotho looks up the message it printed. So when the last use
of a code is removed, its page keeps its title, summary and text. Only the front
matter changes: add `status: retired`, `retired_in` and a `status_note`, and remove
`code` and `tests`. `retired_in` is the version of the first release that no longer
reports the code, which is the next one. When the message of a code that is still used changes, its old wording
goes under `## Earlier messages`, at the end of the page.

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
status: active                       # optional: active (the default) | retired
retired_in: "0.1.0-alpha.2"           # retired codes only; quoted
status_note: What newer versions do. # retired codes only
clauses: ["12.7.3"]                  # optional; quoted
code: [src/lower/Statements.cpp]     # optional
tests: [tests/loop_test.cpp]         # optional
---
```

The text is for someone who just got the message: what triggers it, an example
with the real output, and how to fix it. Start headings at `##`. Link another
entry by its relative path, such as `[title](../lrm/some-entry.md)`.
