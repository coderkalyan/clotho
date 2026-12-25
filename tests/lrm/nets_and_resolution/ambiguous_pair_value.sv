// 28.12.2, 28.11: two ambiguous signals give a range that includes the levels of both. It
// has levels in the 0 part and in the 1 part, so the value is x.
module top;
  wire a, b;
  assign (pull1, highz0) a = 1'bx;    // PuH
  assign (highz1, weak0) a = 1'bx;    // WeL
  assign (strong1, highz0) b = 1'bx;  // StH
  assign (pull1, highz0) b = 1'bx;    // PuH
  initial #1 $display("%b %b", a, b);
endmodule
