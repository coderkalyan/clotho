// An input port's expression is a target, so unlike an output's it cannot be a sum.
module top(input .p(a + b));
  wire [3:0] a, b;
endmodule
