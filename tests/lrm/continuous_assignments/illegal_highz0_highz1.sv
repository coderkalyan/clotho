// The two strengths cannot both be high impedance.
module top;
  logic a;
  wire w;
  assign (highz0, highz1) w = a;
endmodule
