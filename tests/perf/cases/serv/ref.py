#!/usr/bin/env python3
"""Independent reference for the serv case (pure Python, no RTL simulator involved).

src/zephyr_hello.hex (olofk/serv sw/, staged by fetch.sh) is the Zephyr hello_world sample
built for the `service` board. Its console is the bit-banged UART of
zephyr/drivers/serial/uart_bitbang.c: a byte is ten consecutive stores to the GPIO register
at 0x40000000 (start bit 0, eight data bits LSB first, stop bit 1; bit 0 of the stored word
is the pin). This script executes the image as an RV32I + Zicsr machine-mode hart
(RISC-V unprivileged spec ch. 2 and Zicsr; privileged spec: mstatus/mie/mip, trap entry,
mret, wfi) on the servant memory map (servant_mux.v / servant_timer.v: RAM at 0, GPIO at
0x40000000, mtime read and mtimecmp write at 0x80000000), collects the GPIO stores and
decodes the bytes. Timing is not modelled beyond a nominal mtime (CPI cycles per retired
instruction), which only decides when tick interrupts fire; the console text is synchronous
printk output and does not depend on it.

usage: ref.py [HEXFILE [RAM_BYTES]]
Prints the decoded text, the highest RAM address the image touched, and the testbench's
expected final line, and asserts that (a) the text contains the lines the SERV README
documents for this image and (b) case.toml's [check] stdout_regex matches the expected
final line. Any access outside RAM_BYTES (the servant `memsize`) is an error here, where the
RTL would silently alias it: the image must fit the RAM the testbench instantiates.
"""
import re
import sys
import tomllib
from pathlib import Path

HERE = Path(__file__).resolve().parent
M32 = 0xFFFFFFFF
DEFAULT_RAM_BYTES = 16384       # = memsize in tb_serv.sv (see README.md for why not 8192)
GPIO_BASE = 0x4000_0000         # servant_mux: adr[31:30] == 01
TIMER_BASE = 0x8000_0000        # servant_mux: adr[31] == 1
CPI = 56                        # nominal cycles per instruction; only moves tick interrupts
MAX_INSTR = 20_000_000
IDLE_WFI = 4                    # stop after this many wfi with no console bit in between

# README.md, "Running pre-built test software": "Both should yield an output ending with"
README_LINES = ["***** Booting Zephyr OS zephyr-v1.14.1-4-gc7c2d62513fe *****",
                "Hello World! service"]


class Fault(Exception):
    pass


def sx(v, bits):
    v &= (1 << bits) - 1
    return v - (1 << bits) if v >> (bits - 1) else v


class Hart:
    def __init__(self, words, ram_bytes):
        if 4 * len(words) > ram_bytes:
            raise Fault(f"image of {4 * len(words)} bytes does not fit {ram_bytes} bytes of RAM")
        self.ram = ram_bytes
        self.mem = bytearray(ram_bytes)
        for i, w in enumerate(words):
            self.mem[4 * i:4 * i + 4] = w.to_bytes(4, "little")
        self.max_addr = 4 * len(words) - 1    # highest RAM byte read or written so far
        self.x = [0] * 32
        self.pc = 0
        self.mie_bit = self.mpie = 0          # mstatus.MIE (bit 3), MPIE (bit 7)
        self.mie = self.mtvec = self.mscratch = self.mepc = self.mcause = self.mtval = 0
        self.mtimecmp = 0
        self.cycles = 0
        self.instret = 0
        self.gpio = None                      # unknown until the first store
        self.bits = []                        # GPIO stores, in order
        self.wfi_since_bit = 0
        self.last_bit_instret = 0

    # --- memory map --------------------------------------------------------------------
    def mtime(self):
        return self.cycles & M32

    def timer_pending(self):
        return sx(self.mtime() - self.mtimecmp, 32) >= 0

    def load(self, a, n):
        if a % n:
            raise Fault(f"misaligned load {a:#x}/{n} at pc {self.pc:#x}")
        if a + n <= self.ram:
            self.max_addr = max(self.max_addr, a + n - 1)
            return int.from_bytes(self.mem[a:a + n], "little")
        if GPIO_BASE <= a < TIMER_BASE:
            if self.gpio is None:
                raise Fault(f"GPIO read before any store at pc {self.pc:#x}")
            return self.gpio
        if a >= TIMER_BASE:
            return self.mtime()
        raise Fault(f"load from {a:#x} outside the {self.ram}-byte RAM at pc {self.pc:#x}")

    def store(self, a, n, v):
        if a % n:
            raise Fault(f"misaligned store {a:#x}/{n} at pc {self.pc:#x}")
        if a + n <= self.ram:
            self.max_addr = max(self.max_addr, a + n - 1)
            self.mem[a:a + n] = (v & ((1 << (8 * n)) - 1)).to_bytes(n, "little")
        elif GPIO_BASE <= a < TIMER_BASE:
            self.gpio = v & 1
            self.bits.append(self.gpio)
            self.wfi_since_bit = 0
            self.last_bit_instret = self.instret
        elif a >= TIMER_BASE:
            self.mtimecmp = v & M32
        else:
            raise Fault(f"store to {a:#x} outside the {self.ram}-byte RAM at pc {self.pc:#x}")

    # --- CSRs (machine mode) -----------------------------------------------------------
    def csr_read(self, n):
        if n == 0x300:
            return (self.mpie << 7) | (self.mie_bit << 3) | (3 << 11)
        if n == 0x304:
            return self.mie
        if n == 0x305:
            return self.mtvec
        if n == 0x340:
            return self.mscratch
        if n == 0x341:
            return self.mepc
        if n == 0x342:
            return self.mcause
        if n == 0x343:
            return self.mtval
        if n == 0x344:
            return (1 << 7) if self.timer_pending() else 0
        raise Fault(f"unmodelled CSR {n:#x} read at pc {self.pc:#x}")

    def csr_write(self, n, v):
        v &= M32
        if n == 0x300:
            self.mie_bit, self.mpie = (v >> 3) & 1, (v >> 7) & 1
        elif n == 0x304:
            self.mie = v & 0x80               # the timer is the only interrupt source
        elif n == 0x305:
            self.mtvec = v & ~3 & M32
        elif n == 0x340:
            self.mscratch = v
        elif n == 0x341:
            self.mepc = v & ~3 & M32
        elif n == 0x342:
            self.mcause = v
        elif n == 0x343:
            self.mtval = v
        elif n == 0x344:
            pass                              # mip.MTIP is read-only
        else:
            raise Fault(f"unmodelled CSR {n:#x} write at pc {self.pc:#x}")

    def trap(self, cause, epc, interrupt=False):
        self.mepc = epc
        self.mcause = (0x8000_0000 if interrupt else 0) | cause
        self.mpie, self.mie_bit = self.mie_bit, 0
        self.pc = self.mtvec

    # --- one instruction ---------------------------------------------------------------
    def step(self):
        if self.mie_bit and (self.mie & 0x80) and self.timer_pending():
            self.trap(7, self.pc, interrupt=True)
        pc = self.pc
        if pc % 4 or pc + 4 > self.ram:
            raise Fault(f"fetch from {pc:#x}")
        ins = int.from_bytes(self.mem[pc:pc + 4], "little")
        if ins & 3 != 3:
            raise Fault(f"compressed instruction {ins & 0xffff:#06x} at {pc:#x}")
        x = self.x
        op, rd, f3 = ins & 0x7F, (ins >> 7) & 31, (ins >> 12) & 7
        rs1, rs2, f7 = (ins >> 15) & 31, (ins >> 20) & 31, ins >> 25
        a, b = x[rs1], x[rs2]
        imm_i = sx(ins >> 20, 12)
        npc = (pc + 4) & M32
        val = None
        self.cycles += CPI
        self.instret += 1

        if op == 0x37:                                        # LUI
            val = ins & 0xFFFFF000
        elif op == 0x17:                                      # AUIPC
            val = (pc + (ins & 0xFFFFF000)) & M32
        elif op == 0x6F:                                      # JAL
            imm = sx((((ins >> 31) & 1) << 20) | (((ins >> 12) & 0xFF) << 12) |
                     (((ins >> 20) & 1) << 11) | (((ins >> 21) & 0x3FF) << 1), 21)
            val, npc = npc, (pc + imm) & M32
        elif op == 0x67:                                      # JALR
            val, npc = npc, ((a + imm_i) & M32) & ~1
        elif op == 0x63:                                      # branches
            imm = sx((((ins >> 31) & 1) << 12) | (((ins >> 7) & 1) << 11) |
                     (((ins >> 25) & 0x3F) << 5) | (((ins >> 8) & 0xF) << 1), 13)
            sa, sb = sx(a, 32), sx(b, 32)
            taken = {0: a == b, 1: a != b, 4: sa < sb, 5: sa >= sb, 6: a < b, 7: a >= b}.get(f3)
            if taken is None:
                return self.illegal(pc, ins)
            if taken:
                npc = (pc + imm) & M32
        elif op == 0x03:                                      # loads
            ea = (a + imm_i) & M32
            n = {0: 1, 1: 2, 2: 4, 4: 1, 5: 2}.get(f3)
            if n is None:
                return self.illegal(pc, ins)
            val = self.load(ea, n)
            if f3 in (0, 1):
                val = sx(val, 8 * n) & M32
        elif op == 0x23:                                      # stores
            imm = sx(((ins >> 25) << 5) | ((ins >> 7) & 31), 12)
            n = {0: 1, 1: 2, 2: 4}.get(f3)
            if n is None:
                return self.illegal(pc, ins)
            self.store((a + imm) & M32, n, b)
        elif op == 0x13:                                      # OP-IMM
            sh = rs2
            if f3 == 0:
                val = (a + imm_i) & M32
            elif f3 == 2:
                val = int(sx(a, 32) < imm_i)
            elif f3 == 3:
                val = int(a < (imm_i & M32))
            elif f3 == 4:
                val = (a ^ imm_i) & M32
            elif f3 == 6:
                val = (a | imm_i) & M32
            elif f3 == 7:
                val = (a & imm_i) & M32
            elif f3 == 1 and f7 == 0:
                val = (a << sh) & M32
            elif f3 == 5 and f7 in (0, 0x20):
                val = (a >> sh) if f7 == 0 else (sx(a, 32) >> sh) & M32
            else:
                return self.illegal(pc, ins)
        elif op == 0x33:                                      # OP
            if f7 not in (0, 0x20) or (f7 == 0x20 and f3 not in (0, 5)):
                return self.illegal(pc, ins)
            sh = b & 31
            if f3 == 0:
                val = (a - b if f7 else a + b) & M32
            elif f3 == 1:
                val = (a << sh) & M32
            elif f3 == 2:
                val = int(sx(a, 32) < sx(b, 32))
            elif f3 == 3:
                val = int(a < b)
            elif f3 == 4:
                val = a ^ b
            elif f3 == 5:
                val = (a >> sh) if f7 == 0 else (sx(a, 32) >> sh) & M32
            elif f3 == 6:
                val = a | b
            else:
                val = a & b
        elif op == 0x0F:                                      # FENCE / FENCE.I: no-op
            pass
        elif op == 0x73:                                      # SYSTEM
            if f3 == 0:
                if ins == 0x00000073:                         # ECALL (from M-mode: cause 11)
                    self.trap(11, pc)
                    return
                if ins == 0x00100073:                         # EBREAK
                    self.trap(3, pc)
                    return
                if ins == 0x30200073:                         # MRET
                    self.mie_bit, self.mpie = self.mpie, 1
                    npc = self.mepc
                elif ins == 0x10500073:                       # WFI: sleep until the timer fires
                    self.wfi_since_bit += 1
                    if not (self.mie & 0x80 and self.timer_pending()):
                        self.cycles += (self.mtimecmp - self.mtime()) & M32
                else:
                    return self.illegal(pc, ins)
            else:
                csr = ins >> 20
                src = rs1 if f3 >= 5 else a
                old = self.csr_read(csr)
                if f3 in (1, 5):
                    new = src
                elif f3 in (2, 6):
                    new = old | src
                elif f3 in (3, 7):
                    new = old & ~src
                else:
                    return self.illegal(pc, ins)
                if f3 in (1, 5) or rs1 != 0:                  # csrrs/c with rs1=x0 do not write
                    self.csr_write(csr, new)
                val = old
        else:
            return self.illegal(pc, ins)

        if val is not None and rd:
            x[rd] = val & M32
        self.pc = npc

    def illegal(self, pc, ins):
        raise Fault(f"illegal/unsupported instruction {ins:#010x} at pc {pc:#x}")


def read_hex(path):
    return [int(tok, 16) for tok in Path(path).read_text().split()]


def decode_uart(bits):
    """Bit stream (one entry per GPIO store) -> bytes. Idle level is 1; 8N1, LSB first."""
    out, i = [], 0
    while i < len(bits):
        if bits[i] == 1:                                      # idle
            i += 1
            continue
        if i + 9 >= len(bits):
            break                                             # partial character
        data = bits[i + 1:i + 9]
        if bits[i + 9] != 1:
            raise Fault(f"framing error at store {i}")
        out.append(sum(bit << k for k, bit in enumerate(data)))
        i += 10
    return bytes(out)


def run(words, ram_bytes):
    """Execute until the firmware parks: `j .` with interrupts off (nothing can wake it), or
    IDLE_WFI wfi in a row with no console bit in between."""
    h = Hart(words, ram_bytes)
    while h.instret < MAX_INSTR:
        pc = h.pc
        h.step()
        if h.pc == pc and h.mie_bit == 0:
            break
        if h.wfi_since_bit >= IDLE_WFI:
            break
    else:
        raise Fault(f"no terminal state within {MAX_INSTR} instructions")
    return h, decode_uart(h.bits)


def escaped(data):
    return "".join({13: "\\r", 10: "\\n"}.get(c, chr(c)) for c in data)


def final_line(data):
    """The line tb_serv.sv prints when the decoded stream matches its expectation."""
    return f"SERV UART OK: {len(data)} bytes: {escaped(data)}"


def main():
    hexfile = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "src" / "zephyr_hello.hex"
    ram = int(sys.argv[2]) if len(sys.argv) > 2 else DEFAULT_RAM_BYTES
    words = read_hex(hexfile)
    h, data = run(words, ram)
    text = data.decode("ascii")
    print(f"image: {len(words)} words; RAM {ram} bytes; highest RAM byte touched {h.max_addr:#x}")
    print(f"instructions retired: {h.instret}  console bits: {len(h.bits)}  "
          f"retired at the last console store: {h.last_bit_instret}  halted at pc {h.pc:#x}")
    print("decoded:", repr(text))
    lines = text.replace("\r\n", "\n").split("\n")
    for want in README_LINES:
        assert want in lines, f"README line missing from the decoded text: {want!r}"
    print("README lines present: ok")
    line = final_line(data)
    print(line)
    case_toml = HERE / "case.toml"
    if case_toml.exists():
        with open(case_toml, "rb") as f:
            regex = tomllib.load(f)["check"]["stdout_regex"]
        assert re.search(regex, line), f"case.toml stdout_regex does not match the expected line: {regex}"
        assert not re.search(regex, line.replace("Hello", "Hallo")), "regex does not pin the text"
        print("case.toml stdout_regex matches the expected line: ok")


if __name__ == "__main__":
    main()
