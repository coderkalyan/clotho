// A time literal is a number in the unit of the scope it is written in. The
// parameter keeps that number wherever it is read.
`timescale 1ns / 1ns
package pk;
  timeunit 1us;
  timeprecision 1us;
  parameter realtime P = 2us;
endpackage

module top;
  initial begin
    $display("%0.1f", pk::P);
    #(pk::P) $display("%0d", $time);
  end
endmodule
