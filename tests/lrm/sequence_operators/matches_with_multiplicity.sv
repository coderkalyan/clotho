// Matches over the same interval are counted separately. At tick 0 both operands of
// or are true: two matches. The outer sequence of within spans ticks 1-2 and 1-3,
// and a, true at each of these ticks, fits in two places and in three. The two
// covers match at different ticks, so the order of the lines is fixed.
module top;
  bit clk, p, q, s, a;
  int tick;
  localparam bit [0:4] P = 5'b10000;
  localparam bit [0:4] Q = 5'b10000;
  localparam bit [0:4] S = 5'b01000;
  localparam bit [0:4] A = 5'b01110;

  cover sequence (@(posedge clk) p or q) $display("or: match at %0d", tick);
  cover sequence (@(posedge clk) a within (s ##[1:2] 1'b1)) $display("within: match at %0d", tick);

  initial begin
    for (tick = 0; tick < 5; tick++) begin
      p = P[tick]; q = Q[tick]; s = S[tick]; a = A[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $finish;
  end
endmodule
