#!/usr/bin/env python3
"""Independent reference for the veer_el2 case (no RTL simulator involved).

The firmware is EEMBC CoreMark (the commit pinned in fetch.sh, fetched into fw/cm) configured
for the "profile generation run": PROFILE_RUN, TOTAL_DATA_SIZE=1200 (400 bytes per algorithm),
seeds 8, 8, 8, ITERATIONS from the file `iterations`. CoreMark validates itself:

  * core_main.c holds the known CRCs of the list, matrix and state kernels for the five seed
    configurations it recognises, and the CRC of the seeds that selects the configuration.
    They are read from the C source here (nothing is copied from a simulator or a log).
  * crcfinal is the CRC over the per-iteration CRCs, so it depends on ITERATIONS and is
    defined only by running the benchmark. It is obtained by compiling the same C sources and
    this case's own port (fw/port/core_portme.[ch]) for this host and running them with the
    same seeds and iteration count. Only the timer read (the mcycle CSR) and the output
    routine are replaced, as any CoreMark port does. The host run must itself print
    "Correct operation validated", and its list/matrix/state CRCs must equal the tables.
  * "Total ticks" is the length of the timed region in clock cycles; it comes from the RTL
    and has no reference. The check only requires a number there; every tool must print the
    same one (the survey compares the matched text across tools).

The script prints the report the firmware must print and asserts that case.toml's
[check] stdout_regex matches it (and rejects a corrupted crcfinal, a missing validation line,
or a wrong iteration count).

usage: ref.py        (after fetch.sh)
"""
import re
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path

HERE = Path(__file__).resolve().parent
CM = HERE / "fw" / "cm"
PORT = HERE / "fw" / "port"
TOTAL_DATA_SIZE = 1200
NUM_ALGORITHMS = 3                       # list, matrix, state
SEEDS = "seed1=0x8, seed2=0x8, seed3=0x8"   # PROFILE_RUN in the port's core_portme.c

HOST_IO = r"""
#include <stdarg.h>
#include <stdio.h>
int ee_printf(const char *fmt, ...)
{
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vprintf(fmt, ap);
    va_end(ap);
    return n;
}
"""


def known_crcs(core_main):
    tables = {}
    for name in ("list", "matrix", "state"):
        m = re.search(name + r"_known_crc\[\]\s*=\s*\{([^}]*)\}", core_main)
        tables[name] = [int(v, 16) for v in re.findall(r"\(ee_u16\)0x([0-9a-fA-F]{4})", m.group(1))]
    cases = re.findall(r"case\s+(0x[0-9a-fA-F]{4}):\s*/\*\s*(.*?)\s*\*/\s*known_id\s*=\s*(\d)", core_main)
    return tables, cases


def host_run(iterations):
    """The CoreMark kernels and this case's port on the host: fake monotonic timer, vprintf."""
    port_c = (PORT / "core_portme.c").read_text()
    asm = '__asm__ volatile("csrr %0, mcycle" : "=r"(c));'
    assert asm in port_c, "core_portme.c no longer reads mcycle the way ref.py expects"
    port_c = port_c.replace(asm, "{ static ee_u32 t; t += 1000; c = t; }")
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        (tmp / "core_portme.c").write_text(port_c)
        (tmp / "host_io.c").write_text(HOST_IO)
        exe = tmp / "coremark_host"
        cmd = ["gcc", "-O2", f"-DITERATIONS={iterations}", "-DPROFILE_RUN=1",
               f"-DTOTAL_DATA_SIZE={TOTAL_DATA_SIZE}", '-DFLAGS_STR="host"',
               f"-I{PORT}", f"-I{CM}",
               *(str(CM / f) for f in ("core_list_join.c", "core_main.c", "core_matrix.c",
                                       "core_state.c", "core_util.c")),
               str(tmp / "core_portme.c"), str(tmp / "host_io.c"), "-o", str(exe)]
        subprocess.run(cmd, check=True, capture_output=True)
        return subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout


def field(out, label):
    m = re.search(rf"^{re.escape(label)}\s*:\s*(.*)$", out, re.M)
    assert m, f"host CoreMark output has no '{label}' line:\n{out}"
    return m.group(1).strip()


def main():
    iterations = int((HERE / "iterations").read_text())
    tables, cases = known_crcs((CM / "core_main.c").read_text())
    size = TOTAL_DATA_SIZE // NUM_ALGORITHMS
    sel = [(seedcrc, cid) for seedcrc, comment, cid in cases
           if comment == f"{SEEDS}, size {size} per algorithm"]
    assert len(sel) == 1, f"no unique seed configuration for size {size}: {cases}"
    seedcrc, kid = int(sel[0][0], 16), int(sel[0][1])
    want = {"seedcrc": seedcrc, "list": tables["list"][kid], "matrix": tables["matrix"][kid],
            "state": tables["state"][kid]}
    print(f"core_main.c: '{SEEDS}, size {size}' -> seedcrc {seedcrc:#06x}, known_id {kid}: "
          f"list {want['list']:#06x} matrix {want['matrix']:#06x} state {want['state']:#06x}")

    out = host_run(iterations)
    assert "Correct operation validated" in out, f"host CoreMark did not validate:\n{out}"
    got = {"seedcrc": int(field(out, "seedcrc"), 16), "list": int(field(out, "[0]crclist"), 16),
           "matrix": int(field(out, "[0]crcmatrix"), 16), "state": int(field(out, "[0]crcstate"), 16)}
    assert got == want, f"host run {got} disagrees with core_main.c tables {want}"
    final = int(field(out, "[0]crcfinal"), 16)
    assert int(field(out, "Iterations")) == iterations
    print(f"host run, {iterations} iteration(s): crcfinal {final:#06x}, validated")

    ticks = 123456   # any number: the cycle count has no reference (see above)
    report = ("Profile generation run parameters for coremark.\n"
              f"CoreMark Size    : {size}\n"
              f"Total ticks      : {ticks}\n"
              f"Total time (secs): {ticks}\n"
              f"Iterations       : {iterations}\n"
              "Compiler version : GCC\n"
              "Compiler flags   : -O3\n"
              "Memory location  : STATIC\n"
              f"seedcrc          : {seedcrc:#06x}\n"
              f"[0]crclist       : {want['list']:#06x}\n"
              f"[0]crcmatrix     : {want['matrix']:#06x}\n"
              f"[0]crcstate      : {want['state']:#06x}\n"
              f"[0]crcfinal      : {final:#06x}\n"
              "Correct operation validated. See README.md for run and reporting rules.\n")
    print(report, end="")
    with open(HERE / "case.toml", "rb") as f:
        regex = tomllib.load(f)["check"]["stdout_regex"]
    assert re.search(regex, report), f"case.toml stdout_regex does not match the expected report:\n{regex}"
    assert not re.search(regex, report.replace(f"{final:#06x}", f"{final ^ 1:#06x}")), \
        "regex does not pin crcfinal"
    assert not re.search(regex, report.replace("Correct operation validated", "Errors detected")), \
        "regex does not require the validation line"
    assert not re.search(regex, report.replace(f"Iterations       : {iterations}",
                                               f"Iterations       : {iterations + 1}")), \
        "regex does not pin the iteration count"
    assert not re.search(regex, report.replace(f"Total ticks      : {ticks}", "Total ticks      : x")), \
        "regex does not require a tick count"
    print("case.toml stdout_regex matches the expected report: ok")


if __name__ == "__main__":
    sys.exit(main())
