// 28.8, 28.14: the two sides of an rtran can differ, because each sees the other reduced.
module top;
  wire a, b;
  assign (strong1, strong0) a = 1'b1;
  assign (pull1, pull0) b = 1'b0;
  rtran r1 (a, b);
  initial #1 $display("%v %v", a, b);
endmodule
