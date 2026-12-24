// Table 26-1: an explicit import wins over a wildcard import in the same scope, in either order.
package p;
  int c = 10;
  int d = 11;
endpackage

package q;
  int c = 20;
endpackage

module top;
  if (1) begin : wildcard_then_explicit
    import p::*;
    import q::c;
    initial #1 $display("explicit last: c %0d, d %0d", c, d);
  end
  if (1) begin : explicit_then_wildcard
    import q::c;
    import p::*;
    initial #2 $display("wildcard last: c %0d, d %0d", c, d);
  end
endmodule
