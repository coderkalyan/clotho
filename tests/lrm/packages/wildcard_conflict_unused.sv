// 26.3, Table 26-1: two wildcard imports may share a name that is not referenced directly.
package p;
  int c = 10;
  int a = 1;
endpackage

package q;
  int c = 20;
  int b = 2;
endpackage

module top;
  import p::*;
  import q::*;
  initial $display("a %0d, b %0d, q::c %0d", a, b, q::c);
endmodule
