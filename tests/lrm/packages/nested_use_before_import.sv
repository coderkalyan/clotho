// 26.3 example 2: a wildcard import serves only the references after it.
package p;
  int x;
endpackage

package p2;
  int x;
endpackage

module top;
  import p::*;
  if (1) begin : b
    initial x = 1;
    import p2::*;
    initial x = 2;
  end
  initial #1 $display("p::x %0d, p2::x %0d", p::x, p2::x);
endmodule
