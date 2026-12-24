// An interface can declare its own unit, which its tasks use.
`timescale 1ns / 1ns
interface bus_if;
  timeunit 1us;
  timeprecision 1us;
  task pause;
    #2;
  endtask
endinterface

module top;
  bus_if b();
  initial begin
    b.pause();
    $display("%0d", $time);
  end
endmodule
