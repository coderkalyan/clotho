// 26.6 example p8: export *::* covers the imports from every package, also those after it.
package p7;
  int y = 7;
endpackage

package p1;
  int x = 1;
endpackage

package p8;
  export *::*;
  import p7::y;
  import p1::x;
endpackage

module top;
  import p8::*;
  initial $display("x %0d, y %0d", x, y);
endmodule
