// 26.6: imports of one declaration by way of several packages do not conflict.
package p1;
  int x = 1;
endpackage

package p2;
  import p1::x;
  export p1::x;
endpackage

package p4;
  import p1::x;
  export p1::x;
endpackage

module by_wildcard;
  import p1::*;
  import p2::*;
  import p4::*;
  initial $display("wildcard x %0d", x);
endmodule

module by_name;
  import p1::x;
  import p2::x;
  import p4::x;
  initial #1 $display("explicit x %0d", x);
endmodule

module top;
  by_wildcard u1();
  by_name u2();
endmodule
