// SystemVerilog testbench for the Ibex simple system (lowRISC/ibex v2.1.0, examples/simple_system,
// 'small' configuration) running CoreMark.
//
// The stock driver is C++ (Verilator only): it clocks the SoC, loads the ELF into the RAM and the
// SoC's simulator_ctrl peripheral writes the firmware's console output to ibex_simple_system.log.
// This bench replaces the driver in SystemVerilog so an event-driven simulator can run the same
// SoC end to end:
//
//   * ibex_simple_system is instantiated unmodified. Its parameters default to the 'small'
//     configuration of ibex_configs.yaml (RV32E=0, RV32M=RV32MFast, RV32B=RV32BNone,
//     RegFile=RegFileFF, no branch-target ALU, no writeback stage, no I-cache, no PMP, no
//     performance counters); only the RAM image, loaded by $readmemh, is set.
//   * Without VERILATOR defined the SoC makes its own clock (2 time units, rising at 2, 4, ...) and
//     reset (low until t=8); under Verilator it takes them from IO_CLK / IO_RST_N. The bench drives
//     the same waveforms into those ports, so every tool sees the same clock and reset.
//   * The firmware's characters (stores to simulator_ctrl's CHAR_OUT register) are echoed to stdout
//     one whole line at a time, so BENCH_MARK lines can never split a line the check looks for.
//   * The SoC ends the run itself: the firmware's final write to simulator_ctrl's control register
//     makes it print "Terminating simulation by software request." and $finish. A cycle watchdog
//     is the only other end.
//   * The check is in case.toml: CoreMark prints its own validation, and ref.py derives the
//     expected values (see there).
//   * The stock RVFI tracer would write one line per retired instruction to
//     trace_core_00000000.log (tens of MB per run). It is switched off, as the plusarg
//     +ibex_tracer_enable=0 would (the variable ibex_tracer.sv's initial block sets), after that
//     block has run and before the first instruction retires. Set TRACE=1 for the stock behaviour.

module tb_ibex #(
    parameter bit TRACE = 1'b0
);

  localparam integer MAX_CYCLES = 4000000;      // watchdog; the firmware ends the run long before

  reg io_clk = 1'b0;
  reg io_rst_n;

  initial begin
    io_rst_n = 1'b0;
    #8 io_rst_n = 1'b1;
  end

  always begin
    #1 io_clk = 1'b0;
    #1 io_clk = 1'b1;
  end

  ibex_simple_system #(
      .SRAMInitFile("coremark.hex")
  ) dut (
      .IO_CLK(io_clk),
      .IO_RST_N(io_rst_n)
  );

  // The SoC's clock, whichever of the two ways it got it.
  wire clk = dut.clk_sys;

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));
`endif

  initial begin
    if (!TRACE) begin
      #1;
      dut.u_top.u_ibex_tracer.trace_log_enable = 1'b0;
    end
  end

  // Console: simulator_ctrl writes the low byte of a store to offset 0 of its 1 KiB window
  // (CHAR_OUT_ADDR = 0, be[0] set) to its log file; echo the same stores.
  localparam integer LINE_MAX = 256;
  reg [7:0] line [0:LINE_MAX-1];
  integer len = 0;
  integer i;

  always @(posedge clk) begin
    if (dut.rst_sys_n && dut.u_simulator_ctrl.req_i && dut.u_simulator_ctrl.we_i &&
        dut.u_simulator_ctrl.addr_i[9:2] == 8'h00 && dut.u_simulator_ctrl.be_i[0]) begin
      if (dut.u_simulator_ctrl.wdata_i[7:0] == 8'h0a) begin
        for (i = 0; i < len; i = i + 1) $write("%c", line[i]);
        $write("\n");
        len = 0;
      end else if (len < LINE_MAX) begin
        line[len] = dut.u_simulator_ctrl.wdata_i[7:0];
        len = len + 1;
      end
    end
  end

  integer cycles = 0;
  always @(posedge clk) begin
    cycles = cycles + 1;
    if (cycles == MAX_CYCLES) begin
      $display("IBEX TIMEOUT after %0d cycles", cycles);
      $finish;
    end
  end

endmodule
