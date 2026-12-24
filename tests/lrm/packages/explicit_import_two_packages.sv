// 26.3, Table 26-1: one name is not explicitly imported from two packages.
package p;
  int x = 1;
endpackage

package q;
  int x = 2;
endpackage

module top;
  import p::x, q::x;
  initial $display("done");
endmodule
