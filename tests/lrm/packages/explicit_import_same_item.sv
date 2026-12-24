// 26.3: a name taken from a wildcard import may be explicitly imported later from the same package.
package p;
  int c = 3;
endpackage

module top;
  import p::*;
  initial $display("wildcard %0d", c);
  import p::c;
  initial #1 $display("explicit %0d", c);
endmodule
