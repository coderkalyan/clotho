// 23.7.1: a visible variable named like a package takes the prefix of ::, and it is not a class.
package p;
  int x = 1;
endpackage

module top;
  int p = 3;
  initial $display("x %0d", p::x);
endmodule
