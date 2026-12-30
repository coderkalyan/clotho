// 18.12, 7.3: an unpacked union holds one member at a time, so a call cannot give valid values to
// parts of two of its members, here of one element of an array.
module top;
  typedef struct { int f; int g; } s_t;
  typedef union { s_t s; int b; } u_t;
  u_t u[2];
  int ok;
  initial begin
    ok = std::randomize(u[1].s.f, u[1].b);
    $display("ok=%0d", ok);
  end
endmodule
