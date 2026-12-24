// 28.12.2: two ambiguous signals give a range that includes the levels of both.
module top;
  wire a, b;
  assign (pull1, highz0) a = 1'bx;    // PuH
  assign (highz1, weak0) a = 1'bx;    // WeL
  assign (strong1, highz0) b = 1'bx;  // StH
  assign (pull1, highz0) b = 1'bx;    // PuH
  initial #1 $display("%v %v", a, b);
endmodule
