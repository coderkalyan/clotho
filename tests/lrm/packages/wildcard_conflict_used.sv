// 26.3, Table 26-1: a reference to a name that two wildcard imports provide is illegal.
package p;
  int c = 10;
endpackage

package q;
  int c = 20;
endpackage

module top;
  import p::*;
  import q::*;
  initial $display("c %0d", c);
endmodule
