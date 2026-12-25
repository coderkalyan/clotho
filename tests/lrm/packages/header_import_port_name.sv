// 26.3, 26.4: a port declared under a header wildcard import hides the package item of its name.
package p;
  int level = 9;
  int other = 7;
endpackage

module child import p::*; (input logic [3:0] level);
  initial #1 $display("level %0d, other %0d", level, other);
endmodule

module top;
  child u(.level(4'd3));
endmodule
