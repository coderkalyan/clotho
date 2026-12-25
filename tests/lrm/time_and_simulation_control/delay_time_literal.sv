// A time literal is scaled to the module's unit. It is rounded to the module's
// precision only as a delay, although the design has a finer precision.
`timescale 1ps / 1ps
module fine;
endmodule

`timescale 1ns / 1ns
module top;
  fine u();
  initial begin
    $display("value %0.2f", 40ps);
    #2us       $display("longer unit %0.1f", $realtime);
    #1600ps    $display("shorter unit %0.1f", $realtime);
    #(1us / 4) $display("expression %0.1f", $realtime);
  end
endmodule
