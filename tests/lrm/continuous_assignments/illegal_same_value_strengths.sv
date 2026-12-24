// Both strengths are for the value 1.
module top;
  logic a;
  wire w;
  assign (strong1, pull1) w = a;
endmodule
