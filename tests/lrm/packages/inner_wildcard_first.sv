// 26.3: the wildcard imports of a scope are searched before the declarations of the outer scope.
package p;
  int x = 1;
endpackage

module top;
  int x = 5;
  if (1) begin : b
    import p::*;
    initial $display("x %0d", x);
  end
endmodule
