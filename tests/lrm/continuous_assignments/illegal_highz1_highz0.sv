// The two strengths cannot both be high impedance, in the other order, in a declaration.
module top;
  logic a;
  wire (highz1, highz0) w = a;
endmodule
