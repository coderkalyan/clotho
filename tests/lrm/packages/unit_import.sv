// 3.12.1: a package imported into the compilation-unit scope serves the modules after the import.
package p;
  int x = 1;
  int y = 2;
endpackage

import p::*;

module top;
  int y = 5;
  initial $display("x %0d, y %0d", x, y);
endmodule
