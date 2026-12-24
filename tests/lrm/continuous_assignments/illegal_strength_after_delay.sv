// The strength must come before the delay.
module top;
  logic a;
  wire w;
  assign #4 (pull1, weak0) w = a;
endmodule
