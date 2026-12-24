// 5.8, 9.4 (delay_value): a time literal is scaled to the time unit, so 15ns is
// 1.5 units of 10ns, as a bare delay value and inside parentheses.
`timescale 10ns/1ns
module top;
  initial begin
    #15ns $display("%.3f", $realtime);
    #(15ns) $display("%.3f", $realtime);
  end
endmodule
