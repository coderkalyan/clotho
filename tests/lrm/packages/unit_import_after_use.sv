// 3.12.1: an import into the compilation-unit scope does not serve a reference before it.
package p;
  int x = 1;
endpackage

module top;
  initial $display("x %0d", x);
endmodule

import p::*;
