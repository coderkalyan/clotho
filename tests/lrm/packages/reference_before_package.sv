// 3.12: a package is compiled before a reference to one of its items.
module top;
  initial $display("x %0d", p::x);
endmodule

package p;
  int x = 1;
endpackage
