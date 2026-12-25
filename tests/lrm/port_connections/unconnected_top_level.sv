// 23.3.1, 23.2.2.3, 6.6: nothing is connected to the ports of a top-level module. Its
// inputs without a default are nets without a driver, so they are z.
module top(input wire [3:0] a, input b);
  initial #1 $display("%b %b", a, b);
endmodule
