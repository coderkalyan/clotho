// 26.6: export p1::* does not export a name imported from another package.
package p7;
  int y = 7;
endpackage

package p1;
  int x = 1;
endpackage

package p8;
  import p7::y;
  import p1::x;
  export p1::*;
endpackage

module top;
  import p8::*;
  initial $display("y %0d", y);
endmodule
