// Ruling on 20.6.2 with 6.24.3: a struct with a real member is not a bit-stream type, so $bits does not take it.
module top;
  struct {
    byte a;
    real r;
  } s;
  int n;
  initial n = $bits(s);
endmodule
