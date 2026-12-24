// 26.4 footnote 1: header imports are followed by a parameter list or a port list.
package p;
  int x = 1;
endpackage

module child import p::*; ; initial $display("x %0d", x); endmodule

module top;
  initial $display("done");
endmodule
