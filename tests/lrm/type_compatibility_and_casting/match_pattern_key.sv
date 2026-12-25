// A type key of a structure pattern sets the members of matching type, not of equivalent type.
module top;
  typedef struct {
    byte a;
    bit signed [7:0] b;
    bit signed [0:7] c;
    byte unsigned d;
  } s_t;
  s_t s;
  initial begin
    s = '{byte: 1, default: 2};
    $display("%0d %0d %0d %0d", s.a, s.b, s.c, s.d);
  end
endmodule
