// The example of 22.7: each delay of 1.55 is rounded to the module's precision,
// 1.6, although the design has a finer precision elsewhere. The delay of 0.25
// is a tie, 2.5 ns, and is rounded away from zero to 3 ns.
`timescale 10ns / 1ns
module child(output logic set = 0);
  parameter d = 1.55;
  initial begin
    #d set = 1;
    #d set = 0;
    #0.25 set = 1;
    #1 $display("d %0.2f", d);
  end
endmodule

`timescale 1ps / 1ps
module top;
  logic a;
  child u(a);
  always @(a) if ($time > 0) $display("set=%0b at %0d", a, $time);
endmodule
