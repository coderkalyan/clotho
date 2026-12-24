// 26.4 footnote 1: header imports may be followed by an empty port list alone.
package p;
  int x = 1;
endpackage

module child import p::*; (); initial $display("x %0d", x); endmodule

module top;
  child u();
endmodule
