// 9.4 syntax: an event control takes a package-scoped name without parentheses.
package pkg;
  int n = 0;
endpackage

module top;
  always @pkg::n $display("change at %0d", $time);

  initial #1 pkg::n = 1;
endmodule
