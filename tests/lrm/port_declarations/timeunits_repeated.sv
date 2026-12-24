// A timeunits declaration may follow other items if it repeats an earlier one.
module top;
  timeunit 1ns / 1ps;
  logic a;
  timeunit 1ns / 1ps;
  initial begin
    #1.5;
    $display("%.1f", $realtime);
  end
endmodule
