// A delay may carry a time unit, which is scaled to the module's time unit.
`timescale 10ns/100ps
module top;
  logic a;
  wire w;
  realtime t0;
  assign #2.5ns w = a;
  initial begin
    a = 0;
    #10 t0 = $realtime;
    a = 1;
    @(w) $display("after %0.2f", $realtime - t0);
  end
endmodule
