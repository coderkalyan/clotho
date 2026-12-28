// Ruling on 20.6.2 with 6.24.3: $bits takes a bit-stream type, which real is not.
module top;
  real r = 1.0;
  int n;
  initial n = $bits(r);
endmodule
