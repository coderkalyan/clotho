// 10.5, 10.8: a variable initializer converts to the type of the variable.
module top;
  int       i = 2.5;
  real      r = 7;
  bit [3:0] b = 4'b1x0z;
  int       s = 4'shf;
  initial $display("%0d %.2f %b %0d", i, r / 2, b, s);
endmodule
