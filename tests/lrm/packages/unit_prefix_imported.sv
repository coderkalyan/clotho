// 3.12.1, 26.3: $unit::x names a declaration of $unit; importing x does not declare it there.
package p;
  int x = 1;
endpackage

import p::x;

module top;
  initial $display("x %0d", $unit::x);
endmodule
