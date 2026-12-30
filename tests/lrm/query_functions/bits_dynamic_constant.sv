// 20.6.2: $bits of a queue is not valid at elaboration, so it cannot give a localparam its value.
module top;
  byte q [$] = '{8'h11, 8'h22};
  localparam int N = $bits(q);
  initial $display("%0d", N);
endmodule
