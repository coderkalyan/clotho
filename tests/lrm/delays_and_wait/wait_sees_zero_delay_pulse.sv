// 9.4.3, 4.5: the change of a to 1 makes the waiting process evaluate its condition
// in the Active region, before #0 lets a return to 0.
`timescale 1ns/1ns
module top;
  logic a = 0;
  initial begin
    #1 a = 1;
    #0 a = 0;
  end
  initial begin
    wait (a);
    $display("released at %0d", $time);
  end
endmodule
