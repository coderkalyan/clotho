// 23.7.1: a package-qualified name is not searched for outside the package.
int x = 1;

package p;
  int y = 2;
endpackage

module top;
  initial $display("x %0d", p::x);
endmodule
