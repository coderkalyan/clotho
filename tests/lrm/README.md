# LRM suites

Tests written from the LRM alone, by someone who has not seen the implementation. They hold
the rules of the language; the C++ tests in `tests/` hold what is particular to Clotho: its
warnings and reports, its choices where the LRM leaves one, and special paths a rule takes
through the compiler. Each directory here is the suite of one feature. A test is a design
and one other file:

| File | Holds |
|---|---|
| `<name>.sv` | the design |
| `<name>.expected` | what it prints to stdout; it must also exit with status 0 |
| `<name>.illegal` | instead of `.expected`: the design must be rejected |
| `<name>.args` | optional: the plusargs it runs with, such as `+V=1`, one per line |

A `.illegal` file names the clause the design violates and the line at fault:

```
clause: 7.12.5
line: 6
```

The design passes when an error is reported on that line and on no other, and Clotho
gives its reason as illegal code: a refusal of a construct it does not implement, or does
not allow by default, does not count. Keep the illegal use on one line and
out of macros, so that there is only one line to report. The runner cannot tell whether
the error is about the named clause, so the same design with a legal use in its place
belongs in the suite too, as a `.expected` test.

A design that prints fails if anything but the notice of a plain `$finish` appears on
stderr; `$finish(2)` prints more.
Clotho reports run-time problems there, such as failed assertions and `unique`
violations, in words the LRM leaves to the tool. To test that an assertion fails, print
something in its `else` branch.

If a rule of the design lets or makes a tool report
something at run time without ending the simulation, such as a warning for an invalid
index or a violation report, add a third file, `<name>.warns`:

```
clause: 7.10.5
report: required
```

With `report: required` something must appear on stderr, in whatever words; with
`report: allowed` it may. Stdout and the exit status are judged as before. Keep such a
rule in a design of its own.

The files are not changed to fit the code. One that is wrong is corrected from the
LRM, and the commit cites the clause.

A design that Clotho fails is listed in `known-failures.txt`: as `refused` when Clotho does
not implement what it uses, and as `bug` otherwise. A listed design that passes fails the
suite, so the fix deletes the entry, and so does a `refused` one that is not refused, or a
`bug` one that is.

## Running

Each suite is a ctest entry, so `ctest -R '^lrm/<feature>$'` runs one, and a failure gives the
path of the design. To run one design directly, or a whole suite by naming its directory:

```
CLOTHO_LRM_DESIGN=tests/lrm/<feature>/<name>.sv build/clotho_test -tc='lrm: *'
```
