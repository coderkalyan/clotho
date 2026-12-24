// 3.14.1: a real gate delay is rounded to the time precision, not to the time unit.
module top;
  timeunit 1ns;
  timeprecision 100ps;
  logic a = 0;
  wire y;
  buf #(2.75, 1.5) g(y, a);
  always @(y) if ($realtime >= 100) $display("%.1f y=%b", $realtime, y);
  initial begin
    #100 a = 1;
    #20 a = 0;
    #20 $finish;
  end
endmodule
