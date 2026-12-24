// Table 26-1: p::c names the c of p whatever c means in the scope.
package p;
  int c = 10;
endpackage

package q;
  int c = 20;
endpackage

module top;
  if (1) begin : with_local
    int c = 1;
    initial #1 $display("local: c %0d, p::c %0d", c, p::c);
  end
  if (1) begin : with_explicit
    import q::c;
    initial #2 $display("explicit: c %0d, p::c %0d", c, p::c);
  end
  if (1) begin : with_wildcard
    import q::*;
    initial #3 $display("wildcard: c %0d, p::c %0d", c, p::c);
  end
endmodule
