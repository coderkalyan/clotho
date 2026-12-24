// 11.4.3, Table 11-21: the exponent is self-determined, so a 2-bit sum in it
// drops its carry whatever the size of the base.
module test;
  logic [7:0] base = 8'd2;
  logic [1:0] a = 2'd3, b = 2'd1;
  initial $display("2 ** (a + b) = %0d", base ** (a + b));
endmodule
