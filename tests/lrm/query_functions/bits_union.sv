// Ruling on 20.6.2 with 6.24.3: an unpacked union can be streamed but is not a bit-stream type, so $bits does not take it.
module top;
  union {
    byte first;
    int larger;
  } u;
  int n;
  initial n = $bits(u);
endmodule
