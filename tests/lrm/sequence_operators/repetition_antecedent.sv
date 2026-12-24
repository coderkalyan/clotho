// An implication checks its consequent at every match of the antecedent. s is true
// at ticks 0 and 2, f at 1, 3 and 5, and g at 1, 2 and 3.
//   f[->2] ends at 3 and 5, for one attempt each: g is false at 5.
//   f[=1] ends at 1 and 2 for the first attempt, and at 3 and 4 for the second:
//   g is false at 4, after it was true at the first match.
module top;
  bit clk, s, f, g;
  int tick;
  int goto_failures, nonconsecutive_failures;
  localparam bit [0:5] S = 6'b101000;
  localparam bit [0:5] F = 6'b010101;
  localparam bit [0:5] G = 6'b011100;

  assert property (@(posedge clk) s ##1 f[->2] |-> g) else goto_failures++;
  assert property (@(posedge clk) s ##1 f[=1] |-> g) else nonconsecutive_failures++;

  initial begin
    for (tick = 0; tick < 6; tick++) begin
      s = S[tick]; f = F[tick]; g = G[tick];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("goto failures: %0d", goto_failures);
    $display("nonconsecutive failures: %0d", nonconsecutive_failures);
    $finish;
  end
endmodule
