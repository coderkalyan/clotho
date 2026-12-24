// A cycle delay has to result in an integer value.
module top;
  bit clk, a, b;
  cover property (@(posedge clk) a ##(1.5) b) $display("match");
endmodule
