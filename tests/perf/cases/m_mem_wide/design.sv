// m_mem_wide: packed-array twin of m_mem (tier 1 micro).
//
// One packed vector `logic [4095:0][31:0] pk` (131072 bits) accessed with a dynamic
// element index and a dynamic part-select: per clock edge OPS=16 operations at a stride
// that cycles 1, 3, 17, 101; each operation writes one element, reads it back (read after
// write), writes one byte lane of another element at a dynamic offset, and reads that
// element, folding the reads into a running checksum. At the end the whole vector is
// folded. Unit of work: one clock cycle. Expected final line: ref.py.
module wide_dut #(
    parameter int CYCLES = 1
) (
    input clk
);
  localparam int N = 4096;
  localparam bit [31:0] MASK = N - 1;
  localparam int OPS = 16;

  logic [N-1:0][31:0] pk;
  logic [31:0] acc = 32'd0;
  logic [31:0] idx = 32'd0;
  logic [31:0] cnt = 32'd0;
  logic [31:0] j;
  logic [4:0] b;
  logic [31:0] fold;
  logic [31:0] stride;
  int cyc = 0;

  initial begin
    for (int i = 0; i < N; i++) pk[i] = i * 32'h01010101 + 32'd7;
  end

  always @(posedge clk) begin
    if (cyc == CYCLES) begin
      fold = 32'd0;
      for (int i = 0; i < N; i++) fold = fold * 3 + pk[i];
      $display("m_mem_wide ops=%0d acc=%08x fold=%08x", cnt, acc, fold);
      $finish;
    end else begin
      case (cyc & 3)
        0: stride = 32'd1;
        1: stride = 32'd3;
        2: stride = 32'd17;
        default: stride = 32'd101;
      endcase
      for (int k = 0; k < OPS; k++) begin
        idx = (idx + stride) & MASK;
        pk[idx] = (acc ^ cnt) * 32'h9E3779B1 + idx;
        acc = acc * 5 + pk[idx];
        j = (idx * 7 + 3) & MASK;
        b = {cnt[1:0], 3'b000};
        pk[j][b+:8] = acc[15:8] ^ cnt[7:0];
        acc = acc + pk[j];
        cnt = cnt + 1;
      end
      cyc = cyc + 1;
    end
  end
endmodule

module top;
  localparam int CYCLES = 12000000;

  reg clk = 1'b0;
  always #5 clk = ~clk;

`ifdef BENCH_MARKS
  bench_marker bench_marker_i (.clk(clk));
`endif

  wide_dut #(.CYCLES(CYCLES)) dut (.clk(clk));
endmodule
