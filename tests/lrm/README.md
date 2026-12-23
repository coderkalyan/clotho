# LRM suites

Tests written from the LRM alone, before the feature they test is implemented, by
someone who has not seen the implementation. Each directory is the suite of one
feature. A test is a design and one other file:

| File | Holds |
|---|---|
| `<name>.sv` | the design |
| `<name>.expected` | what it prints; it must also exit with status 0 |
| `<name>.illegal` | instead of `.expected`: the design must be rejected |

A `.illegal` file names the clause the design violates and the line at fault:

```
clause: 7.12.5
line: 6
```

The design passes when an error is reported on that line. A refusal of something
Clotho does not implement does not count.

The files are not changed to fit the code. One that is wrong is corrected from the
LRM, and the commit cites the clause.

## Running

Each suite is a ctest entry, `lrm/<feature>`. To run one directly:

```
CLOTHO_LRM_SUITE=tests/lrm/<feature> build/clotho_test -tc='lrm: *'
```
