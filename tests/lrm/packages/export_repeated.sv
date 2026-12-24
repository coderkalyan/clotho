// 26.6 example p5: several exports may export the same declaration, also by different packages.
package p1;
  int x = 1;
endpackage

package p4;
  import p1::*;
  export p1::x;
  export p1::x;
  export p1::*;
  export *::*;
endpackage

package p5;
  import p4::*;
  import p1::*;
  export p1::x;
  export p4::x;
endpackage

module top;
  import p5::*;
  initial $display("x %0d", x);
endmodule
