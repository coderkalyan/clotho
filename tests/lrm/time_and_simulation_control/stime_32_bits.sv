// $stime is unsigned and holds the low 32 bits of the time after scaling to the
// module's unit. In picoseconds both times need more than 32 bits.
`timescale 1ns / 1ps
module top;
  longint wide;
  initial begin
    #(64'd3000000000);
    wide = $stime;
    $display("widened %0d", wide);
    #(64'd2000000000) $display("low bits %0d", $stime);
  end
endmodule
