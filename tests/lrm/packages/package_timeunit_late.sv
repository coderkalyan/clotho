// 26.2 footnote 3: a timeunit after other package items only repeats an earlier one.
`timescale 1ns/1ns
package p;
  int n;
  timeunit 10ns / 1ns;
endpackage

module top;
  initial $display("done");
endmodule
