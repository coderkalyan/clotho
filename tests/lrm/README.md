# LRM suites

Tests written from the LRM alone, before the feature they test is implemented, by
someone who has not seen the implementation. Each directory is the suite of one
feature. A test is a design and one other file:

| File | Holds |
|---|---|
| `<name>.sv` | the design |
| `<name>.expected` | what it prints to stdout; it must also exit with status 0 |
| `<name>.illegal` | instead of `.expected`: the design must be rejected |

A `.illegal` file names the clause the design violates and the line at fault:

```
clause: 7.12.5
line: 6
```

The design passes when an error is reported on that line. A refusal of something
Clotho does not implement does not count. Keep the illegal use on one line and out of
macros, so that there is only one line to report.

The text of a `$warning`, `$error`, `$fatal` or failed assertion is the tool's own
(20.10), so a design in which one is reported fails. To test that an assertion fails,
print something in its `else` branch.

The files are not changed to fit the code. One that is wrong is corrected from the
LRM, and the commit cites the clause.

## Running

Each design is a ctest entry, `lrm/<feature>/<name>`, so `ctest -R '^lrm/<feature>/'`
runs a suite. To run one design directly:

```
CLOTHO_LRM_DESIGN=tests/lrm/<feature>/<name>.sv build/clotho_test -tc='lrm: *'
```
