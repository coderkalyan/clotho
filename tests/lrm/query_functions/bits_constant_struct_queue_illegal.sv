// 20.6.2: $bits of a struct with a queue member is not valid at elaboration.
module top;
  struct {
    byte b;
    int  q[$];
  } s;
  localparam int N = $bits(s);
endmodule
