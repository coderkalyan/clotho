# Diagnostic reference

One file per diagnostic, published on the website under `/docs/errors/`. The file
name is the code the compiler prints in brackets:
`foreach-no-loop-variables.md`. `.github/scripts/check-docs.py` checks the
format.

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
