// A cycle delay cannot be a min:typ:max expression.
module top;
  bit clk, a, b;
  cover property (@(posedge clk) a ##(1:2:3) b) $display("match");
endmodule
