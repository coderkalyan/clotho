// 5.8: a time literal is a realtime value even in integer format, so the
// division is real.
`timescale 1ns/1ps
module t;
  initial $display("%f", 3ns / 2);
endmodule
