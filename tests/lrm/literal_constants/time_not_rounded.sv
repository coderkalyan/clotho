// 5.8, 3.14.1: a time literal is scaled and not rounded to the precision; only the
// finished delay is. 4.52 becomes 4.5, and two rounded literals would give 4.6.
`timescale 1ns/100ps
module t;
  initial begin
    $display("value %f", 2.26ns);
    #(2.26ns + 2.26ns);
    $display("delay %f", $realtime);
  end
endmodule
