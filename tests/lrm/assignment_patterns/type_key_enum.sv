// 10.9.2, 6.22.1: an enumeration does not match its base type, so int leaves the enum member alone.
module top;
  typedef enum { RED, GREEN, BLUE } color_t;
  struct { int i; color_t c; } s;
  initial begin
    s = '{color_t:BLUE, int:0};
    $display("i=%0d c=%0d", s.i, s.c);
  end
endmodule
