// 26.3: a wildcard import does not claim a name that is not referenced before its declaration.
package p;
  int x = 1;
  int y = 2;
endpackage

module top;
  import p::*;
  int x = 7;
  initial $display("x %0d, y %0d, p::x %0d", x, y, p::x);
endmodule
