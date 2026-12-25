module test;
  typedef struct { int kind; byte len; int value; } int_msg_t;
  typedef struct { bit signed [31:0] code; byte size; shortint value; } short_msg_t;
  typedef union { int_msg_t i; short_msg_t s; } msg_t;
  msg_t m;

  initial begin
    m.i = '{3, 8'd40, 100};
    $display("through s %0d %0d", m.s.code, m.s.size);
    m.s = '{-7, 8'd9, 16'd100};
    $display("through i %0d %0d", m.i.kind, m.i.len);
  end
endmodule
