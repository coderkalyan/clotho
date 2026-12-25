// The label of a concurrent assertion is part of the name %m prints in its
// action block.
module top;
  logic clk = 1'b0;
  rule_a: assert property (@(posedge clk) 1'b1) $display("%m");
  initial #1 clk = 1'b1;
endmodule
