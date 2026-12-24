// 3.12.1: a nested module searches the imports of its enclosing module before the compilation unit.
package p;
  int x = 1;
endpackage

int x = 9;

module top;
  import p::*;
  module inner;
    initial $display("x %0d", x);
  endmodule
  inner u();
endmodule
