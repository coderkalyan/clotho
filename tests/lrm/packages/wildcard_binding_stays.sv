// 26.3: a name taken from a wildcard import is locally visible, so a later wildcard cannot compete.
package p;
  int x = 1;
endpackage

package q;
  int x = 2;
endpackage

module top;
  import p::*;
  initial $display("first %0d", x);
  import q::*;
  initial #1 $display("second %0d", x);
endmodule
