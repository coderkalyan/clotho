// 26.6: export p1::* does not cover a declaration of p1 that was imported from p2.
package p1;
  int x = 1;
endpackage

package p2;
  import p1::x;
  export p1::x;
endpackage

package p3;
  import p2::x;
  export p1::*;
endpackage

module top;
  import p3::*;
  initial $display("x %0d", x);
endmodule
