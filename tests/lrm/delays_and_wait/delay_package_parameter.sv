// A.2.2.3: a delay value may be a ps_identifier, which includes a package scope,
// without parentheses.
`timescale 1ns/1ns
package pkg;
  parameter D = 6;
endpackage

module top;
  initial #pkg::D $display("%0d", $time);
endmodule
