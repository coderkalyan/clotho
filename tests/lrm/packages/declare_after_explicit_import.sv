// 26.3: a name explicitly imported into a scope is not declared later in it.
package p;
  int x = 1;
endpackage

module top;
  import p::x; int x;
  initial $display("done");
endmodule
