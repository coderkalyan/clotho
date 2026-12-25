`timescale 1ns/1ps
module t;
  realtime r;
  initial begin
    r = 1.0e3ns;
    $display("%f", r);
  end
endmodule
