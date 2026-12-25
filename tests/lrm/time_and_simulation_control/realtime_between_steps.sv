// A finer module wakes this one between two multiples of its precision. The
// module's precision rounds neither the time it reads nor the time it is at.
`timescale 1ns / 1ps
module fine(output logic done = 0);
  initial #1.4 done = 1;
endmodule

`timescale 1ns / 1ns
module top;
  logic a;
  fine u(a);
  always @(posedge a) begin
    $display("realtime %0.1f", $realtime);
    $display("time %0d", $time);
    #1 $display("after a delay %0.1f", $realtime);
  end
endmodule
