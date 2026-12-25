// 26.3 example 1: a reference before the local declaration binds to the outer wildcard import.
package p;
  int x;
endpackage

module top;
  import p::*;
  if (1) begin : b
    initial x = 1;
    int x;
    initial x = 2;
  end
  initial #1 $display("p::x %0d, b.x %0d", p::x, b.x);
endmodule
