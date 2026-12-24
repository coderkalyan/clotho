// 26.3: a package is compiled before a scope that imports it.
module top;
  import p::x;
  initial $display("done");
endmodule

package p;
  int x = 1;
endpackage
