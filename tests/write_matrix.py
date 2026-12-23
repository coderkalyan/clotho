#!/usr/bin/env python3
"""Write matrix: every way to write a variable, crossed with every kind of storage and type.

Three families of cells, each a small SystemVerilog module; many cells make one design.

  write/<writer>/<storage>/<type>
      The writer puts a value v of type T into the storage. An assignment (10.4) makes
        - the storage hold v, unconverted, since v already has type T;
        - nothing else change: the storage's neighbours keep their values;
        - a process waiting on the storage wake once, its value having changed (9.4.2), and
          writing v again wake nobody (9.4.2: an event is a change of value);
        - a variable under `force` keep its value and wake nobody (10.6.2).
  default/<place>/<type>
      A variable or element nobody has written, and a value read from where there is none,
      is the default of its type (Table 6-7, Table 7-1, 7.2.2).
  overlap/<operation>/<type>
      A source that lives in the storage being written is read before the write: a blocking
      assignment evaluates its right-hand side, then assigns (10.4.1), and an input argument
      is copied when the call is made (13.5.1). The expected state is what the same
      operation gives on Python lists, where a value cannot change under its reader.
      Operations whose result depends on an order the LRM leaves open are not listed.

Every expected value comes from this file, never from Clotho.

    write_matrix.py --clotho build/clotho                   the full matrix
    write_matrix.py --clotho build/clotho --subset          every pair of axis values (ctest)
    write_matrix.py --clotho build/clotho --only REGEX      the cells whose name matches
    write_matrix.py --show write/assign/var/int             print one cell's design
"""
import argparse
import collections
import concurrent.futures
import copy
import itertools
import os
import re
import string
import subprocess
import sys
import tempfile

KNOWN_LIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "write-matrix-known.txt")
# writing a variable, default values, value versus reference, built-in arguments
ISSUES = {"271", "272", "273", "274"}


def sub(text, **names):
    return string.Template(text).safe_substitute(names)


# ---------------------------------------------------------------------------------------------
# Types. `old`, `new` and `nb` (a neighbour's) are three distinct values. `watch` is what a
# waiting process reads: an event expression is singular (9.4.2), so an aggregate is watched
# through a member, an element or its size. `txt` and `fmt` are `new` as the scanners read it.

LONG = "forty-two-is-a-string-longer-than-thirty-two-characters"
HEX100 = "1x3456789abcdef0z23456789"

Type = collections.namedtuple("Type", "decl old new nb kind watch extra txt fmt width")


def ty(decl, old, new, nb, kind="bits", watch="$X", extra="", txt=None, fmt=None, width=None):
    return Type(decl, old, new, nb, kind, watch, extra, txt, fmt, width)


TYPES = {
    "int": ty("typedef int T;", "7", "42", "3", txt="42", fmt="%d", width=32),
    "bit12": ty("typedef bit [11:0] T;", "12'h0a7", "12'hf2a", "12'h333", txt="f2a", fmt="%h", width=12),
    "logic12": ty("typedef logic [11:0] T;", "12'h0a7", "12'h1xz", "12'h333", txt="1xz", fmt="%h", width=12),
    "logic100": ty("typedef logic [99:0] T;", "100'h0123456789abcdef012345678", "100'h" + HEX100,
                   "100'h5555555555555555555555555", txt=HEX100, fmt="%h", width=100),
    "bit128": ty("typedef bit [127:0] T;", "128'h0123456789abcdef0123456789abcdef",
                 "128'hfedcba9876543210fedcba9876543210", "128'h55555555555555555555555555555555",
                 txt="fedcba9876543210fedcba9876543210", fmt="%h", width=128),
    "enum": ty("typedef enum int {A0 = 1, B0 = 5, C0 = 42} T;", "B0", "C0", "A0"),
    "pstruct": ty("typedef struct packed { logic [3:0] l; bit [3:0] b; } T;", "8'h12", "8'hx5", "8'h33"),
    "real": ty("typedef real T;", "1.5", "42.0", "0.5", "plain", txt="42.0", fmt="%f"),
    "string": ty("typedef string T;", '"old"', f'"{LONG}"', '"nb"', "plain", txt=LONG, fmt="%s"),
    "handle": ty("class H; endclass\n  typedef H T;", "h0", "h1", "h2", "plain", extra="H h0 = new, h1 = new, h2 = new;"),
    "struct": ty("typedef struct { int a; string s; } T;", "'{1, \"old\"}", f"'{{42, \"{LONG}\"}}", "'{2, \"nb\"}",
                 "struct", "$X.a"),
    "uarray": ty("typedef int T[3];", "'{1, 2, 3}", "'{4, 5, 6}", "'{7, 8, 9}", "plain", "$X[0]"),
    "dyn": ty("typedef int T[];", "'{1, 2}", "'{9, 8, 42}", "'{5}", "plain", "$X.size() or $X[0]"),
    "queue": ty("typedef int T[$];", "'{1, 2}", "'{9, 8, 42}", "'{5}", "plain", "$X.size() or $X[0]"),
    "assoc": ty("typedef int T[int];", "'{1: 10, 2: 20}", "'{1: 11, 2: 21, 3: 30}", "'{4: 40}", "plain",
                "$X.num() or $X[1]"),
}
INTEGRAL = ("int", "bit12", "logic12", "logic100", "bit128", "enum", "pstruct")
SINGULAR = INTEGRAL + ("real", "string", "handle")
NUMERIC = ("int", "bit12", "bit128", "real")
SCANNED = tuple(t for t in TYPES if TYPES[t].fmt)
HALVES = ("bit12", "logic12", "logic100", "bit128")
ALL = tuple(TYPES)


def same(t, a, b):
    """Do two operands of type t hold the same value? (11.4.5, 7.4.6)"""
    kind = TYPES[t].kind
    if kind == "bits":
        return f"({a} === {b})"
    if kind == "struct":
        return f"({a}.a == {b}.a && {a}.s == {b}.s)"
    return f"({a} == {b})"


def watch(t, x):
    return sub(TYPES[t].watch, X=x)


# ---------------------------------------------------------------------------------------------
# Storages. `x` is the target; `setup` builds its surroundings and `seeded` says whether the
# target then has to be given its old value (not for an entry that does not exist yet, whose
# value is the default). `neighbours` must keep their values. `flags` are what the LRM allows:
#   n  nonblocking assignment: not an automatic variable or a dynamically sized element (10.4.2)
#   c  continuous assignment and port: static, not a dynamically sized element or a non-static
#      property (6.21), one driver for a constant prefix (6.5)
#   f  force and procedural assign: a singular variable (10.6.1, 10.6.2)
#   r  actual of a ref argument: a variable, property, unpacked member or element (13.5.2)
#   i  a simple identifier, as std::randomize requires (18.12)
#   k  a clocking block signal (14.3)
#   j  usable inside fork-join_none: not a ref formal (9.3.2)
#   h  held by a force
Storage = collections.namedtuple("Storage", "x decl setup seeded neighbours flags local top obs types wrap")


def st(x, decl="", setup="", seeded=True, neighbours=(), flags="rj", local="", top="", obs=None, types=ALL, wrap=False):
    return Storage(x, decl, setup, seeded, neighbours, flags, local, top, obs or x, types, wrap)


VIF = ("ifc$ID i0(); ifc$ID i1(); virtual ifc$ID vi;", "i0.x = nbv; vi = i1;", True, (("i0.x", "nbv"),), "nrj", "",
       "interface ifc$ID; import p$ID::*; T x; endinterface")
PAIR = "typedef struct { int pre; T f; int post; } S;"
AROUND = ("s.pre == 11", "s.post == 12")
ELEMS = (("a[0]", "nbv"), ("a[2]", "nbv"))
STORAGES = {
    "var": st("x", "T x;", flags="ncfrijk"),
    "auto": st("x", local="automatic T x;", flags="rij"),
    "member": st("s.f", f"{PAIR} S s;", "s.pre = 11; s.post = 12;", neighbours=AROUND, flags="ncrj"),
    "auto_member": st("s.f", PAIR, "s.pre = 11; s.post = 12;", neighbours=AROUND, local="automatic S s;"),
    "packed_member": st("s.f", "typedef struct packed { logic [3:0] hi; T f; logic [3:0] lo; } S; S s;",
                        "s.hi = 4'h9; s.lo = 4'h6;", neighbours=("s.hi === 4'h9", "s.lo === 4'h6"), flags="ncj",
                        types=INTEGRAL),
    "array": st("a[1]", "T a[3];", "a[0] = nbv; a[2] = nbv;", neighbours=ELEMS, flags="ncrj"),
    "array_var": st("a[ix]", "T a[3]; int ix = 1;", "a[0] = nbv; a[2] = nbv;", neighbours=ELEMS, flags="nrj"),
    "queue_el": st("q[1]", "T q[$];", "q.push_back(nbv); q.push_back(nbv); q.push_back(nbv);",
                   neighbours=("q.size() == 3", ("q[0]", "nbv"), ("q[2]", "nbv"))),
    "dyn_el": st("d[1]", "T d[];", "d = new[3]; d[0] = nbv; d[2] = nbv;",
                 neighbours=("d.size() == 3", ("d[0]", "nbv"), ("d[2]", "nbv"))),
    "assoc_el": st("m[5]", "T m[int];", "m[4] = nbv; m[5] = nbv;",
                   neighbours=("m.num() == 2", ("m[4]", "nbv"))),
    "assoc_new": st("m[5]", "T m[int];", "m[4] = nbv;", seeded=False, neighbours=("m.num() == 2", ("m[4]", "nbv"))),
    "assoc_nested": st('m["b"][5]', "T m[string][int];", 'm["a"][4] = nbv;', seeded=False,
                       neighbours=("m.num() == 2", ('m["a"][4]', "nbv"), 'm["b"].num() == 1')),
    "assoc_member": st("m[5].f", f"{PAIR} S m[int];", "m[4].f = nbv;", seeded=False,
                       neighbours=("m.num() == 2", ("m[4].f", "nbv"), "m[5].pre == 0")),
    "queue_member": st("q[1].f", f"{PAIR} S q[$]; S s0;", "s0.pre = 11; s0.post = 12; s0.f = nbv; q.push_back(s0); q.push_back(s0);",
                       neighbours=("q[1].pre == 11", "q[1].post == 12", ("q[0].f", "nbv"))),
    "queue_queue": st("q[0][1]", "T q[$][$]; T t0[$];", "t0.push_back(nbv); t0.push_back(nbv); q.push_back(t0);",
                      neighbours=("q.size() == 1", "q[0].size() == 2", ("q[0][0]", "nbv"))),
    "prop": st("o.p", "class C; int pre; T p; int post; endclass C o = new;", "o.pre = 11; o.post = 12;",
               neighbours=("o.pre == 11", "o.post == 12"), flags="nrj"),
    "prop_queue": st("o.q[1]", "class C; T q[$]; endclass C o = new;", "o.q.push_back(nbv); o.q.push_back(nbv);",
                     neighbours=("o.q.size() == 2", ("o.q[0]", "nbv"))),
    "static_prop": st("C::p", "class C; static T p; endclass", flags="ncfrj"),
    "hier": st("u.x", "h$ID u();", top="module h$ID; import p$ID::*; T x; endmodule", flags="ncfrj"),
    "package": st("q$ID::x", top="package q$ID; import p$ID::*; T x; endpackage", flags="ncfrj"),
    # written through the handle; watched as the instance's variable, or through the handle
    "vif": st("vi.x", *VIF, obs="i1.x"),
    "vif_watched": st("vi.x", *VIF),
    "ref_formal": st("r", "T x;", flags="ri", obs="x", wrap=True),
    "forced": st("x", "T x;", flags="nrijkh", types=SINGULAR),
    "forced_static": st("o.p", "class C; static T p; endclass C o = new;", flags="nrj", obs="C::p", types=SINGULAR),
}
FORCED = ("forced", "forced_static")

# ---------------------------------------------------------------------------------------------
# Writers. `stmt` writes v into $X. `pre` runs before the process starts waiting and may give
# the target another value to start from. `req` are the storage flags needed. `drives` means the
# writer is the target's only driver, so nothing else may assign it (6.5). `again` is false
# when a second run would write another value. `v` replaces the type's new value, per type.
# `txt` is $TXT per type, `files` are what the statement reads, `plus` passes $TXT as a plusarg.
Writer = collections.namedtuple("Writer", "types stmt helper pre req drives again v txt files plus top")


def wr(types, stmt, helper="", pre="", req="", drives=False, again=True, v=None, txt=None, files=None, plus=False, top=""):
    return Writer(types, stmt, helper, pre, req, drives, again, v or {}, txt or {}, files or {}, plus, top)


def formal(kind, direction, body="r = v;", life="automatic "):
    """A subroutine that writes its argument, and the call."""
    return f"{kind} {life}{'void ' if kind == 'function' else ''}f({direction} T r); {body} end{kind}"


def method(direction):
    return f"class M; virtual function automatic void f({direction} T r); r = v; endfunction endclass M mm = new;"


# The text of v for the formatters, which write an integral or a string (21.3.3); "*" is 8'h2a.
STARS = {t: ("12'h02a" if TYPES[t].width == 12 else "42") for t in ("int", "bit12", "logic12")}
STARS.update(bit128="128'h2a", logic100="100'h2a", string='"42"')
FORMATTED = {t: '"42"' if t == "string" else '"*"' for t in STARS}
# A plusarg's x and z digits are not clearly legal for %h (21.6), so none is used.
NO_XZ = {"logic12": "12'h1ca", "logic100": "100'h13456789abcdef0a23456789"}
SCAN_TEXT = {t: TYPES[t].txt for t in SCANNED}
PLUS_TEXT = dict(SCAN_TEXT, logic12="1ca", logic100="13456789abcdef0a23456789")
# $random(seed) updates the seed as Annex N says, so the same seed gives the same result (20.14.1).
SEEDED = "$X = oldv; rs = oldv; void'($random(rs)); v = rs;"

WRITERS = {
    # procedural, continuous and procedural continuous assignments (10.3, 10.4, 10.6)
    "assign": wr(ALL, "$X = v;"),
    "literal": wr(ALL, "$X = $V;"),
    "nba": wr(ALL, "$X <= v;", req="n"),
    "nba_delay": wr(ALL, "$X <= #1 v;", req="n"),
    "intra": wr(ALL, "$X = #1 v;"),
    "continuous": wr(ALL, "srcv = v;", helper="T srcv; assign $X = srcv;", pre="srcv = oldv;", req="c", drives=True),
    "proc_assign": wr(SINGULAR, "assign $X = v;", req="f"),
    "force": wr(SINGULAR, "force $X = v;", req="f"),
    "clocking": wr(SINGULAR, "cb.x <= v; #1 tick = 1; #1 tick = 0;", helper="bit tick; clocking cb @(posedge tick); output #0 x; endclocking",
                   req="k"),
    # ports (23.3)
    "output_port": wr(ALL, "srcv = v;", helper="T srcv; s$ID w(.i(srcv), .o($X));", pre="srcv = oldv;", req="c",
                      drives=True, top="module s$ID import p$ID::*; (input T i, output T o); assign o = i; endmodule"),
    "ref_port": wr(ALL, "w.d = v; -> w.go;", helper="s$ID w($X);", req="cr",
                   top="module s$ID import p$ID::*; (ref T r); T d; event go; always @(go) r = d; endmodule"),
    # subroutine arguments and return values (13.4, 13.5)
    "ret": wr(ALL, "$X = fr();", helper="function automatic T fr(); return v; endfunction"),
    "fn_out": wr(ALL, "f($X);", helper=formal("function", "output")),
    "fn_inout": wr(ALL, "f($X);", helper=formal("function", "inout")),
    "fn_ref": wr(ALL, "f($X);", helper=formal("function", "ref"), req="r"),
    "fn_out_static": wr(ALL, "f($X);", helper=formal("function", "output", life="")),
    "task_out": wr(ALL, "f($X);", helper=formal("task", "output", "#1 r = v;")),
    "task_inout": wr(ALL, "f($X);", helper=formal("task", "inout", "#1 r = v;")),
    "task_ref": wr(ALL, "f($X);", helper=formal("task", "ref", "#1 r = v; #1;"), req="r"),
    "task_out_static": wr(ALL, "f($X);", helper=formal("task", "output", "#1 r = v;", life="")),
    "method_out": wr(ALL, "mm.f($X);", helper=method("output")),
    "method_ref": wr(ALL, "mm.f($X);", helper=method("ref"), req="r"),
    # other left-hand sides (10.9, 11.4.12, 11.4.14) and right-hand sides
    "concat": wr(INTEGRAL, "{$X, dm} = {v, dm};", helper="int dm;"),
    "stream_target": wr(INTEGRAL + ("uarray", "dyn", "queue"), "{>>{$X}} = v;"),
    "stream_source": wr(INTEGRAL, "$X = {>>{v}};"),
    "pattern_target": wr(ALL, "pv.a = v; pv.b = 3; '{$X, dm} = pv;", helper="typedef struct { T a; int b; } P; P pv; int dm;"),
    "conditional": wr(ALL, "$X = c1 ? v : alt;", helper="bit c1 = 1; T alt;"),
    "part_select": wr(HALVES, "$X[$LO:0] = v[$LO:0]; $X[$TOP:$HI] = v[$TOP:$HI];"),
    "members": wr(("struct",), "$X.a = v.a; $X.s = v.s;"),
    "packed_members": wr(("pstruct",), "$X.l = v.l; $X.b = v.b;"),
    "compound": wr(NUMERIC, "$X += v - $B;", again=False),
    "increment": wr(NUMERIC, "$X++;", pre="$X = v - 1;", again=False),
    "element_loop": wr(("uarray",), "for (int k = 0; k < 3; k++) $X[k] = v[k];"),
    # inside loops and forks
    "for_loop": wr(ALL, "for (int k = 0; k < 1; k++) $X = v;"),
    "foreach_loop": wr(ALL, "foreach (lp[k]) $X = v;", helper="int lp[1];"),
    "repeat_loop": wr(ALL, "repeat (1) $X = v;"),
    "fork_join": wr(ALL, "fork $X = v; join"),
    "fork_none": wr(ALL, "fork $X = v; join_none", req="j"),
    # system tasks and built-in methods that write an argument
    "cast": wr(SINGULAR, "ok = $cast($X, v);", helper="int ok;"),
    "mailbox_get": wr(ALL, "mb.put(v); mb.get($X);", helper="mailbox #(T) mb = new;", req="r"),
    "mailbox_try_get": wr(ALL, "mb.put(v); void'(mb.try_get($X));", helper="mailbox #(T) mb = new;", req="r"),
    "mailbox_peek": wr(ALL, "mb.put(v); mb.peek($X);", helper="mailbox #(T) mb = new;", req="r"),
    "queue_pop": wr(ALL, "tq.push_back(v); $X = tq.pop_front();", helper="T tq[$];"),
    "assoc_first": wr(("int", "bit12", "bit128", "enum", "string"), "tm[v] = 1; void'(tm.first($X));",
                      helper="int tm[T];", req="r"),
    "sscanf": wr(SCANNED, 'n = $sscanf("$TXT", "$FMT", $X);', helper="int n;", txt=SCAN_TEXT),
    "fscanf": wr(SCANNED, 'fd = $fopen("f$ID", "r"); n = $fscanf(fd, "$FMT", $X); $fclose(fd);', helper="int fd, n;",
                 files=SCAN_TEXT),
    "plusargs": wr(SCANNED, 'n = $value$plusargs("P$ID=$FMT", $X);', helper="int n;", v=NO_XZ, txt=PLUS_TEXT, plus=True),
    "sformat": wr(tuple(STARS), '$sformat($X, "%s", $TXT);', v=STARS, txt=FORMATTED),
    "swrite": wr(tuple(STARS), '$swrite($X, "%s", $TXT);', v=STARS, txt=FORMATTED),
    "fgets": wr(("string",), 'fd = $fopen("f$ID", "r"); n = $fgets($X, fd); $fclose(fd);', helper="int fd, n;",
                files=SCAN_TEXT),
    "ferror": wr(("string",), "n = $ferror(1, $X);", helper="int n;", v={"string": '""'}),
    "fread": wr(("int", "bit128"), 'fd = $fopen("f$ID", "rb"); n = $fread($X, fd); $fclose(fd);', helper="int fd, n;",
                files={"int": b"\0\0\0*", "bit128": bytes.fromhex("fedcba9876543210" * 2)}),
    "readmem": wr(("uarray", "assoc"), '$readmemh("f$ID", $X);',
                  files={"uarray": "4 5 6\n", "assoc": "@1 b @2 15 @3 1e\n"}),
    "itoa": wr(("string",), "$X.itoa(42);", v={"string": '"42"'}),
    "putc": wr(("string",), '$X.putc(1, "2");', pre='$X = "4_";', v={"string": '"42"'}),
    "string_index": wr(("string",), '$X[1] = "2";', pre='$X = "4_";', v={"string": '"42"'}),
    "push_back": wr(("queue",), "$X.push_back(v[2]);", pre="$X = {v[0], v[1]};", again=False),
    "insert": wr(("queue",), "$X.insert(1, v[1]);", pre="$X = {v[0], v[2]};", again=False),
    "append": wr(("queue",), "$X = {$X, v[2]};", pre="$X = {v[0], v[1]};", again=False),
    "randomize": wr(("int", "bit12", "bit128", "enum"), "void'(std::randomize($X) with { $X == v; });", req="i"),
    # no constraint fixes the value, so only a forced target says what it holds afterwards
    "randomize_free": wr(("int", "bit12", "bit128", "enum"), "void'(std::randomize($X));", req="ih"),
    "random_seed": wr(("int",), "void'($random($X));", helper="int rs;", pre=SEEDED, again=False),
}


def has_write(w, s, t):
    wd, sd = WRITERS[w], STORAGES[s]
    return t in wd.types and t in sd.types and all(f in sd.flags for f in wd.req)


# A cell: the module text with $ID for its number, what its line must report, its files, and
# for a write cell the same cell without its waiting process.
Cell = collections.namedtuple("Cell", "name text expect files plus quiet", defaults=(None,))


def module(typedefs, decls, body, top=""):
    """A cell's design: the types in a package, so that other scopes of the cell can name them."""
    return "\n".join(x for x in (
        "package p$ID;", *("  " + d for d in typedefs if d), "endpackage", top, "module c$ID;", "  import p$ID::*;",
        *("  " + d for d in decls if d), "  initial begin", *("    " + b for b in body if b), "  end", "endmodule\n") if x)


def write_cell(w, s, t):
    wd, sd, T = WRITERS[w], STORAGES[s], TYPES[t]
    forced = s in FORCED
    v = wd.v.get(t, T.new)
    half = (T.width or 0) // 2
    names = dict(X=sd.x, V=v, B="oldv" if sd.seeded else "0", LO=half - 1, HI=half, TOP=(T.width or 0) - 1,
                 TXT=wd.txt.get(t), FMT=T.fmt)
    stmt = sub(wd.stmt, **names)
    decls = [f"T v, oldv, nbv; int wk, val, nbs, wk1;", sd.decl, sub(wd.helper, **names)]
    if sd.wrap:  # the writer runs inside a task, writing through its ref formal
        decls.append(f"task automatic via(ref T r); {stmt} endtask")
        stmt = "via(x);"
    seed = f"{sd.obs} = oldv;" if sd.seeded and not wd.drives else ""
    force = f"force {sd.obs} = oldv;" if forced else ""
    got = sd.obs
    # Writing the default into an entry that did not exist changes no value.
    changes = not forced and (sd.seeded or v != '""' or bool(wd.pre))
    value = same(t, got, "oldv" if forced else "v")
    nbs = [same(t, *n) if isinstance(n, tuple) else f"({n})" for n in sd.neighbours]
    body = [sd.local, f"v = {v}; oldv = {T.old}; nbv = {T.nb};", sd.setup, seed, force,
            sub(wd.pre, **dict(names, X=sd.obs)), "#5;",
            f"fork forever @({watch(t, got)}) wk++; join_none", "#1; wk = 0;", stmt,
            f"#5; val = {value}; nbs = {' && '.join(nbs) or 1}; wk1 = wk; wk = 0;"]
    if wd.again:
        body += [stmt, '#5; $display("CELL $ID %0d %0d %0d %0d", val, nbs, wk1, wk);']
    else:
        body += ['$display("CELL $ID %0d %0d %0d 0", val, nbs, wk1);']
    tops = "\n".join(x for x in (sd.top, wd.top) if x)
    text = module((T.decl, T.extra), decls, body, tops)
    quiet = module((T.decl, T.extra), decls, [b for b in body if not b.startswith("fork forever")], tops)
    files = {"f$ID": wd.files[t]} if t in wd.files else {}
    plus = f"+P$ID={wd.txt[t]}" if wd.plus else None
    name = f"write/{w}/{s}/{t}"
    return Cell(name, text, (1, 1, int(changes), 0), files, plus, Cell(name, quiet, (1, 1, 0, 0), files, plus))


# ---------------------------------------------------------------------------------------------
# Defaults. A type: its declaration, the condition that $X holds the default of Table 6-7, and
# two other values that are not equivalent. Table 7-1 differs from Table 6-7 for events only.
Def = collections.namedtuple("Def", "decl is_default a b")

S3 = "typedef struct { int a = 3; int b; } I;"
DEFAULTS = {
    "int": Def("typedef int T;", "$X === 0", "7", "8"),
    "bit12": Def("typedef bit [11:0] T;", "$X === 0", "7", "8"),
    "logic12": Def("typedef logic [11:0] T;", "$X === 12'bx", "7", "8"),
    "logic100": Def("typedef logic [99:0] T;", "$X === 100'bx", "7", "8"),
    "enum4": Def("typedef enum logic [2:0] {A = 1, B = 2} T;", "$X === 3'bx", "A", "B"),
    "enum2": Def("typedef enum int {A = 5, B = 6} T;", "$X === 0", "A", "B"),
    "pstruct": Def("typedef struct packed { logic [3:0] a; bit [3:0] b; } T;", "$X === 8'bx", "8'h12", "8'h34"),
    "punion": Def("typedef union packed { logic [3:0] a; logic [3:0] b; } T;", "$X === 4'bx", "4'h1", "4'h2"),
    # a union has no assignment pattern (10.9), so a function makes its other values
    "union": Def("typedef union { int a; shortint b; } T; function automatic T mk(int v); mk.a = v; endfunction",
                 "$X.a === 0", "mk(7)", "mk(8)"),
    "real": Def("typedef real T;", "$X == 0.0", "1.5", "2.5"),
    "string": Def("typedef string T;", '$X == ""', '"x"', '"y"'),
    "handle": Def("class H; endclass typedef H T; H h0 = new, h1 = new;", "$X == null", "h0", "h1"),
    "event": Def("typedef event T;", "$X != null", None, None),
    "struct": Def("typedef struct { int a; logic [3:0] b; string s; } T;",
                  '$X.a === 0 && $X.b === 4\'bx && $X.s == ""', "'{1, 2, \"x\"}", "'{3, 4, \"y\"}"),
    "struct_init": Def("typedef struct { int a = 3; logic [3:0] b = 4'h5; int c; } T;",
                       "$X.a === 3 && $X.b === 4'h5 && $X.c === 0", "'{1, 2, 4}", "'{5, 6, 7}"),
    "string_init": Def('typedef struct { int a = 3; string s = "d"; } T;', '$X.a === 3 && $X.s == "d"',
                       "'{1, \"x\"}", "'{2, \"y\"}"),
    "nested_init": Def(f"{S3} typedef struct {{ int z; I i; }} T;", "$X.z === 0 && $X.i.a === 3 && $X.i.b === 0",
                       "'{1, '{2, 4}}", "'{5, '{6, 7}}"),
    "outer_init": Def(f"{S3} typedef struct {{ int z; I i = '{{9, 8}}; }} T;", "$X.z === 0 && $X.i.a === 9 && $X.i.b === 8",
                      "'{1, '{2, 4}}", "'{5, '{6, 7}}"),
    "array_init": Def(f"{S3} typedef I T[2];", "$X[0].a === 3 && $X[1].a === 3", "'{'{1, 2}, '{4, 5}}",
                      "'{'{6, 7}, '{8, 9}}"),
    "member_array_init": Def("typedef struct { byte d[4] = '{1, 2, 3, 4}; } T;", "$X.d[0] === 1 && $X.d[3] === 4",
                             "'{'{5, 6, 7, 8}}", "'{'{9, 9, 9, 9}}"),
    "uarray": Def("typedef logic [3:0] T[2];", "$X[0] === 4'bx && $X[1] === 4'bx", "'{1, 2}", "'{3, 4}"),
    "struct_of_arrays": Def("typedef struct { bit [7:0] m[2]; string s[2]; } T;", '$X.m[1] === 0 && $X.s[1] == ""',
                            "'{'{1, 2}, '{\"x\", \"y\"}}", "'{'{3, 4}, '{\"z\", \"w\"}}"),
    "dyn": Def("typedef int T[];", "$X.size() == 0", "'{1}", "'{2, 3}"),
    "queue": Def("typedef int T[$];", "$X.size() == 0", "'{1}", "'{2, 3}"),
    "assoc": Def("typedef int T[int];", "$X.num() == 0", "'{1: 1}", "'{2: 2}"),
}
INTEGRAL_DEFAULTS = ("int", "bit12", "logic12", "logic100", "enum4", "enum2", "pstruct", "punion")

# A place: the table its value comes from, declarations, statements, the expression to check.
# `r` starts as another value, so a statement that writes nothing fails.
PAIR_T = "typedef struct { int k; T f; } S;"
PLACES = {
    "variable": ("6-7", "T x;", "", "x"),
    "automatic": ("6-7", "", "begin automatic T x; r = x; end", "r"),
    "automatic_again": ("6-7", "int k;", "for (k = 0; k < 2; k++) begin automatic T x; r = x; x = o; end", "r"),
    "static_task_local": ("6-7", "task f(); T x; r = x; endtask", "f();", "r"),
    "return_variable": ("6-7", "function automatic T f(); endfunction", "r = f();", "r"),
    "function_output": ("6-7", "function automatic void f(output T y); endfunction", "f(r);", "r"),
    "task_output": ("6-7", "task automatic f(output T y); #1; endtask", "f(r);", "r"),
    "property": ("6-7", "class C; T p; endclass C c;", "c = new; r = c.p;", "r"),
    "static_property": ("6-7", "class C; static T p; endclass", "r = C::p;", "r"),
    "member": ("6-7", f"{PAIR_T} S s;", "r = s.f;", "r"),
    "automatic_member": ("6-7", PAIR_T, "begin automatic S s; r = s.f; end", "r"),
    "property_member": ("6-7", f"{PAIR_T} class C; S s; endclass C c;", "c = new; r = c.s.f;", "r"),
    "element": ("6-7", "T a[3];", "r = a[1];", "r"),
    "interface": ("6-7", "ifc$ID i();", "r = i.x;", "r"),
    "new_element": ("6-7", "T d[];", "d = new[3]; r = d[1];", "r"),
    "new_grown": ("6-7", "T d[];", "d = new[1]; d[0] = o; d = new[3](d); r = d[2];", "r"),
    "new_member": ("6-7", f"{PAIR_T} S d[];", "d = new[2]; r = d[1].f;", "r"),
    "absent_output": ("6-7", "T m[int]; function automatic void g(output T y); endfunction", "g(m[5]); r = m[5];", "r"),
    # an entry allocated by a write (7.8.7)
    "allocated_member": ("7-1", f"{PAIR_T} S m[int];", "m[5].k = 1; r = m[5].f;", "r"),
    "absent_ref": ("7-1", "T m[int]; function automatic void g(ref T y); r = y; endfunction", "g(m[5]);", "r"),
    # reads of what does not exist (7.4.5, 7.8.6, 7.10.1, 7.10.2.4)
    "out_of_range": ("7-1", "T a[3]; int ix = 7;", "r = a[ix];", "r"),
    "x_index": ("7-1", "T a[3]; integer ix;", "r = a[ix];", "r"),
    "dyn_out_of_range": ("7-1", "T d[];", "d = new[1]; d[0] = o; r = d[5];", "r"),
    "queue_out_of_range": ("7-1", "T q[$];", "q.push_back(o); r = q[5];", "r"),
    "queue_member_out_of_range": ("7-1", f"{PAIR_T} S q[$];", "r = q[2].f;", "r"),
    "pop_front_empty": ("7-1", "T q[$];", "r = q.pop_front();", "r"),
    "pop_back_empty": ("7-1", "T q[$];", "r = q.pop_back();", "r"),
    "absent_entry": ("7-1", "T m[int];", "m[1] = o; r = m[5];", "r"),
    # 11.4.11: an ambiguous condition over values that are not integral
    "unknown_condition": ("7-1", "logic c; T a2;", "a2 = o; r = c ? a2 : alt;", "r"),
}


def has_default(p, t):
    if t == "event":  # an event has no other value to start from; Table 7-1 reads null
        return p not in ("absent_ref", "allocated_member", "unknown_condition", "automatic_again")
    if p == "unknown_condition":
        return t not in INTEGRAL_DEFAULTS
    return True


def default_cell(p, t):
    d, (table, decls, stmts, x) = DEFAULTS[t], PLACES[p]
    check = d.is_default
    if t == "event" and table == "7-1":
        check = "$X == null"
    if t == "event":
        decl, init = "T r, o;", ""
    else:
        decl = "T r, o, alt;"
        init = f"o = {d.a}; alt = {d.b}; r = {d.a};"
    top = "interface ifc$ID; import p$ID::*; T x; endinterface" if p == "interface" else ""
    text = module((d.decl,), (decl, decls), (init, stmts, f'#2; $display("CELL $ID %0d", {sub(check, X=x)});'), top)
    return Cell(f"default/{p}/{t}", text, (1,), {}, None)


# ---------------------------------------------------------------------------------------------
# Overlap. An operation: declarations, its statement, and what it does to a model of the
# state: a name maps to one of the symbols "va", "vb", "vc", to a list of them for a queue or
# a dynamic array. The start state is `q`/`d` = [va, vb], `a`/`s`/`k` = va, vb and `m` = {0: va}.

def pair(x, y):
    return {x: "va", y: "vb"}


def repeat(n, f):
    def run(s):
        for _ in range(n):
            f(s)
    return run


def assign(name, value):
    def run(s):
        s[name] = value(s)
    return run


def swap(x, y):
    def run(s):
        s[x], s[y] = s[y], s[x]
    return run


Op = collections.namedtuple("Op", "decl setup start stmt model types")


def op(stmt, model, decl, setup, start, types=ALL):
    return Op(decl, setup, start, stmt, model, types)


QUEUE = ("T q[$];", "q.push_back(va); q.push_back(vb);", {"q": ["va", "vb"]})
DYN = ("T d[];", "d = new[2]; d[0] = va; d[1] = vb;", {"d": ["va", "vb"]})
ARRAY = ("T a[2];", "a[0] = va; a[1] = vb;", pair("a[0]", "a[1]"))
FIELDS = ("typedef struct { T f; T g; } S; S s;", "s.f = va; s.g = vb;", pair("s.f", "s.g"))
VARS = ("T a, b;", "a = va; b = vb;", pair("a", "b"))
ENTRIES = ("T m[int];", "m[0] = va;", {"m[0]": "va"})


def spread(s):
    s.update({f"m[{i}]": "va" for i in range(1, 20)})


def with_queue(extra, stmt, model, setup="", start=None, types=ALL):
    decl, base_setup, base_start = QUEUE
    return op(stmt, model, f"{decl} {extra}", f"{base_setup} {setup}", dict(base_start, **(start or {})), types)


OPS = {
    # queue methods and concatenations reading the queue they change (7.10)
    "push_back_self": with_queue("", "repeat (6) q.push_back(q[0]);", repeat(6, lambda s: s["q"].append(s["q"][0]))),
    "push_front_self": with_queue("", "repeat (6) q.push_front(q[1]);", repeat(6, lambda s: s["q"].insert(0, s["q"][1]))),
    "insert_self": with_queue("", "repeat (6) q.insert(1, q[0]);", repeat(6, lambda s: s["q"].insert(1, s["q"][0]))),
    "concat_back": with_queue("", "repeat (6) q = {q, q[0]};", repeat(6, lambda s: s["q"].append(s["q"][0]))),
    "concat_front": with_queue("", "repeat (6) q = {q[1], q};", repeat(6, lambda s: s["q"].insert(0, s["q"][1]))),
    "slice_tail": with_queue("", "q = q[1:$];", assign("q", lambda s: s["q"][1:])),
    "slice_all": with_queue("", "q = q[0:$];", lambda s: None),
    "pop_into_element": with_queue("", "q[0] = q.pop_back();", assign("q", lambda s: [s["q"][1]])),
    "pop_push": with_queue("", "q.push_back(q.pop_front());", assign("q", lambda s: [s["q"][1], s["q"][0]])),
    "conditional_self": with_queue("bit c = 1;", "q[0] = c ? q[1] : q[0];", assign("q", lambda s: [s["q"][1], s["q"][1]])),
    "literal_self": with_queue("", "q = '{q[1], q[0], q[1]};", assign("q", lambda s: [s["q"][1], s["q"][0], s["q"][1]])),
    # calls: an input is copied when the call is made, a result when it returns (13.5.1)
    "return_of_argument": with_queue("function automatic T id(T x); return x; endfunction", "q[0] = id(q[1]);",
                                     assign("q", lambda s: [s["q"][1], s["q"][1]])),
    "input_then_grow": with_queue("T r; function automatic T f(T x); q.delete(); repeat (40) q.push_back(vc); return x; endfunction",
                                  "r = f(q[0]);", lambda s: s.update(r=s["q"][0], q=["vc"] * 40), "r = vb;", {"r": "vb"}),
    "input_across_delay": with_queue("T r; task automatic f(T x); #1 r = x; endtask",
                                     "fork f(q[0]); begin q.delete(); repeat (40) q.push_back(vc); end join",
                                     lambda s: s.update(r=s["q"][0], q=["vc"] * 40), "r = vc;", {"r": "vc"}),
    "input_output_same": with_queue("function automatic void f(T x, output T y); y = vc; y = x; endfunction",
                                    "f(q[0], q[0]);", lambda s: None),
    "input_inout_swap": with_queue("function automatic void f(T x, inout T y, output T z); z = y; y = x; endfunction",
                                   "f(q[1], q[0], q[1]);", assign("q", lambda s: [s["q"][1], s["q"][0]])),
    "grow_in_source": with_queue("function automatic T g(); repeat (40) q.push_back(vc); return va; endfunction",
                                 "q[1] = g();", assign("q", lambda s: ["va", "va"] + ["vc"] * 40)),
    "mailbox_of_element": with_queue("T r; mailbox #(T) mb = new;", "mb.put(q[0]); q.delete(); mb.get(r);",
                                     lambda s: s.update(r=s["q"][0], q=[]), "r = vb;", {"r": "vb"}),
    "mailbox_put_blocked": with_queue(
        "T r, r0; mailbox #(T) mb = new(1);",
        "mb.put(vc); fork begin #1 q[0] = vc; mb.get(r0); end join_none mb.put(q[0]); mb.get(r);",
        lambda s: s.update(r=s["q"][0], r0="vc", q=["vc", "vb"]), "r = vb; r0 = vb;", {"r": "vb", "r0": "vb"}),
    "method_result": op("r = k.get(); k.p = vc;", lambda s: s.update({"r": s["k.p"], "k.p": "vc"}),
                        "class K; T p; function T get(); return p; endfunction endclass K k = new; T r;",
                        "k.p = va; r = vb;", {"k.p": "va", "r": "vb"}),
    # associative entries, a new one of which may move the others (7.8.7)
    "assoc_copy_entry": op("for (int i = 1; i < 20; i++) m[i] = m[i-1];", spread, *ENTRIES),
    "assoc_output_entry": op("for (int i = 1; i < 20; i++) f(m[0], m[i]);", spread,
                             ENTRIES[0] + " function automatic void f(T x, output T y); y = x; endfunction",
                             ENTRIES[1], ENTRIES[2]),
    "assoc_push_entry": op("for (int i = 1; i < 20; i++) m[i].push_back(m[i-1][0]);",
                           lambda s: s.update({f"m[{i}]": ["va"] for i in range(1, 20)}),
                           "T m[int][$];", "m[0].push_back(va);", {"m[0]": ["va"]}),
    # patterns and literals reading their own target (10.9, 10.10)
    "pattern_swap": op("s = '{s.g, s.f};", swap("s.f", "s.g"), *FIELDS),
    "pattern_key_swap": op("s = '{g: s.f, f: s.g};", swap("s.f", "s.g"), *FIELDS),
    "array_swap": op("a = '{a[1], a[0]};", swap("a[0]", "a[1]"), *ARRAY),
    "pattern_target_swap": op("'{a[1], a[0]} = a;", swap("a[0]", "a[1]"), *ARRAY),
    "dyn_literal_self": op("d = '{d[1], d[0]};", assign("d", lambda s: s["d"][::-1]), *DYN),
    "assoc_literal_self": op("m = '{1: m[2], 2: m[1]};", swap("m[1]", "m[2]"), "T m[int];", "m[1] = va; m[2] = vb;",
                             pair("m[1]", "m[2]")),
    "member_queue_literal": op("s = '{3, '{s.q[1], s.q[0]}};", assign("s.q", lambda s: s["s.q"][::-1]),
                               "typedef struct { int k; T q[$]; } S; S s;", "s.q.push_back(va); s.q.push_back(vb);",
                               {"s.q": ["va", "vb"]}),
    "new_from_self": op("d = new[50](d); d = new[2](d);", lambda s: None, *DYN),
    "self_assign": op("a = a;", lambda s: None, *VARS),
    # other statements whose targets are their sources (9.4.5, 10.4.2, 11.4.12, 11.4.14)
    "nonblocking_swap": op("a <= b; b <= a; #1;", swap("a", "b"), *VARS),
    "intra_delay_swap": op("fork a = #1 b; b = #1 a; join", swap("a", "b"), *VARS),
    "concat_swap": op("{a, b} = {b, a};", swap("a", "b"), *VARS, types=tuple(t for t in INTEGRAL if t != "enum")),
    "stream_swap": op("{>>{a, b}} = {>>{b, a}};", swap("a", "b"), *VARS,
                      types=tuple(t for t in INTEGRAL if t != "enum")),
}


def overlap_cell(o, t):
    d, T = OPS[o], TYPES[t]
    after = copy.deepcopy(d.start)
    d.model(after)
    checks = []
    for name, value in after.items():
        if isinstance(value, list):
            checks.append(f"({name}.size() == {len(value)})")
            checks += [same(t, f"{name}[{i}]", value[i]) for i in sorted({*range(min(len(value), 8)), len(value) - 1} - {-1})]
        else:
            checks.append(same(t, name, value))
    # Watch the first thing the operation changes: it wakes the waiter once. Something it
    # leaves alone wakes nobody.
    name = next((n for n in d.start if d.start[n] != after[n]), next(iter(d.start)))
    was, now = d.start[name], after.get(name)
    if isinstance(was, list):
        if len(was) != len(now):
            waiting = f"{name}.size()"
        else:
            i = next((i for i in range(len(was)) if was[i] != now[i]), 0)
            waiting = watch(t, f"{name}[{i}]")
    else:
        waiting = watch(t, name)
    body = [f"va = {T.old}; vb = {T.new}; vc = {T.nb};", d.setup, "#5;",
            f"fork forever @({waiting}) wk++; join_none", "#1; wk = 0;", d.stmt,
            f'#5; $display("CELL $ID %0d %0d", {" && ".join(checks)}, wk);']
    text = module((T.decl, T.extra), ("T va, vb, vc; int wk;", d.decl), body)
    return Cell(f"overlap/{o}/{t}", text, (1, int(was != now)), {}, None)


# ---------------------------------------------------------------------------------------------
# Families: the axes, which cells exist, how one is built.
FAMILIES = {
    "write": ((WRITERS, STORAGES, TYPES), has_write, write_cell),
    "default": ((PLACES, DEFAULTS), has_default, default_cell),
    "overlap": ((OPS, TYPES), lambda o, t: t in OPS[o].types, overlap_cell),
}


def keys(family):
    axes, exists, _ = FAMILIES[family]
    return [k for k in itertools.product(*axes) if exists(*k)]


def pairwise(cells):
    """A subset of `cells` holding every pair of axis values that any of them holds. Takes the
    pairs of axes in turn and, for a pair not yet held, the cell that adds the most others."""
    if not cells or len(cells[0]) < 3:
        return cells
    pairs = list(itertools.combinations(range(len(cells[0])), 2))
    pairs_of = {c: [(i, j, c[i], c[j]) for i, j in pairs] for c in cells}
    with_pair = collections.defaultdict(list)
    for c in cells:
        for p in pairs_of[c]:
            with_pair[p].append(c)
    held, chosen = set(), []
    for n, (p, having) in enumerate(with_pair.items()):
        if p not in held:
            turn = n % len(having)  # spreads ties over the values of the third axis
            best = max(having[turn:] + having[:turn], key=lambda c: sum(q not in held for q in pairs_of[c]))
            chosen.append(best)
            held.update(pairs_of[best])
    return chosen


def build(family, key):
    return FAMILIES[family][2](*key)


def design(cells):
    text = "".join(c.text.replace("$ID", str(i)) for i, c in enumerate(cells))
    files = {name.replace("$ID", str(i)): body for i, c in enumerate(cells) for name, body in c.files.items()}
    plus = [c.plus.replace("$ID", str(i)) for i, c in enumerate(cells) if c.plus]
    return text, files, plus


def simulate(command, cells, timeout):
    """Run the cells as one design: (exit status, {cell index: reported numbers}, output)."""
    text, files, plus = design(cells)
    with tempfile.TemporaryDirectory() as d:
        for name, body in {"t.sv": text, **files}.items():
            with open(os.path.join(d, name), "wb") as f:
                f.write(body if isinstance(body, bytes) else body.encode())
        try:
            # The scheduler trace check is in some builds only; a cell is judged by what the design observes.
            p = subprocess.run(command + ["t.sv"] + plus, cwd=d, capture_output=True, text=True, errors="replace",
                               timeout=timeout, env=dict(os.environ, CLOTHO_NO_TRACE_CHECK="1"))
            status, out = p.returncode, p.stdout + p.stderr
        except subprocess.TimeoutExpired:
            status, out = None, "timeout"
    reports = {int(m[1]): tuple(map(int, m[2].split())) for m in re.finditer(r"^CELL (\d+)((?: -?\d+)+)$", out, re.M)}
    return status, reports, out


def message(status, out):
    for line in out.splitlines():
        if re.search(r"(^|: )(error|fatal)\b|Assertion|internal error|Sanitizer", line, re.I):
            return re.sub(r"^\S*t\.sv:\d+:\d+: ", "", line).strip()[:200]
    return "timeout" if status is None else f"exit status {status}, no report"


def error_cells(out, cells):
    """The cells the diagnostics of a design that did not compile point into."""
    ends = list(itertools.accumulate(c.text.count("\n") for c in cells))
    hit = {}
    for m in re.finditer(r"^t\.sv:(\d+):\d+: (error: .*)$", out, re.M):
        line = int(m[1])
        i = next((i for i, end in enumerate(ends) if line <= end), None)
        if i is not None:
            hit.setdefault(i, m[2])
    return hit


def judge_alone(command, c):
    status, reports, out = simulate(command, [c], 60)
    got = reports.get(0)
    if status == 0 and got == c.expect:
        return "right", ""
    if status not in (0, None) and not got and "[unsupported-construct]" in out:
        return "refused", message(status, out)
    if status == 0 and got:
        return "wrong", f"reported {got}, expected {c.expect}"
    return "wrong", (f"reported {got}, then " if got else "") + message(status, out)


def judge(command, cells):
    """{cell name: (outcome, detail)}. A cell is right only in a run that ended cleanly, and
    wrong or refused only on its own: what one cell breaks cannot be charged to another."""
    result, alone = {}, []
    batches = [cells]
    while batches:
        batch = batches.pop()
        status, reports, out = simulate(command, batch, 120)
        if status == 0:
            for i, c in enumerate(batch):
                if reports.get(i) == c.expect:
                    result[c.name] = ("right", "")
                else:
                    alone.append(c)
            continue
        named = error_cells(out, batch) if not reports else {}
        if named:
            alone += [batch[i] for i in named]
            rest = [c for i, c in enumerate(batch) if i not in named]
            if rest:
                batches.append(rest)
        elif len(batch) == 1:
            alone += batch
        else:
            batches += [batch[: len(batch) // 2], batch[len(batch) // 2:]]
    for c in alone:
        result[c.name] = outcome, detail = judge_alone(command, c)
        # A refused waiting process must not hide a wrong write.
        if outcome == "refused" and c.quiet and "event expression" in detail:
            unwatched = judge_alone(command, c.quiet)
            if unwatched[0] == "wrong":
                result[c.name] = ("wrong", "without a waiting process: " + unwatched[1])
    return result


def read_known():
    """{cell name: (tag, line number)}; a tag is an issue number, or `refused`."""
    known = {}
    with open(KNOWN_LIST) as f:
        for n, line in enumerate(f, 1):
            words = line.split()
            if not words or words[0].startswith("#"):
                continue
            if len(words) < 3 or words[0] not in ISSUES | {"refused"}:
                sys.exit(f"{KNOWN_LIST}:{n}: not `<issue or refused> <cell without its type> <type>...`")
            for t in words[2:]:
                if known.setdefault(f"{words[1]}/{t}", (words[0], n)) != (words[0], n):
                    sys.exit(f"{KNOWN_LIST}:{n}: {words[1]}/{t} is listed twice")
    return known


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--clotho", help="the simulator binary")
    ap.add_argument("--subset", action="store_true", help="only the pairwise subset")
    ap.add_argument("--only", help="only the cells whose name matches this regular expression")
    ap.add_argument("--show", help="print the design of one cell")
    ap.add_argument("--jobs", type=int, default=4, help="designs run at once (default 4)")
    ap.add_argument("--report", help="write every cell's outcome to this file")
    args = ap.parse_args()

    if args.show:
        family, *key = args.show.split("/")
        print(design([build(family, key)])[0], end="")
        return 0

    chosen, total, absent, names = [], 0, {}, set()
    for family, (axes, _, _) in FAMILIES.items():
        ks = keys(family)
        total += len(ks)
        absent[family] = len(list(itertools.product(*axes))) - len(ks)
        names.update("/".join((family, *k)) for k in ks)
        for k in pairwise(ks) if args.subset else ks:
            if not args.only or re.search(args.only, "/".join((family, *k))):
                chosen.append(build(family, k))

    if os.name == "posix":  # an internal error aborts, and dumping a Debug build's core is slow
        import resource
        resource.setrlimit(resource.RLIMIT_CORE, (0, resource.getrlimit(resource.RLIMIT_CORE)[1]))
    command = [os.path.abspath(args.clotho), "run"]
    # Neighbouring cells differ in type, so dealing them out mixes the axes within a design.
    size = 48
    batches = [chosen[i:i + size] for i in range(0, len(chosen), size)]
    result = {}
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for r in pool.map(lambda b: judge(command, b), batches):
            result.update(r)

    if args.report:
        with open(args.report, "w") as f:
            for c in chosen:
                f.write("\t".join((c.name, *result[c.name])) + "\n")

    known = read_known()
    failures = []
    for name, (tag, n) in known.items():
        if name not in names:
            failures.append(f"{os.path.basename(KNOWN_LIST)}:{n}: no such cell: {name}")
    for c in chosen:
        outcome, detail = result[c.name]
        tag, n = known.get(c.name, (None, None))
        if outcome == "right":
            if tag:
                failures.append(f"{c.name}: passes but is listed ({os.path.basename(KNOWN_LIST)}:{n}); remove the entry")
        elif tag is None or (tag == "refused") != (outcome == "refused"):
            failures.append(f"{c.name}: {outcome}: {detail}")

    count = collections.Counter(outcome for outcome, _ in result.values())
    listed = sum(1 for c in chosen if c.name in known and result[c.name][0] != "right")
    print(f"{len(chosen)} of {total} cells: {count['right']} right, {count['wrong']} wrong, {count['refused']} refused; "
          f"{listed} known; not applicable: " + ", ".join(f"{n} {f}" for f, n in absent.items()))
    if failures:
        print(f"{len(failures)} unexpected:")
        print("\n".join(failures[:200]))
        print(f"reproduce: {sys.argv[0]} --show <cell>")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
