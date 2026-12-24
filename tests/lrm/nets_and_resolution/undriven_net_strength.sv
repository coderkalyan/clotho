// 6.6, 28.11: a net without a driver has the strength of high impedance.
module top;
  wire w;
  initial #1 $display("%v", w);
endmodule
