// 26.3: a hierarchical reference into a scope does not reach a name imported there.
package p;
  int x = 1;
endpackage

module child;
  import p::*;
  int y = x;
endmodule

module top;
  child u();
  initial $display("x %0d", u.x);
endmodule
