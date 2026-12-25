// 20.6.2, 6.24.3: an event is not a bit-stream type.
module top;
  event e;
  initial $display("%0d", $bits(e));
endmodule
