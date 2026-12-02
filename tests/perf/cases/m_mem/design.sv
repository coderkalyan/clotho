// m_mem: module-level unpacked memory array (tier 1 micro).
//
// `logic [31:0] mem [0:N-1]` (N = 65536 words, 4-state) accessed with a dynamic index:
// per clock edge OPS=16 operations at a stride that cycles 1, 3, 17, 101; each operation
// writes one word, reads it back (read after write) and reads one more word elsewhere,
// folding both into a running checksum. At the end the whole array is folded, which
// checks every store. Unit of work: one clock cycle. Expected final line: ref.py.
module mem_dut #(
    parameter int CYCLES = 1
) (
    input clk
);
  localparam int N = 65536;
  localparam bit [31:0] MASK = N - 1;
  localparam int OPS = 16;

  logic [31:0] mem[0:N-1];
  logic [31:0] acc = 32'd0;
  logic [31:0] idx = 32'd0;
  logic [31:0] cnt = 32'd0;
  logic [31:0] fold;
  logic [31:0] stride;
  int cyc = 0;

  initial begin
    for (int i = 0; i < N; i++) mem[i] = i * 32'h01010101 + 32'd7;
  end

  always @(posedge clk) begin
    if (cyc == CYCLES) begin
      fold = 32'd0;
      for (int i = 0; i < N; i++) fold = fold * 3 + mem[i];
      $display("m_mem ops=%0d acc=%08x fold=%08x", cnt, acc, fold);
      $finish;
    end else begin
      case (cyc & 3)
        0: stride = 32'd1;
        1: stride = 32'd3;
        2: stride = 32'd17;
        default: stride = 32'd101;
      endcase
      for (int j = 0; j < OPS; j++) begin
        idx = (idx + stride) & MASK;
        mem[idx] = (acc ^ cnt) * 32'h9E3779B1 + idx;
        acc = acc * 5 + mem[idx];
        acc = acc + mem[(idx*7+3)&MASK];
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

  mem_dut #(.CYCLES(CYCLES)) dut (.clk(clk));
endmodule
