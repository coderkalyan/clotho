// Evaluations that overlap in time do not share what they have seen. In the first
// two sequences one attempt starts the operand at two ticks in a row; in the third
// the attempts from ticks 0 and 2 overlap.
//   and: from tick 1 only a ##1 b matches (at 2), and from tick 2 only c ##2 d (at
//        4), which is no match of either evaluation. From tick 5 both match.
//   goto: from tick 1 the second f is at 3, from tick 2 or 3 it is at 5.
module top;
  bit clk, s, a, b, c, d, e, f;
  int tick;
  string and_within, goto_within, goto_attempts;
  localparam bit [0:8] S = 9'b1000_1000_0;
  localparam bit [0:8] A = 9'b0110_0100_0;
  localparam bit [0:8] B = 9'b0010_0010_0;
  localparam bit [0:8] C = 9'b0110_0100_0;
  localparam bit [0:8] D = 9'b0000_1001_0;
  localparam bit [0:8] E = 9'b1010_0000_0;
  localparam bit [0:8] F = 9'b0101_0100_0;

  cover sequence (@(posedge clk) s ##[1:2] ((a ##1 b) and (c ##2 d))) and_within = {and_within, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) s ##[1:2] f[->2]) goto_within = {goto_within, $sformatf(" %0d", tick)};
  cover sequence (@(posedge clk) e ##1 f[->2]) goto_attempts = {goto_attempts, $sformatf(" %0d", tick)};

  initial begin
    for (tick = 0; tick < 9; tick++) begin
      s = S[tick]; a = A[tick]; b = B[tick]; c = C[tick];
      d = D[tick]; e = E[tick]; f = F[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("and, one attempt:%s", and_within);
    $display("goto, one attempt:%s", goto_within);
    $display("goto, two attempts:%s", goto_attempts);
    $finish;
  end
endmodule
