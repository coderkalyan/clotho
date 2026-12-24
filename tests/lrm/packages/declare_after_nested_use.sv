// 26.3 example 1: a reference in a nested scope imports into the scope of the wildcard import.
package p;
  int x;
endpackage

module top;
  import p::*;
  if (1) begin : b
    initial x = 1;
  end
  int x;
endmodule
