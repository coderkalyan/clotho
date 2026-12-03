// Self-contained SystemVerilog testbench for rocket-chip's TestHarness
// (freechips.rocketchip.system.DefaultConfig: one RV64GC Rocket tile, 16 KiB L1
// I/D caches, TileLink coherence hub, debug module).
//
// The stock harness is C++ (emulator.cc: clock, reset, SimDTM/DPI, HTIF) around
// a Verilated TestHarness. This file replaces all of that with plain SystemVerilog
// so an event-driven simulator (clotho) can run firmware end to end, with no DPI:
//
//  * the clock and reset are generated here;
//  * the DRAM model (TestHarness.mem.srams.mem_ext.Memory, 64-bit words at 0x8000_0000;
//    16 MiB in stubs/mem_33554432x64.sv, 256 MiB in the generated RTL) is preloaded with coremark.hex via $readmemh;
//    the patched BootROM (0x1_0040, the power-on reset vector) jumps to it;
//  * the debug interface is held idle by stubs/SimDTM.sv (no DTM, no JTAG);
//  * the firmware's console and exit go through the 4 KiB MMIO RAM at
//    0x6000_0000 (TestHarness.mmio_mem): this testbench watches that RAM's write
//    port. A byte stored to 0x6000_0000 is printed; a word stored to 0x6000_0008
//    ends the run ($finish) and the exit code and cycle count are printed.
//
// Cycle counts are in clock cycles since reset was released.
//
// rocket_coremark_vcd: identical to ../rocket_coremark/tb_rocket.sv plus the bench_marker
// instance and the $dumpfile/$dumpvars below.

module tb_rocket;

  // Watchdog: CoreMark with ITER=1 needs well under 1M cycles. Hitting this
  // means a hang; no "EXIT" line is printed, so the check regex fails.
  localparam integer MAX_CYCLES   = 4_000_000;
  localparam integer RESET_CYCLES = 20;

  // MMIO RAM word indices (index = (addr - 0x6000_0000) >> 3).
  localparam [8:0] IO_PRINT_CHAR_IDX = 9'd0;   // 0x6000_0000
  localparam [8:0] IO_EXIT_IDX       = 9'd1;   // 0x6000_0008

  // ------------------------------------------------------------------
  // Clock and reset

  reg clk   = 1'b0;
  reg reset = 1'b1;
  always #5 clk = ~clk;

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));  // unit = rising clock edges from time 0
`endif

  // Full-design waveform (rocket_coremark_vcd): every signal under tb_rocket.
  initial begin
    $dumpfile("rocket_coremark_vcd.vcd");
    $dumpvars(0, tb_rocket);
  end

  initial begin
    reset = 1'b1;
    repeat (RESET_CYCLES) @(posedge clk);
    reset <= 1'b0;
  end

  // ------------------------------------------------------------------
  // Device under test: the elaborated TestHarness (clock, reset, io_success).
  // io_success comes from the (stubbed) SimDTM exit code and stays 0.

  wire success;

  TestHarness dut (
    .clock      (clk),
    .reset      (reset),
    .io_success (success)
  );

  // ------------------------------------------------------------------
  // Firmware load: 64-bit little-endian words from 0x8000_0000 (see fw/build_fw.sh).

  initial $readmemh("coremark.hex", dut.mem.srams.mem_ext.Memory);

  // ------------------------------------------------------------------
  // Cycle counter and watchdog

  integer cycle = 0;

  always @(posedge clk) begin
    if (!reset) begin
      cycle <= cycle + 1;
      if (cycle >= MAX_CYCLES) begin
        $write("\n*** TIMEOUT after %0d cycles ***\n", cycle);
        $finish;
      end
    end
  end

  // ------------------------------------------------------------------
  // Console / exit: watch the MMIO RAM write port.

  wire        io_wen   = dut.mmio_mem.srams.mem_ext.W0_en;
  wire [8:0]  io_waddr = dut.mmio_mem.srams.mem_ext.W0_addr;
  wire [7:0]  io_wmask = dut.mmio_mem.srams.mem_ext.W0_mask;
  wire [63:0] io_wdata = dut.mmio_mem.srams.mem_ext.W0_data;

  always @(posedge clk) begin
    if (!reset && io_wen) begin
      if (io_waddr == IO_PRINT_CHAR_IDX && io_wmask[0])
        $write("%c", io_wdata[7:0]);
      else if (io_waddr == IO_EXIT_IDX && io_wmask[0]) begin
        $write("\n*** EXIT %0d after %0d cycles ***\n", $signed(io_wdata[31:0]), cycle);
        $finish;
      end
    end
  end

endmodule
