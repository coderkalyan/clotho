`timescale 1ns/1ps
module t;
  realtime r;
  initial begin
    r = 40 ps;
    $display("%f", r);
  end
endmodule
