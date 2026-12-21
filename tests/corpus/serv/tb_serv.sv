// Differential-corpus variant of tests/perf/cases/serv/tb_serv.sv: the whole design is dumped
// to serv.vcd and the run ends after `CORPUS_CYCLES clock cycles (case.toml). Orders the LRM
// leaves open (4.7) are taken out, so the run has one waveform: clock and reset take their
// first values by nonblocking assignment, and the run ends on a falling edge (see below).
//
// Self-checking SystemVerilog testbench for the SERV `servant` SoC (olofk/serv, ISC).
//
// The upstream bench (bench/servant_tb.v at the pinned SHA) is plain Verilog, pulls in the
// fusesoc `vlog_tb_utils` library, prints the UART text with $write and never checks or ends
// by itself. This bench keeps its shape -- clock, reset, servant, a UART receiver on the SoC's
// GPIO pin -- with no outside dependency, a receiver that counts clocks (so it does not depend
// on a time unit), and a check:
//
//   firmware  sw/zephyr_hello.hex from the SERV repository (staged by fetch.sh): the Zephyr
//             hello_world sample for the `service` board. Its console is the bit-banged UART
//             of zephyr/drivers/serial/uart_bitbang.c on servant's GPIO bit.
//   expected  EXPECT below. It comes from no simulator: the SERV README documents the two text
//             lines ("Both should yield an output ending with ..."), and ref.py, an RV32I
//             model that executes the image, yields the exact byte stream (CR LF included).
//   result    after the last expected byte the bench keeps simulating TAIL_CYCLES clocks and
//             fails on any further byte (the firmware parks in a `j .` loop with interrupts
//             off, so the model, ref.py, expects silence); then one line,
//             `SERV UART OK: <n> bytes: <text>`, and $finish. A wrong or extra byte, a framing
//             error or the watchdog print SERV UART FAIL / SERV TIMEOUT instead.
//             TAIL_CYCLES is the case's size knob; the text itself ends after a few 100k clocks.
//
// The clock period is 62 time units (as upstream: #31 half period) and the baud rate the
// firmware targets is 57600 at 16 MHz (README, sw/hello_uart.S), so one UART bit lasts
// 1e9 / (57600 * 62) = 280 clocks. The image touches RAM up to byte 0x26ef (ref.py), so the
// SoC is given 16 KiB (servant's `memsize`, a power of two).

module tb_serv;

  localparam integer N = 84;
  localparam [8*N-1:0] EXPECT =
      "***** Booting Zephyr OS zephyr-v1.14.1-4-gc7c2d62513fe *****\015\012Hello World! service\015\012";
  localparam integer BIT_CLKS = 280;
  localparam integer MAX_TEXT_CYCLES = 2000000;  // watchdog for the text: far past its end
  localparam integer TAIL_CYCLES = 2500000;      // clocks simulated, silently, after the text

  // Not declaration initializers. Those set the variables before any process starts (6.8),
  // but the port connections that carry them into servant are continuous assignments
  // evaluated at time zero (4.9.1), which take its nets from z to their values; a process
  // waiting on an edge of one sees that change or misses it depending on whether it reached
  // its event control first (4.7). A nonblocking assignment at time zero updates them in the
  // NBA region, after every process has reached its first event control.
  reg clk;
  reg rst;
  initial begin
    clk <= 1'b0;
    rst <= 1'b1;
  end
  wire q;

  always #31 clk = ~clk;

  // The corpus window: on the falling edge after `CORPUS_CYCLES rising ones. $finish on a
  // rising edge would race the design's own rising-edge processes in that time step (4.7).
  initial begin
    $dumpfile("serv.vcd");
    $dumpvars(0);
    repeat (`CORPUS_CYCLES) @(posedge clk);
    @(negedge clk);
    $display("CORPUS WINDOW END");
    $finish;
  end

  initial begin
    repeat (4) @(posedge clk);
    rst <= 1'b0;
  end

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));
`endif

  servant #(
      .memfile("src/zephyr_hello.hex"),
      .memsize(16384)
  ) dut (
      .wb_clk(clk),
      .wb_rst(rst),
      .q(q)
  );

  wire       rx_valid;
  wire [7:0] rx_data;
  wire       rx_framing_error;

  serv_uart_rx #(.BIT_CLKS(BIT_CLKS)) rx (
      .clk(clk), .rst(rst), .rx(q),
      .valid(rx_valid), .data(rx_data), .framing_error(rx_framing_error)
  );

  integer n = 0;                 // bytes accepted so far
  integer cycles = 0;
  integer tail = 0;
  integer i;
  reg [7:0] got [0:N-1];
  reg [7:0] want;

  always @(posedge clk) begin
    cycles = cycles + 1;
    if (n < N && cycles == MAX_TEXT_CYCLES) begin
      $display("SERV TIMEOUT: %0d cycles, %0d of %0d bytes received", cycles, n, N);
      $finish;
    end
    if (rx_framing_error) begin
      $display("SERV UART FAIL: framing error after %0d bytes", n);
      $finish;
    end
    if (rx_valid) begin
      if (n == N) begin
        $display("SERV UART FAIL: byte %02x after the end of the text", rx_data);
        $finish;
      end
      want = EXPECT[8*(N-1-n) +: 8];
      if (rx_data !== want) begin
        $display("SERV UART FAIL: byte %0d is %02x, expected %02x", n, rx_data, want);
        $finish;
      end
      got[n] = rx_data;
      n = n + 1;
    end
    if (n == N) begin
      tail = tail + 1;
      if (tail == TAIL_CYCLES) begin
        $write("SERV UART OK: %0d bytes: ", N);
        for (i = 0; i < N; i = i + 1)
          if (got[i] == 8'h0d) $write("\\r");
          else if (got[i] == 8'h0a) $write("\\n");
          else $write("%c", got[i]);
        $write("\n");
        $finish;
      end
    end
  end

endmodule


// 8N1 UART receiver (idle high, start bit low, eight data bits LSB first, stop bit high)
// clocked by the SoC clock. BIT_CLKS clocks per bit; each bit is sampled in its middle.
// The line is X before the firmware first drives it (4-state tools) or 0 (2-state tools);
// the receiver only arms after it has seen the line high, so neither reads as a start bit.
module serv_uart_rx #(
    parameter integer BIT_CLKS = 280
) (
    input  wire       clk,
    input  wire       rst,
    input  wire       rx,
    output reg        valid,          // one clock: `data` holds a received byte
    output reg  [7:0] data,
    output reg        framing_error   // sticky: a stop bit was not high
);
  reg [1:0] state;                    // 0 idle, 1 start bit, 2 data bits, 3 stop bit
  integer   cnt;
  reg [3:0] nbits;
  reg [7:0] sh;
  reg       armed;

  always @(posedge clk) begin
    valid <= 1'b0;
    if (rst) begin
      state <= 2'd0;
      armed <= 1'b0;
      framing_error <= 1'b0;
    end else begin
      case (state)
        2'd0: begin
          if (rx === 1'b1) armed <= 1'b1;
          else if (armed && rx === 1'b0) begin
            state <= 2'd1;
            cnt <= BIT_CLKS / 2;
          end
        end
        2'd1: begin                   // wait for the middle of the start bit
          if (cnt == 1) begin
            if (rx === 1'b0) begin
              state <= 2'd2;
              cnt <= BIT_CLKS;
              nbits <= 4'd0;
            end else state <= 2'd0;   // glitch, not a start bit
          end else cnt <= cnt - 1;
        end
        2'd2: begin                   // data bits, LSB first
          if (cnt == 1) begin
            sh <= {rx, sh[7:1]};
            nbits <= nbits + 4'd1;
            cnt <= BIT_CLKS;
            if (nbits == 4'd7) state <= 2'd3;
          end else cnt <= cnt - 1;
        end
        default: begin                // stop bit
          if (cnt == 1) begin
            state <= 2'd0;
            if (rx === 1'b1) begin
              valid <= 1'b1;
              data <= sh;
            end else framing_error <= 1'b1;
          end else cnt <= cnt - 1;
        end
      endcase
    end
  end
endmodule

// Several SERV files set `default_nettype none and do not restore it; the harness appends
// bench_marker.sv after the last file.
`default_nettype wire
