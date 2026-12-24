// 26.5: a name taken from a wildcard import is not explicitly imported later from another package.
package p;
  int c = 10;
endpackage

package q;
  int c = 20;
endpackage

module top;
  import q::*;
  initial $display("c %0d", c);
  import p::c;
endmodule
