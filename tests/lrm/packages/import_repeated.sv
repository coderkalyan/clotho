// 26.3: importing a name from the same package several times is allowed.
package p;
  int x = 1;
  int y = 2;
endpackage

module top;
  import p::x;
  import p::x, p::x;
  import p::*;
  import p::*;
  initial $display("x %0d, y %0d", x, y);
endmodule
