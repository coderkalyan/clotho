// 26.3: a name declared in a scope is not explicitly imported into it.
package p;
  int x = 1;
endpackage

module top;
  int x;
  import p::x;
  initial $display("done");
endmodule
