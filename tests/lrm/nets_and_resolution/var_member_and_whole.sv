// 6.5: a procedural assignment to a whole structure writes the member assigned continuously.
module top;
  typedef struct {
    logic a;
    logic b;
  } s_t;
  logic x;
  s_t r;
  s_t s; assign s.a = x; initial s = r;
endmodule
